// Reads TrueType and draws text. Mode 0 = dot text (the lightest), 1 = smooth (shades), 2 = ClearType (a different strength for each red, green and blue stripe)
#include "gui.h"
#include "../kernel/vt.h"
#include "../kernel/font.h"
static u8 gl[95][16]; int g_mode; static int have;
struct glyph { u32 cp; i16 l,t,w,h,adv; u8*c; };   // c: 3 bytes for a pixel (strength of red, green, blue)
struct font { const u8*d,*loca,*glyf,*cmap,*hmtx; int lf,nh,ng,upm; double sz; int base,fixed; struct glyph*tab; int cap,n; };
static struct font F[3]; int g_big,g_fps=240,g_meter,g_anim=2,g_lines=3,g_natural,g_speed=100;   // 0 = screen 1 = terminal 2 = headings / g_big: large pointer
static u32 u2(const u8*p){ return p[0]<<8|p[1]; } static int s2(const u8*p){ return (i16)u2(p); } static u32 u4(const u8*p){ return u2(p)<<16|u2(p+2); }
static const u8*tbl(const u8*d,const char*t){ for(int i=0,n=u2(d+4);i<n;i++) if(!memcmp(d+12+i*16,t,4)) return d+u4(d+12+i*16+8); return NULL; }
static int fopen_(struct font*f,const char*p,double sz,int base,int fixed){
  i64 h=open(p,O_CLOEXEC,0); struct st s; if(h<0) return 0; SC(5,h,&s,0,0); i64 m=sys6(9,0,s.size,1,1,h,0); close(h); if(m<0||s.size<100) return 0; const u8*d=f->d=(u8*)m,*c=tbl(d,"cmap"),*hd=tbl(d,"head"),*hh=tbl(d,"hhea"),*mx=tbl(d,"maxp");
  f->loca=tbl(d,"loca"); f->glyf=tbl(d,"glyf"); f->hmtx=tbl(d,"hmtx"); if(!c||!hd||!hh||!mx||!f->loca||!f->glyf||!f->hmtx) return 0; f->upm=u2(hd+18); f->lf=s2(hd+50); f->nh=u2(hh+34); f->ng=u2(mx+4);
  for(int i=0,n=u2(c+2);i<n;i++){ const u8*q=c+u4(c+4+i*8+4); if(u2(q)==4) f->cmap=q; } f->sz=sz; f->base=base; f->fixed=fixed; return f->cmap!=NULL; }
static int gid(struct font*f,u32 u){ const u8*q=f->cmap; int n=u2(q+6); if(u>0xffff) return 0; int lo=0,hi=n/2-1; while(lo<hi){ int m=(lo+hi)/2; if(u2(q+14+m*2)<u) lo=m+1; else hi=m; } const u8*st=q+16+n+lo*2; u32 s=u2(st),r=u2(st+n*2); if(u<s||u>u2(q+14+lo*2)) return 0; if(!r) return (u+u2(st+n))&0xffff; int g=u2(st+n*2+r+(u-s)*2); return g?(g+u2(st+n))&0xffff:0; }

// ---- Filling: add the difference between left and right for every line segment. Summing from the left at the end gives how much of each cell is covered ----
static float*A; static int aw,ah,acap;
static float fl_(float v){ int i=(int)v; return i>v?i-1:i; }
static void line(double x0,double y0,double x1,double y1){
  if(y0==y1) return; float dir=1; if(y0>y1){ double t=x0; x0=x1; x1=t; t=y0; y0=y1; y1=t; dir=-1; } float dx=(x1-x0)/(y1-y0),x=x0; if(y0<0){ x-=y0*dx; y0=0; }
  for(int y=(int)y0;y<ah&&y<y1;y++){ float*r=A+y*(aw+2),dy=MIN((double)y+1,y1)-MAX((double)y,y0),xn=x+dx*dy,d=dy*dir,a=x<xn?x:xn,b=x<xn?xn:x,af=fl_(a); int ai=af,bi=fl_(b); if(b>bi) bi++; if(ai<0) ai=0; if(bi>aw) bi=aw;
    if(bi<=ai+1){ float m=.5f*(x+xn)-af; r[ai]+=d-d*m; r[ai+1]+=d*m; }
    else { float s=1/(b-a),p=a-af,a0=.5f*s*(1-p)*(1-p),q=b-bi+1,am=.5f*s*q*q; r[ai]+=d*a0; if(bi==ai+2) r[ai+1]+=d*(1-a0-am); else { float a1=s*(1.5f-p); r[ai+1]+=d*(a1-a0); for(int k=ai+2;k<bi-1;k++) r[k]+=d*s; float a2=a1+(bi-ai-3)*s; r[bi-1]+=d*(1-a2-am); } r[bi]+=d*am; }
    x=xn; } }
struct xf { double a,b,c,d,e,f; };
static int outline(struct font*f,int g,struct xf t,double*bb,int depth){ // With bb, only find the outline box
  if(g<0||g>=f->ng||depth>4) return 0; u32 o=f->lf?u4(f->loca+g*4):u2(f->loca+g*2)*2,e=f->lf?u4(f->loca+g*4+4):u2(f->loca+g*2+2)*2; if(o==e) return 0; const u8*p=f->glyf+o; int nc=s2(p); p+=10;
  if(nc<0){ int fl,r=0; do { fl=u2(p); int c=u2(p+2); p+=4; double x,y; if(fl&1) x=s2(p),y=s2(p+2),p+=4; else x=(signed char)p[0],y=(signed char)p[1],p+=2; double a=1,b=0,cc=0,d=1; if(fl&8) a=d=s2(p)/16384.,p+=2; else if(fl&0x40) a=s2(p)/16384.,d=s2(p+2)/16384.,p+=4; else if(fl&0x80) a=s2(p)/16384.,b=s2(p+2)/16384.,cc=s2(p+4)/16384.,d=s2(p+6)/16384.,p+=8; r|=outline(f,c,(struct xf){t.a*a+t.c*b,t.b*a+t.d*b,t.a*cc+t.c*d,t.b*cc+t.d*d,t.a*x+t.c*y+t.e,t.b*x+t.d*y+t.f},bb,depth+1); } while(fl&0x20); return r; }
  const u8*ends=p; int np=u2(p+nc*2-2)+1; p+=nc*2; p+=2+u2(p); if(np>2000) return 0; static u8 fg[2000]; static double X[2000],Y[2000]; for(int i=0;i<np;){ u8 b=*p++; fg[i++]=b; if(b&8) for(int k=*p++;k--&&i<np;) fg[i++]=b; }
  int v=0; for(int i=0;i<np;i++){ if(fg[i]&2){ int d=*p++; v+=fg[i]&16?d:-d; } else if(!(fg[i]&16)) v+=s2(p),p+=2; X[i]=v; } v=0; for(int i=0;i<np;i++){ if(fg[i]&4){ int d=*p++; v+=fg[i]&32?d:-d; } else if(!(fg[i]&32)) v+=s2(p),p+=2; Y[i]=v; }
  for(int i=0;i<np;i++){ double x=X[i],y=Y[i]; X[i]=t.a*x+t.c*y+t.e; Y[i]=t.b*x+t.d*y+t.f; if(bb){ bb[0]=MIN(bb[0],X[i]); bb[1]=MIN(bb[1],Y[i]); bb[2]=MAX(bb[2],X[i]); bb[3]=MAX(bb[3],Y[i]); } } if(bb) return 1;
  for(int c=0,s=0;c<nc;c++){ int e2=u2(ends+c*2),n=e2-s+1; if(n<2){ s=e2+1; continue; } double sx,sy; int i0=s; if(fg[s]&1) sx=X[s],sy=Y[s]; else if(fg[e2]&1) sx=X[e2],sy=Y[e2]; else sx=(X[s]+X[e2])/2,sy=(Y[s]+Y[e2])/2; double x=sx,y=sy;
    for(int k=0;k<=n;k++){ int i=i0+k%n; if(k==n&&(fg[i]&1)){ line(x,y,sx,sy); break; } if(k==n) break; if(fg[i]&1){ line(x,y,X[i],Y[i]); x=X[i]; y=Y[i]; continue; } int j=i0+(k+1)%n; double ex,ey; if(k==n-1) ex=sx,ey=sy; else if(fg[j]&1) ex=X[j],ey=Y[j]; else ex=(X[i]+X[j])/2,ey=(Y[i]+Y[j])/2;
      double px=x,py=y; for(int q=1;q<=4;q++){ double u=q/4.,w=1-u,nx=w*w*x+2*w*u*X[i]+u*u*ex,ny=w*w*y+2*w*u*Y[i]+u*u*ey; line(px,py,nx,ny); px=nx; py=ny; } x=ex; y=ey; }
    s=e2+1; }
  return 1; }
// Letters that the usual font does not have. X: of the language in use, looked at first, because the same Chinese character has other shapes in Japan and in China. K: Korean letters, so that the name of the language can always be shown
static struct font X[2],K[2]; static int hasx,hask; static void forget(void){ for(int k=0;k<3;k++){ for(int i=0;i<F[k].cap;i++) free(F[k].tab[i].c); free(F[k].tab); F[k].tab=NULL; F[k].cap=F[k].n=0; } }
void g_extra(const char*p){ static int first=1; if(first) first=0,g_init(); memset(X,0,sizeof X); hasx=p&&have&&fopen_(&X[0],p,14.5,13,0)&&fopen_(&X[1],p,22,20,0); if(!hask) hask=have&&fopen_(&K[0],"/lamella/lang/ko.ttf",14.5,13,0)&&fopen_(&K[1],"/lamella/lang/ko.ttf",22,20,0)?1:-1; forget(); }
static struct glyph*glyph(struct font*f,u32 u){
  if(f->n*2>=f->cap){ struct glyph*o=f->tab; int oc=f->cap; f->cap=oc?oc*2:256; f->tab=malloc(f->cap*sizeof*o); memset(f->tab,0,f->cap*sizeof*o); for(int i=0;i<oc;i++) if(o[i].cp){ int h=o[i].cp*2654435761u%f->cap; while(f->tab[h].cp) h=(h+1)%f->cap; f->tab[h]=o[i]; } free(o); }
  int h=u*2654435761u%f->cap; while(f->tab[h].cp){ if(f->tab[h].cp==u) return &f->tab[h]; h=(h+1)%f->cap; } struct glyph*g=&f->tab[h]; f->n++; g->cp=u; int id=0; if(u>=0x2e80&&f!=&F[1]){ int k=f==&F[2]; if(hasx&&(id=gid(&X[k],u))) f=&X[k]; else if(hask>0&&(id=gid(&K[k],u))) f=&K[k]; } if(!id) id=gid(f,u); if(!id) id=gid(f,0xfffd);
  double s=f->sz/f->upm; int k=MIN(id,f->nh-1); g->adv=f->fixed?f->fixed:(int)(u2(f->hmtx+k*4)*s+.5); double bb[4]={1e9,1e9,-1e9,-1e9}; if(!outline(f,id,(struct xf){s,0,0,-s,0,0},bb,0)) return g;
  int l=(int)fl_(bb[0])-1,t=(int)fl_(bb[1]),w=(int)fl_(bb[2])+3-l,hh=(int)fl_(bb[3])+1-t; if(w>64||hh>64) return g; int sub=g_mode==2?3:1; aw=w*sub; ah=hh; if((aw+2)*ah>acap) A=realloc(A,(acap=(aw+2)*ah)*4); memset(A,0,(aw+2)*ah*4);
  outline(f,id,(struct xf){s*sub,0,0,-s,-l*sub,-t},NULL,0); g->l=l; g->t=t+f->base; g->w=w; g->h=hh; g->c=malloc(w*hh*3); static u8 ln[200];
  for(int y=0;y<hh;y++){ float a=0; for(int x=0;x<aw;x++){ a+=A[y*(aw+2)+x]; float v=a<0?-a:a; int c=v>1?255:(int)(v*255); ln[x]=c+c*(255-c)/255/4; } u8*o=g->c+y*w*3; for(int x=0;x<w;x++) for(int q=0;q<3;q++){ if(sub==1){ o[x*3+q]=ln[x]; continue; } int i=x*3+q,v=0; static const u8 fir[5]={1,2,3,2,1}; for(int m=-2;m<=2;m++) if(i+m>=0&&i+m<aw) v+=ln[i+m]*fir[m+2]; o[x*3+q]=v/9; } }   // Average each color stripe with its neighbors, so that colors do not bleed
  return g; }
static inline u32 mix(u32 b,u32 f,const u8*c){ int r=b>>16&255,g=b>>8&255,l=b&255; r+=((int)(f>>16&255)-r)*c[0]/255; g+=((int)(f>>8&255)-g)*c[1]/255; l+=((int)(f&255)-l)*c[2]/255; return r<<16|g<<8|l; }
static u32 next(const char**s,const char*e){ u32 c=(u8)*(*s)++; int n=c>=0xf0?3:c>=0xe0?2:c>=0xc0?1:0; if(!n) return c<128?c:0xfffd; c&=0x3f>>n; while(n--){ if(*s>=e||(**s&0xc0)!=0x80) return 0xfffd; c=c<<6|((u8)*(*s)++&63); } return c; }
static void put(struct surf*s,const struct rect*r,struct glyph*g,int x,int y,u32 fg){ struct rect i; if(!g->c||!r_and((struct rect){x+g->l,y+g->t,g->w,g->h},*r,&i)) return; for(int yy=i.y;yy<i.y+i.h;yy++){ u32*p=s->px+(i64)(yy-s->oy)*s->stride+i.x-s->ox; const u8*c=g->c+((yy-y-g->t)*g->w+i.x-x-g->l)*3; for(int k=0;k<i.w;k++,c+=3) if(c[0]|c[1]|c[2]) p[k]=c[0]==255&&c[1]==255&&c[2]==255?fg:mix(p[k],fg,c); } }

// Read the settings again. In .desktop of the home folder: "text 0|1|2" (how text is drawn), "color 0|1|2" (blue, teal, high contrast), "pointer 1" (large pointer), "fps N" (limit of pictures per second), "meter 1" (show the rate in the taskbar)
void g_init(void){
  static int once; if(!once){ once=1; for(int c=0;c<95;c++){ for(int x=0;x<5;x++) for(int y=0;y<8;y++) if(font5[c][x]>>y&1) gl[c][y*2]|=0x40>>x,gl[c][y*2+1]|=0x40>>x; for(int y=0;y<16;y++){ u8 g=gl[c][y]; gl[c][y]=g|(g>>1&~(g<<1)); } } have=fopen_(&F[0],"/lamella/fonts/sans.ttf",14.5,13,0)&&fopen_(&F[1],"/lamella/fonts/mono.ttf",13.29,12,8)&&fopen_(&F[2],"/lamella/fonts/sans.ttf",22,20,0); }
  int m=1,col=0; i64 h=open(homef(".desktop"),0,0); if(h>=0){ char b[256]={0}; read(h,b,255); close(h); char*p=strstr(b,"text "); if(p&&p[5]>='0'&&p[5]<='2') m=p[5]-'0'; p=strstr(b,"color "); if(p&&p[6]>='0'&&p[6]<='2') col=p[6]-'0'; g_big=!!strstr(b,"pointer 1"); g_meter=!!strstr(b,"meter 1"); p=strstr(b,"anim "); g_anim=p&&p[5]>='0'&&p[5]<='3'?p[5]-'0':2; p=strstr(b,"lines "); g_lines=p?MAX(1,MIN(atoi(p+6),20)):3; p=strstr(b,"speed "); g_speed=p?MAX(10,MIN(atoi(p+6),1000)):100; g_natural=!!strstr(b,"natural 1"); p=strstr(b,"fps "); g_fps=p?MAX(10,MIN(atoi(p+4),1000)):240; } if(!have) m=0; theme_set(col);
  if(m!=g_mode) forget(); g_mode=m; }
int g_smooth(void){ return have; }
// Returns how many bytes fit in px pixels, and puts the width in *w
int g_fit(const char*s,int n,int px,int*w){ if(n<0) n=strlen(s); const char*p=s,*e=s+n; int x=0; while(p<e){ const char*q=p; u32 c=next(&q,e); int a=g_mode?glyph(&F[0],c)->adv:8; if(x+a>px) break; x+=a; p=q; } if(w) *w=x; return p-s; }
int g_textw(const char*s,int n){ int w; g_fit(s,n,1<<30,&w); return w; }
static void dot(struct surf*s,const struct rect*r,int x,int y,u32 c,u32 fg){ if(c==' ') return; const u8*g=gl[c>32&&c<127?c-32:'?'-32]; for(int yy=MAX(r->y,y);yy<MIN(r->y+r->h,y+16);yy++){ int b=g[yy-y]; u32*p=s->px+(i64)(yy-s->oy)*s->stride+x-s->ox; for(int k=0;b;k++,b=b<<1&255) if((b&128)&&x+k>=r->x&&x+k<r->x+r->w) p[k]=fg; } }
void g_text(struct surf*s,int x,int y,const char*t,int n,u32 fg){ if(n<0) n=strlen(t); if(y>=s->c.y+s->c.h||y+20<=s->c.y) return; const char*e=t+n; while(t<e&&x<s->c.x+s->c.w+8){ u32 c=next(&t,e); if(!g_mode){ dot(s,&s->c,x,y,c,fg); x+=8; } else { struct glyph*g=glyph(&F[0],c); put(s,&s->c,g,x,y,fg); x+=g->adv; } } }
void g_title(struct surf*s,int x,int y,const char*t,u32 fg){ if(!g_mode){ g_text(s,x,y+6,t,-1,fg); return; } const char*e=t+strlen(t); while(t<e){ struct glyph*g=glyph(&F[2],next(&t,e)); put(s,&s->c,g,x,y,fg); x+=g->adv; } }
// Text of a fixed width (8 pixels for each letter), without a background
void g_mono(struct surf*s,int x,int y,const char*t,int n,u32 fg){ for(int i=0;i<n;i++,x+=8) if(t[i]>32){ if(g_mode) put(s,&s->c,glyph(&F[1],(u8)t[i]),x,y,fg); else dot(s,&s->c,x,y,(u8)t[i],fg); } }
// For the terminal: an 8x16 cell filled with its background. Use only where it is sure to fit
void g_char(struct surf*s,int x,int y,int c,u32 fg,u32 bg){
  u32*p=s->px+(i64)y*s->stride+x; u8 bx[16]; int box=c>=0xb0&&box_row(c,0)>=0; if(box) for(int i=0;i<16;i++) bx[i]=box_row(c,i); if(g_mode&&!box){ u64 b=bg|(u64)bg<<32; for(int i=0;i<16;i++,p+=s->stride){ u64*q=(u64*)p; q[0]=q[1]=q[2]=q[3]=b; } struct rect r={x,y,8,16}; if(c>32) put(s,&r,glyph(&F[1],c),x,y,fg); return; }
  static const u8 none[16]; const u8*g=box?bx:c>32&&c<127?gl[c-32]:none; u64 t[4]={bg|(u64)bg<<32,bg|(u64)fg<<32,fg|(u64)bg<<32,fg|(u64)fg<<32}; for(int i=0;i<16;i++,p+=s->stride){ int b=g[i]; u64*q=(u64*)p; q[0]=t[b>>6]; q[1]=t[b>>4&3]; q[2]=t[b>>2&3]; q[3]=t[b&3]; } }
