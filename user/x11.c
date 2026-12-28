// x11: lets Linux programs with windows (made for X11) run on the desktop of Lamella. It speaks as much of the X11 protocol as they need and gives every top window a window of the desktop.
// All programs share this one process. The contents of a top window live in one shared picture (like those of our own apps), and windows inside it draw into the same picture.
#include "gui.h"
enum { MAXC=64, MAXR=512, ROOT=0x20, CMAP=0x21, VIS=0x22, CLIPW=0x23, OUTMAX=64<<20 };
enum { T_WIN=1, T_PIX, T_GC, T_FONT, T_CUR, T_CM, T_SHM };
struct shm { u8*p; u64 n; };                                                        // Memory shared with a program (MIT-SHM)
struct sel { struct sel*next; int c; u32 mask; };
struct prop { struct prop*next; u32 atom,type; int fmt; u32 n; u8*d; };
struct top { struct top*next; struct win*w; int id,ser,ef,open,ox,oy,bw,bh,dirty; u32*px; u64 sz; struct rect d; };   // ox,oy: where the contents are on the screen
struct win { struct win*up,*kid,*next; u32 id; int c,x,y,w,h,bw,map,over,ionly,bgset; u32 bg; struct pix*bgp; struct sel*sel; struct prop*prop; u32 noprop; struct top*t; };
struct pix { int w,h,depth,refs; u32*px; };
struct gc { int func,style,sub,gexp,lw,cx,cy,tx,ty,ncl; u32 fg,bg,font; struct pix*tile,*stip,*clipm; struct rect*cl; };   // ncl: -1 = no clipping
struct res { struct res*next; u32 id; int type,c; void*p; };
struct cl { int fd,big,ok,dead,n; u16 seq; u32 cap,on,ocap; u8*in,*out; };
static struct cl C[MAXC]; static struct res*H[1024]; static struct top*tops; static struct win root; static int sv,sw,sh,nid,debug; static u32 now_;
static int mx,my,btns,mods; static struct win*pwin,*focus,*kgrab; static struct { int on,c,own,imp; struct win*w; u32 mask; } G_; static struct { u32 atom,time; struct win*w; int c; } S_[32]; static int nsel;

// ---- Small tools ----
#define r8(o) (r[o])
#define r16(o) (*(u16*)(r+(o)))
#define r32(o) (*(u32*)(r+(o)))
#define i16_(o) (*(i16*)(r+(o)))
static struct res*find(u32 id,int type){ for(struct res*x=H[(id^id>>12)&1023];x;x=x->next) if(x->id==id&&(!type||x->type==type)) return x; return NULL; }
static void*get(u32 id,int type){ if(type==T_WIN&&id==ROOT) return &root; struct res*x=find(id,type); return x?x->p:NULL; }
static u32 wid(struct win*w){ return w?w->id:0; }
static void put(u32 id,int type,int c,void*p){ struct res*x=malloc(sizeof*x),**h=&H[(id^id>>12)&1023]; *x=(struct res){*h,id,type,c,p}; *h=x; }
static u8*room(struct cl*c,u32 n){ if(c->on+n>c->ocap){ c->ocap=MAX(c->ocap*2,c->on+n+4096); c->out=realloc(c->out,c->ocap); } u8*p=c->out+c->on; memset(p,0,n); c->on+=n; if(c->on>OUTMAX) c->dead=1; return p; }
static u8*rep(struct cl*c,u32 extra){ extra=(extra+3)&~3; u8*r=room(c,32+extra); r[0]=1; r16(2)=c->seq; r32(4)=extra/4; return r; }
static void err(struct cl*c,int code,u32 val,int op){ u8*r=room(c,32); r[1]=code; r16(2)=c->seq; r32(4)=val; r[10]=op; if(debug) eprintf("x11: error %d value %x request %d\n",code,val,op); }
static void out(struct cl*c){ u32 k=0; while(k<c->on){ i64 n=write(c->fd,c->out+k,c->on-k); if(n==-11) break; if(n<=0){ c->dead=1; break; } k+=n; } memmove(c->out,c->out+k,c->on-k); c->on-=k; if(c->ocap>1<<20&&!c->on){ free(c->out); c->out=NULL; c->ocap=0; } }
static void event(int c,const u8*e){ if(c<0||C[c].fd<0||C[c].dead) return; u8*r=room(&C[c],32); memcpy(r,e,32); if(e[0]!=11) r16(2)=C[c].seq; }
static int deliver(struct win*w,u32 mask,const u8*e){ int n=0; for(struct sel*s=w->sel;s;s=s->next) if(s->mask&mask) event(s->c,e),n++; return n; }
static struct win*topw(struct win*w){ while(w&&w!=&root&&w->up!=&root) w=w->up; return w==&root?NULL:w; }
static void absin(struct win*w,int*x,int*y){ *x=*y=0; for(;w&&w->up&&w->up!=&root;w=w->up) *x+=w->x+w->bw,*y+=w->y+w->bw; }   // Place inside the top window
static void absroot(struct win*w,int*x,int*y){ struct win*t=topw(w); absin(w,x,y); if(t) *x+=t->x,*y+=t->y; }
static int viewable(struct win*w){ for(;w&&w!=&root;w=w->up) if(!w->map) return 0; return w!=NULL; }

// ---- Names ----
static char**AT; static int nat; static const char pre[]="PRIMARY SECONDARY ARC ATOM BITMAP CARDINAL COLORMAP CURSOR CUT_BUFFER0 CUT_BUFFER1 CUT_BUFFER2 CUT_BUFFER3 CUT_BUFFER4 CUT_BUFFER5 CUT_BUFFER6 CUT_BUFFER7 DRAWABLE FONT INTEGER PIXMAP POINT RECTANGLE RESOURCE_MANAGER RGB_COLOR_MAP RGB_BEST_MAP RGB_BLUE_MAP RGB_DEFAULT_MAP RGB_GRAY_MAP RGB_GREEN_MAP RGB_RED_MAP STRING VISUALID WINDOW WM_COMMAND WM_HINTS WM_CLIENT_MACHINE WM_ICON_NAME WM_ICON_SIZE WM_NAME WM_NORMAL_HINTS WM_SIZE_HINTS WM_ZOOM_HINTS MIN_SPACE NORM_SPACE MAX_SPACE END_SPACE SUPERSCRIPT_X SUPERSCRIPT_Y SUBSCRIPT_X SUBSCRIPT_Y UNDERLINE_POSITION UNDERLINE_THICKNESS STRIKEOUT_ASCENT STRIKEOUT_DESCENT ITALIC_ANGLE X_HEIGHT QUAD_WIDTH WEIGHT POINT_SIZE RESOLUTION COPYRIGHT NOTICE FONT_NAME FAMILY_NAME FULL_NAME CAP_HEIGHT WM_CLASS WM_TRANSIENT_FOR";
static u32 atom(const char*s,int n,int only){ for(int i=0;i<nat;i++) if((int)strlen(AT[i])==n&&!memcmp(AT[i],s,n)) return i+1; if(only) return 0; if(nat%64==0) AT=realloc(AT,(nat+64)*8); char*c=malloc(n+1); memcpy(c,s,n); c[n]=0; AT[nat++]=c; return nat; }
#define A(s) ({ static u32 a_; if(!a_) a_=atom(s,strlen(s),0); a_; })
static struct prop*prop(struct win*w,u32 a){ for(struct prop*p=w->prop;p;p=p->next) if(p->atom==a) return p; return NULL; }
static void setprop(struct win*w,u32 a,u32 type,int fmt,int mode,const u8*d,u32 n){   // n in bytes
  struct prop*p=prop(w,a); if(!p){ p=malloc(sizeof*p); *p=(struct prop){w->prop,a,type,fmt,0,NULL}; w->prop=p; } u32 o=mode?p->n:0; u8*b=malloc(o+n+1); if(mode==1){ memcpy(b,d,n); memcpy(b+n,p->d,o); } else { memcpy(b,p->d,o); memcpy(b+o,d,n); } free(p->d); p->d=b; p->n=o+n; p->type=type; p->fmt=fmt;
  u8 r[32]={28}; r32(4)=wid(w); r32(8)=a; r32(12)=now_; deliver(w,1<<22,r); }
static void delprop(struct win*w,u32 a){ for(struct prop**q=&w->prop;*q;q=&(*q)->next) if((*q)->atom==a){ struct prop*p=*q; *q=p->next; free(p->d); free(p); u8 r[32]={28}; r32(4)=wid(w); r32(8)=a; r32(12)=now_; r[16]=1; deliver(w,1<<22,r); return; } }

// ---- Windows of the desktop ----
static void ask(struct top*t,struct req q){ q.pid=t->id; q.serial=t->ser; if(write(sv,&q,sizeof q)==-32) exit(0); }
static int buffer(struct top*t,int w,int h){   // A new picture. What was there before stays at the top left
  char p[64]; w=MAX(1,MIN(w,8192)); h=MAX(1,MIN(h,8192)); snprintf(p,64,GDIR"/%d.%d",t->id,++t->ser); u64 sz=((u64)w*h*4+4095)&~4095ULL; i64 f=open(p,O_RDWR|O_CREAT|O_TRUNC,0600); if(f<0) return -1; SC(77,f,sz,0,0); i64 m=sys6(9,0,sz,3,1,f,0); close(f); if(m<0){ unlink(p); return -1; } u32*n=(u32*)m;
  for(int y=0;y<h;y++) for(int x=t->px&&y<t->bh?MIN(w,t->bw):0;x<w;x++) n[(i64)y*w+x]=t->w->bg&0xffffff; if(t->px){ for(int y=0;y<MIN(h,t->bh);y++) memcpy(n+(i64)y*w,t->px+(i64)y*t->bw,MIN(w,t->bw)*4); SC(11,t->px,t->sz,0,0); } t->px=n; t->sz=sz; t->bw=w; t->bh=h; return 0; }
static void title(struct win*w){ if(!w->t||!w->t->open||w->over) return; struct prop*p=prop(w,A("_NET_WM_NAME")); if(!p) p=prop(w,39); struct req q={RQ_TITLE}; snprintf(q.text,36,"%s","Program"); if(p){ int n=MIN(p->n,35); while(n&&n<(int)p->n&&(p->d[n]&0xc0)==0x80) n--; memcpy(q.text,p->d,n); q.text[n]=0; } ask(w->t,q); }
static int openw(struct win*w){
  struct top*t=w->t; if(!t){ t=malloc(sizeof*t); memset(t,0,sizeof*t); t->w=w; t->id=1000000+ ++nid; t->ef=-1; t->next=tops; tops=t; w->t=t; } if(t->open) return 0; char p[64]; snprintf(p,64,GDIR"/%d.ev",t->id); unlink(p); if(SC(133,p,010600,0,0)<0) return -1; t->ef=open(p,O_RDWR|04000|O_CLOEXEC,0); if(t->ef<0||buffer(t,w->w,w->h)) return -1;
  struct req q={RQ_OPEN}; q.x=I_APP; q.y=w->over; q.w=t->bw; q.h=t->bh; snprintf(q.text,36,"Program"); ask(t,q); t->open=1; if(w->over){ t->ox=w->x; t->oy=w->y; q=(struct req){RQ_PLACE}; q.x=w->x; q.y=w->y; q.w=w->w; q.h=w->h; ask(t,q); } q=(struct req){RQ_HOVER}; q.x=2; ask(t,q); title(w); return 0; }
static void closew(struct win*w){ struct top*t=w->t; if(!t||!t->open) return; t->open=0; close(t->ef); t->ef=-1; char p[64]; snprintf(p,64,GDIR"/%d.%d",t->id,t->ser); unlink(p); snprintf(p,64,GDIR"/%d.ev",t->id); unlink(p); SC(11,t->px,t->sz,0,0); t->px=NULL; t->id=1000000+ ++nid; t->ser=0; t->dirty=0; }

// ---- Where a window can be seen, as a list of rectangles ----
static struct rect Q[2][MAXR]; static int qn;
static int cut(struct rect*a,int n,struct rect*o,struct rect b){ int k=0; for(int j=0;j<n;j++){ struct rect r=a[j],i; if(!r_and(r,b,&i)){ if(k<MAXR) o[k++]=r; continue; } struct rect q[4]={{r.x,r.y,r.w,i.y-r.y},{r.x,i.y+i.h,r.w,r.y+r.h-i.y-i.h},{r.x,i.y,i.x-r.x,i.h},{i.x+i.w,i.y,r.x+r.w-i.x-i.w,i.h}}; for(int m=0;m<4;m++) if(q[m].w>0&&q[m].h>0&&k<MAXR) o[k++]=q[m]; } return k; }
static struct rect*visible(struct win*w,int inf){   // In the coordinates of the top window. The number is in qn
  int x,y,s=0; qn=0; if(w==&root||w->ionly||!viewable(w)) return Q[0]; absin(w,&x,&y); struct win*t=topw(w); struct rect r={x,y,w->w,w->h},b={0,0,t->w,t->h}; if(t->t&&t->t->px) b.w=MIN(b.w,t->t->bw),b.h=MIN(b.h,t->t->bh); else return Q[0]; if(!r_and(r,b,&r)) return Q[0];
  for(struct win*p=w->up;p&&p!=&root;p=p->up){ int a,c; absin(p,&a,&c); if(!r_and(r,(struct rect){a,c,p->w,p->h},&r)) return Q[0]; } Q[0][0]=r; qn=1;
  if(!inf) for(struct win*k=w->kid;k&&qn;k=k->next) if(k->map&&!k->ionly){ qn=cut(Q[s],qn,Q[!s],(struct rect){x+k->x,y+k->y,k->w+2*k->bw,k->h+2*k->bw}); s=!s; }
  for(struct win*n=w;n->up&&n->up!=&root&&qn;n=n->up){ int a,c; absin(n->up,&a,&c); for(struct win*k=n->next;k&&qn;k=k->next) if(k->map&&!k->ionly){ qn=cut(Q[s],qn,Q[!s],(struct rect){a+k->x,c+k->y,k->w+2*k->bw,k->h+2*k->bw}); s=!s; } } return Q[s]; }

// ---- Drawing ----
struct dst { struct surf s; int n,x0,y0,depth; struct top*t; struct pix*p; struct rect c[MAXR]; };   // Coordinates of the drawable. s.c is one of c[] while drawing
static struct dst D;
static void mark(int x,int y,int w,int h){ if(!D.t) return; struct rect r={x+D.x0,y+D.y0,w,h},*d=&D.t->d; if(!r_and(r,(struct rect){0,0,D.t->bw,D.t->bh},&r)) return; if(!D.t->dirty){ *d=r; D.t->dirty=1; return; } int a=MIN(d->x,r.x),b=MIN(d->y,r.y); d->w=MAX(d->x+d->w,r.x+r.w)-a; d->h=MAX(d->y+d->h,r.y+r.h)-b; d->x=a; d->y=b; }
static int target(u32 id,struct gc*g){   // Prepares D. 0 if there is no such drawable
  struct win*w=get(id,T_WIN); memset(&D,0,(char*)D.c-(char*)&D); D.depth=24; if(w){ if(w==&root) return 1; struct rect*q=visible(w,g&&g->sub); absin(w,&D.x0,&D.y0); D.t=topw(w)->t; if(!D.t||!D.t->px) return 1; D.s=(struct surf){D.t->px,D.t->bw,-D.x0,-D.y0}; D.n=qn; for(int i=0;i<qn;i++) D.c[i]=(struct rect){q[i].x-D.x0,q[i].y-D.y0,q[i].w,q[i].h}; }
  else { struct pix*p=get(id,T_PIX); if(!p) return 0; D.p=p; D.depth=p->depth; D.s=(struct surf){p->px,p->w,0,0}; D.n=1; D.c[0]=(struct rect){0,0,p->w,p->h}; }
  if(g&&g->ncl>=0){ static struct rect t[MAXR]; int n=0; for(int i=0;i<D.n;i++) for(int k=0;k<g->ncl&&n<MAXR;k++){ struct rect a=g->cl[k]; a.x+=g->cx; a.y+=g->cy; if(r_and(a,D.c[i],&t[n])) n++; } memcpy(D.c,t,n*sizeof*t); D.n=n; } return 1; }
static u32 full(void){ return D.depth==1?1:D.depth==8?255:D.depth==32?~0u:0xffffff; }
static u32 rop(int f,u32 s,u32 d){ switch(f){ case 0: return 0; case 1: return s&d; case 2: return s&~d; case 3: return s; case 4: return ~s&d; case 5: return d; case 6: return s^d; case 7: return s|d; case 8: return ~(s|d); case 9: return ~(s^d); case 10: return ~d; case 11: return s|~d; case 12: return ~s; case 13: return ~s|d; case 14: return ~(s&d); } return ~0u; }
static int clipok(struct gc*g,int x,int y){ if(!g||!g->clipm) return 1; x-=g->cx; y-=g->cy; return x>=0&&y>=0&&x<g->clipm->w&&y<g->clipm->h&&g->clipm->px[(i64)y*g->clipm->w+x]; }
static int wrap(int a,int n){ a%=n; return a<0?a+n:a; }
static void fill(struct gc*g,int x,int y,int w,int h){
  u32 m=full(); int slow=g->func!=3||g->clipm||(g->style==1&&g->tile)||(g->style>1&&g->stip); mark(x,y,w,h); for(int i=0;i<D.n;i++){ struct rect r; if(!r_and(D.c[i],(struct rect){x,y,w,h},&r)) continue; if(!slow){ D.s.c=r; g_fill(&D.s,r.x,r.y,r.w,r.h,g->fg&m); continue; }
    for(int b=r.y;b<r.y+r.h;b++){ u32*p=D.s.px+(i64)(b-D.s.oy)*D.s.stride+r.x-D.s.ox; for(int a=r.x;a<r.x+r.w;a++,p++){ u32 c=g->fg; if(g->style==1&&g->tile) c=g->tile->px[(i64)wrap(b-g->ty,g->tile->h)*g->tile->w+wrap(a-g->tx,g->tile->w)]; else if(g->style>1&&g->stip&&!g->stip->px[(i64)wrap(b-g->ty,g->stip->h)*g->stip->w+wrap(a-g->tx,g->stip->w)]){ if(g->style==2) continue; c=g->bg; } if(clipok(g,a,b)) *p=rop(g->func,c,*p)&m; } } } }
static void line(struct gc*g,int x0,int y0,int x1,int y1){ int w=MAX(1,g->lw),o=w/2,dx=x1>x0?x1-x0:x0-x1,dy=y1>y0?y1-y0:y0-y1,sx=x0<x1?1:-1,sy=y0<y1?1:-1,e=dx-dy; if(!dy){ fill(g,MIN(x0,x1)-(w>1?o:0),y0-o,dx+(w>1?w:1),w); return; } if(!dx){ fill(g,x0-o,MIN(y0,y1)-(w>1?o:0),w,dy+(w>1?w:1)); return; } for(;;){ fill(g,x0-o,y0-o,w,w); if(x0==x1&&y0==y1) break; int k=2*e; if(k>-dy) e-=dy,x0+=sx; if(k<dx) e+=dx,y0+=sy; } }
static void poly(struct gc*g,int*p,int n){ int a=1<<30,b=-a; for(int i=0;i<n;i++) a=MIN(a,p[i*2+1]),b=MAX(b,p[i*2+1]); a=MAX(a,-100); b=MIN(b,8192); for(int y=a;y<b;y++){ int x[64],k=0; for(int i=0;i<n&&k<64;i++){ int*u=p+i*2,*v=p+(i+1)%n*2; if((u[1]<=y)!=(v[1]<=y)) x[k++]=u[0]+(int)((i64)(2*(y-u[1])+1)*(v[0]-u[0])/(2*(v[1]-u[1]))); } for(int i=1;i<k;i++) for(int j=i;j&&x[j]<x[j-1];j--){ int t=x[j]; x[j]=x[j-1]; x[j-1]=t; } for(int i=0;i+1<k;i+=2) if(x[i+1]>x[i]) fill(g,x[i],y,x[i+1]-x[i],1); } }
static void sico(double t,double*s,double*c){ __asm__("fsincos":"=t"(*c),"=u"(*s):"0"(t)); }
static void arc(struct gc*g,int x,int y,int w,int h,int a,int d,int filled){ static int p[2*260]; d=MAX(-23040,MIN(23040,d)); int n=MIN(128,8+(w+h)/4),k=0; for(int i=0;i<=n;i++){ double s,c; sico((a+(double)d*i/n)/11520*3.14159265358979,&s,&c); p[k*2]=x+w/2.+w/2.*c+.5; p[k*2+1]=y+h/2.-h/2.*s+.5; k++; } if(filled){ if(d>-23040&&d<23040){ p[k*2]=x+w/2; p[k*2+1]=y+h/2; k++; } poly(g,p,k); } else for(int i=0;i+1<k;i++) line(g,p[i*2],p[i*2+1],p[i*2+2],p[i*2+3]); }
// Copies a picture (w x h, all of it 32 bits for each pixel) to x,y of D
static void blit(struct gc*g,const u32*q,int stride,int x,int y,int w,int h){ u32 m=full(); int slow=g&&(g->func!=3||g->clipm); mark(x,y,w,h); for(int i=0;i<D.n;i++){ struct rect r; if(!r_and(D.c[i],(struct rect){x,y,w,h},&r)) continue; for(int b=r.y;b<r.y+r.h;b++){ u32*p=D.s.px+(i64)(b-D.s.oy)*D.s.stride+r.x-D.s.ox; const u32*s=q+(i64)(b-y)*stride+r.x-x; if(!slow){ memcpy(p,s,r.w*4); continue; } for(int a=0;a<r.w;a++) if(clipok(g,r.x+a,b)) p[a]=rop(g->func,s[a],p[a])&m; } } }
static void text(struct gc*g,int x,int y,const u8*s,int n,int wide,int back){ if(back){ struct gc b=*g; b.fg=g->bg; b.func=3; b.style=0; fill(&b,x,y-12,n*8,16); } mark(x,y-12,n*8,16); for(int i=0;i<D.n;i++){ D.s.c=D.c[i]; for(int k=0;k<n;k++){ char c=wide?s[k*2+1]:s[k]; if(c>32) g_mono(&D.s,x+k*8,y-12,&c,1,g->fg&full()); } } }

// ---- What has to be drawn again ----
static void exposed(struct win*w,struct rect r,int kids){   // r: in the coordinates of the top window
  if(!w->map||w->ionly) return; struct rect*q=visible(w,0); int n=qn,k=0,x,y; static struct rect v[MAXR]; for(int i=0;i<n;i++) if(r_and(q[i],r,&v[k])) k++; absin(w,&x,&y);
  if(w->bgset&&k){ struct gc g={3,w->bgp?1:0,0,0,0,0,0,0,0,-1,w->bg}; g.tile=w->bgp; if(target(wid(w),NULL)) for(int i=0;i<k;i++) fill(&g,v[i].x-x,v[i].y-y,v[i].w,v[i].h); }
  for(int i=0;i<k;i++){ u8 r[32]={12}; r32(4)=wid(w); r16(8)=v[i].x-x; r16(10)=v[i].y-y; r16(12)=v[i].w; r16(14)=v[i].h; r16(16)=k-1-i; deliver(w,1<<15,r); } if(kids) for(struct win*c=w->kid;c;c=c->next) exposed(c,r,1); }
static void allof(struct win*w){ int x,y; absin(w,&x,&y); exposed(w,(struct rect){x,y,w->w,w->h},1); }
static void configured(struct win*w){ u8 r[32]={22}; int x=w->x,y=w->y; r32(8)=wid(w); r16(16)=x; r16(18)=y; r16(20)=w->w; r16(22)=w->h; r16(24)=w->bw; r[26]=w->over; r32(4)=wid(w); deliver(w,1<<17,r); r32(4)=wid(w->up); deliver(w->up,1<<19,r); }

// ---- Mouse, keyboard, focus ----
static struct win*under(int x,int y,int*ox,int*oy){   // The deepest window at a place of the screen
  struct win*b=NULL; for(struct top*t=tops;t;t=t->next) if(t->open&&t->w->map&&x>=t->w->x&&y>=t->w->y&&x<t->w->x+t->w->w&&y<t->w->y+t->w->h&&(!b||(t->w->over&&(!b->over||t->id>b->t->id))||(!b->over&&t==(focus?topw(focus)?topw(focus)->t:NULL:NULL)))) b=t->w; if(!b) return NULL; x-=b->x; y-=b->y;
  for(;;){ struct win*k=NULL; for(struct win*c=b->kid;c;c=c->next) if(c->map&&x>=c->x&&y>=c->y&&x<c->x+c->w+2*c->bw&&y<c->y+c->h+2*c->bw) k=c; if(!k) break; x-=k->x+k->bw; y-=k->y+k->bw; b=k; } *ox=x; *oy=y; return b; }
static void ptr(u8*r,int type,int detail,struct win*w,u32 child){ int x,y; absroot(w,&x,&y); memset(r,0,32); r[0]=type; r[1]=detail; r32(4)=now_; r32(8)=ROOT; r32(12)=wid(w); r32(16)=child; r16(20)=mx; r16(22)=my; r16(24)=mx-x; r16(26)=my-y; r16(28)=mods|btns; r[30]=1; }
static u32 masksof(struct win*w){ u32 m=0; for(struct sel*s=w->sel;s;s=s->next) m|=s->mask; return m; }
static struct win*pointer(int type,int detail,u32 mask){   // Sends a mouse event to whoever wants it, and returns that window
  u8 e[32]; int x,y; struct win*w=under(mx,my,&x,&y); if(G_.on){ if(G_.own&&w) for(struct win*p=w;p;p=p->up) for(struct sel*s=p->sel;s;s=s->next) if(s->c==G_.c&&(s->mask&mask)){ ptr(e,type,detail,p,0); event(G_.c,e); return p; } if(G_.mask&mask){ ptr(e,type,detail,G_.w,0); event(G_.c,e); } return G_.w; }
  struct win*from=NULL; for(struct win*p=w;p;from=p,p=p->up){ if(masksof(p)&mask){ ptr(e,type,detail,p,from?wid(from):0); deliver(p,mask,e); return p; } if(p->noprop&mask) return NULL; } return NULL; }
static void cross(void){ int x,y; struct win*w=under(mx,my,&x,&y); if(w==pwin) return; struct win*o=pwin; pwin=w; u8 r[32]; int in=0,outw=0; for(struct win*p=o;p;p=p->up) if(p==w) in=1; for(struct win*p=w;p;p=p->up) if(p==o) outw=1;
  if(o){ ptr(r,8,outw?2:in?0:3,o,0); r[31]=3; deliver(o,1<<5,r); if(!in) for(struct win*p=o->up;p&&p!=&root;p=p->up){ int c=0; for(struct win*q=w;q;q=q->up) c|=q==p; if(c) break; ptr(r,8,in?1:4,p,0); r[31]=3; deliver(p,1<<5,r); } }
  if(w){ if(!outw){ for(struct win*p=w->up;p&&p!=&root;p=p->up){ int c=0; for(struct win*q=o;q;q=q->up) c|=q==p; if(c) break; ptr(r,7,4,p,0); r[31]=3; deliver(p,1<<4,r); } } ptr(r,7,in?2:outw?0:3,w,0); r[31]=3; deliver(w,1<<4,r); } }
static void grabbed(void){ for(struct top*t=tops;t;t=t->next) if(t->open&&(!G_.w||t->w==topw(G_.w))){ struct req q={RQ_GRAB}; q.x=G_.on&&!G_.imp; ask(t,q); } }
static void ungrab(void){ if(!G_.on) return; int real=!G_.imp; G_.on=0; if(real) grabbed(); G_.w=NULL; cross(); }
static void setfocus(struct win*w){ if(w==focus) return; u8 r[32]={10,3}; if(focus&&focus!=&root){ r32(4)=wid(focus); deliver(focus,1<<21,r); } focus=w; if(w&&w!=&root){ r[0]=9; r32(4)=wid(w); deliver(w,1<<21,r); } }
static int state(int m){ return (m&M_SHIFT?1:0)|(m&M_CTRL?4:0)|(m&M_ALT?8:0)|(m&M_WIN?64:0); }
static int keycode(int sc){ static const u8 e[][2]={{0x1c,96},{0x1d,97},{0x35,98},{0x38,100},{0x47,102},{0x48,103},{0x49,104},{0x4b,105},{0x4d,106},{0x4f,107},{0x50,108},{0x51,109},{0x52,110},{0x53,111},{0x5b,125},{0x5c,126}}; int k=sc&0x7f; if(sc&0x100){ for(int i=0;i<16;i++) if(e[i][0]==k) return e[i][1]+8; return 0; } return k==0x73?97:k==0x7d?132:k<0x59?k+8:0; }
static void keyev(struct top*t,int type,int kc){ struct win*w=kgrab?kgrab:focus&&topw(focus)==t->w?focus:t->w; u8 e[32]; u32 mask=type==2?1:2; for(struct win*p=w;p;p=p->up) if(masksof(p)&mask){ ptr(e,type,kc,p,0); deliver(p,mask,e); return; } }
static void button(int type,int b){ static const u16 bit[8]={0,256,512,1024,2048,4096}; struct win*w=pointer(type,b,type==4?4:8); if(type==4){ if(!G_.on&&w&&!btns){ int c=-1; for(struct sel*s=w->sel;s;s=s->next) if(s->mask&4) c=s->c; if(c>=0){ u32 m=0; for(struct sel*s=w->sel;s;s=s->next) if(s->c==c) m=s->mask; G_.on=1; G_.imp=1; G_.c=c; G_.w=w; G_.mask=m; G_.own=!!(m&(1<<24)); } } btns|=bit[b]; } else { btns&=~bit[b]; if(!btns&&G_.on&&G_.imp) ungrab(); } }
static void protocol(struct win*w,u32 what){ struct prop*p=prop(w,A("WM_PROTOCOLS")); int has=0; if(p) for(u32 i=0;i+4<=p->n;i+=4) has|=*(u32*)(p->d+i)==what; int c=w->c; if(has){ u8 r[32]={33,32}; r32(4)=wid(w); r32(8)=A("WM_PROTOCOLS"); r32(12)=what; r32(16)=now_; event(c,r); } else if(what==A("WM_DELETE_WINDOW")&&c>=0) C[c].dead=1; }
static void input(struct top*t){
  struct uev e[32]; i64 n; while(t->open&&(n=read(t->ef,e,sizeof e))>0) for(int i=0;i<n/(int)sizeof*e&&t->open;i++){ struct uev*q=&e[i]; struct win*w=t->w;
    if(q->type==EV_POS){ if(w->over) continue; t->ox=q->x; t->oy=q->y; if(w->x!=q->x||w->y!=q->y){ w->x=q->x; w->y=q->y; configured(w); } continue; }
    if(q->type==EV_SIZE){ if(q->w==w->w&&q->h==w->h) continue; w->w=q->w; w->h=q->h; if(buffer(t,w->w,w->h)) continue; struct req z={RQ_BUF}; z.w=t->bw; z.h=t->bh; ask(t,z); configured(w); allof(w); continue; }
    if(q->type==EV_CLOSE){ protocol(w,A("WM_DELETE_WINDOW")); continue; } if(q->type==EV_FOCUS){ setfocus(w); protocol(w,A("WM_TAKE_FOCUS")); continue; }
    if(q->type==EV_KEY||q->type==EV_KEYUP){ int kc=keycode(q->x); if(!kc) continue; mods=state(q->mods); if(q->type==EV_KEY&&((q->code>='A'&&q->code<='Z')!=!!(q->mods&M_SHIFT))&&((q->code|32)>='a'&&(q->code|32)<='z')&&q->code>32) mods|=2; keyev(t,q->type==EV_KEY?2:3,kc); continue; }
    if(q->type==EV_LEAVE){ mx=my=-1; cross(); continue; } if(q->type<EV_DOWN||q->type>EV_WHEEL) continue; mx=w->x+q->x; my=w->y+q->y; if(q->type!=EV_MOVE) mods=state(q->mods); if(!G_.on||!G_.imp) cross();
    if(q->type==EV_MOVE){ if(i+1<n/(int)sizeof*e&&e[i+1].type==EV_MOVE) continue; pointer(6,0,0x40|(btns?0x2000:0)|(btns&256?0x100:0)|(btns&512?0x200:0)|(btns&1024?0x400:0)); }
    else if(q->type==EV_WHEEL){ int k=(int)q->code,b=k>0?5:4; if(k<0) k=-k; while(k--) button(4,b),button(5,b); } else button(q->type==EV_DOWN?4:5,q->code==1?1:q->code==2?3:2); } }

// ---- Making and removing things ----
static void unpix(struct pix*p){ if(p&&!--p->refs){ if(p->px) SC(11,(u64)p->px-16,((u64)p->w*p->h*4+16+4095)&~4095ULL,0,0); free(p); } }
static struct pix*newpix(int w,int h,int depth){ struct pix*p=malloc(sizeof*p); i64 m=w>0&&h>0&&w<=16384&&h<=16384?sys6(9,0,((u64)w*h*4+16+4095)&~4095ULL,3,0x22,-1,0):-1; if(m<0){ free(p); return NULL; } *p=(struct pix){w,h,depth,1,(u32*)(m+16)}; return p; }
static void forget(u32 id){ for(struct res**q=&H[(id^id>>12)&1023];*q;q=&(*q)->next) if((*q)->id==id){ struct res*x=*q; *q=x->next; free(x); return; } }
static void unlinkw(struct win*w){ for(struct win**q=&w->up->kid;*q;q=&(*q)->next) if(*q==w){ *q=w->next; break; } w->next=NULL; }
static void linkw(struct win*w,struct win*up){ struct win**q=&up->kid; while(*q) q=&(*q)->next; *q=w; w->next=NULL; w->up=up; }
static void unmap(struct win*w){
  if(!w->map) return; struct win*u=w->up; w->map=0; u8 r[32]={18}; r32(8)=wid(w); r32(4)=wid(w); deliver(w,1<<17,r); r32(4)=wid(u); deliver(u,1<<19,r); for(struct win*f=focus;f;f=f->up) if(f==w){ focus=NULL; break; } for(struct win*g=G_.w;g;g=g->up) if(g==w){ ungrab(); break; } for(struct win*p=pwin;p;p=p->up) if(p==w){ pwin=NULL; break; }
  if(u==&root) closew(w); else if(viewable(u)){ int x,y; absin(w,&x,&y); exposed(u,(struct rect){x-w->bw,y-w->bw,w->w+2*w->bw,w->h+2*w->bw},1); } }
static void destroy(struct win*w){
  while(w->kid) destroy(w->kid); unmap(w); if(kgrab==w) kgrab=NULL; if(focus==w) focus=NULL; if(pwin==w) pwin=NULL; if(G_.w==w) G_.on=0,G_.w=NULL; for(int i=0;i<nsel;i++) if(S_[i].w==w) S_[i].w=NULL; u8 r[32]={17}; r32(8)=wid(w); r32(4)=wid(w); deliver(w,1<<17,r); r32(4)=wid(w->up); deliver(w->up,1<<19,r); unlinkw(w);
  if(w->t){ closew(w); for(struct top**q=&tops;*q;q=&(*q)->next) if(*q==w->t){ *q=w->t->next; break; } free(w->t); } while(w->prop){ struct prop*p=w->prop; w->prop=p->next; free(p->d); free(p); } while(w->sel){ struct sel*s=w->sel; w->sel=s->next; free(s); } unpix(w->bgp); forget(w->id); free(w); }
static void show(struct win*w){
  if(w->map) return; w->map=1; if(w->up==&root&&!w->ionly){ if(!w->over){ u32 st[2]={1,0},fr[4]={1,1,32,1}; setprop(w,A("WM_STATE"),A("WM_STATE"),32,0,(u8*)st,8); setprop(w,A("_NET_FRAME_EXTENTS"),6,32,0,(u8*)fr,16); } if(openw(w)){ w->map=0; return; } }
  u8 r[32]={19}; r32(8)=wid(w); r[12]=w->over; r32(4)=wid(w); deliver(w,1<<17,r); r32(4)=wid(w->up); deliver(w->up,1<<19,r); if(!viewable(w)) return; if(w->up==&root) configured(w); u8 v[32]={15}; *(u32*)(v+4)=wid(w); deliver(w,1<<16,v); allof(w); cross(); }
static void freegc(struct gc*g){ unpix(g->tile); unpix(g->stip); unpix(g->clipm); free(g->cl); free(g); }
static void drop(struct res*x){ int t=x->type; void*p=x->p; if(t==T_WIN){ destroy(p); return; } forget(x->id); if(t==T_PIX) unpix(p); else if(t==T_GC) freegc(p); else if(t==T_SHM){ struct shm*s=p; SC(67,s->p,0,0,0); free(s); } }
static void bye(int c){
  close(C[c].fd); C[c].fd=-1; free(C[c].in); free(C[c].out); C[c].in=C[c].out=NULL; if(G_.on&&G_.c==c) ungrab();
  for(int i=0;i<1024;i++) for(struct res*x=H[i];x;){ if(x->type==T_WIN||x==NULL){ struct win*w=x->p; for(struct sel**q=&w->sel;*q;) if((*q)->c==c){ struct sel*s=*q; *q=s->next; free(s); } else q=&(*q)->next; } x=x->next; }
  for(struct sel**q=&root.sel;*q;) if((*q)->c==c){ struct sel*s=*q; *q=s->next; free(s); } else q=&(*q)->next; for(int i=0;i<1024;i++) for(;;){ struct res*x=H[i]; while(x&&x->c!=c) x=x->next; if(!x) break; drop(x); } for(int i=0;i<nsel;i++) if(S_[i].c==c) S_[i].w=NULL; }
static void attrs(int c,struct win*w,u32 m,const u8*r){
  int o=0; for(int b=0;b<15;b++) if(m>>b&1){ u32 v=r32(o); o+=4; switch(b){
    case 0: unpix(w->bgp); w->bgp=NULL; w->bgset=0; if(v>1){ struct pix*p=get(v,T_PIX); if(p) p->refs++,w->bgp=p,w->bgset=1; } break; case 1: unpix(w->bgp); w->bgp=NULL; w->bg=v; w->bgset=1; break; case 9: w->over=v&1; break; case 12: w->noprop=v; break;
    case 11: { struct sel**q=&w->sel; while(*q&&(*q)->c!=c) q=&(*q)->next; if(!v){ if(*q){ struct sel*s=*q; *q=s->next; free(s); } } else { if(!*q){ *q=malloc(sizeof**q); **q=(struct sel){NULL,c,0}; } (*q)->mask=v; } } } } }
static void gcset(struct gc*g,u32 m,const u8*r){
  int o=0; for(int b=0;b<23;b++) if(m>>b&1){ u32 v=r32(o); o+=4; switch(b){ case 0: g->func=v&15; break; case 2: g->fg=v; break; case 3: g->bg=v; break; case 4: g->lw=v; break; case 8: g->style=v; break; case 10: case 11: { struct pix*p=get(v,T_PIX),**q=b==10?&g->tile:&g->stip; if(p) p->refs++; unpix(*q); *q=p; break; }
    case 12: g->tx=(i16)v; break; case 13: g->ty=(i16)v; break; case 14: g->font=v; break; case 15: g->sub=v; break; case 16: g->gexp=v; break; case 17: g->cx=(i16)v; break; case 18: g->cy=(i16)v; break; case 19: { struct pix*p=v?get(v,T_PIX):NULL; if(p) p->refs++; unpix(g->clipm); g->clipm=p; free(g->cl); g->cl=NULL; g->ncl=-1; } } } }
static void configure(struct win*w,u32 m,const u8*r){
  int v[7]={w->x,w->y,w->w,w->h,w->bw,0,0},o=0,ox=w->x,oy=w->y,ow=w->w,oh=w->h; for(int b=0;b<7;b++) if(m>>b&1){ v[b]=b<2?(i16)r32(o):(int)r32(o); o+=4; } v[2]=MAX(1,v[2]&0xffff); v[3]=MAX(1,v[3]&0xffff);
  if(m&64){ if(v[6]==0){ struct win*u=w->up; unlinkw(w); linkw(w,u); } else if(v[6]==1){ struct win*u=w->up; unlinkw(w); w->next=u->kid; u->kid=w; } } struct rect was; { int x,y; absin(w,&x,&y); was=(struct rect){x-w->bw,y-w->bw,w->w+2*w->bw,w->h+2*w->bw}; } w->x=v[0]; w->y=v[1]; w->w=v[2]; w->h=v[3]; w->bw=v[4]; int rs=ow!=w->w||oh!=w->h;
  if(w->up==&root){ if(w->t&&w->t->open){ if(rs){ buffer(w->t,w->w,w->h); struct req q={RQ_BUF}; q.w=w->t->bw; q.h=w->t->bh; ask(w->t,q); } if(rs||ox!=w->x||oy!=w->y||(w->over&&(m&64))){ struct req q={RQ_PLACE}; q.x=w->x; q.y=w->y; q.w=w->w; q.h=w->h; ask(w->t,q); } } configured(w); if(rs&&w->map) allof(w); return; }
  configured(w); if(!viewable(w)) return; exposed(w->up,was,1); allof(w); }
static struct win*mkwin(int c,u32 id,struct win*up){ struct win*w=malloc(sizeof*w); memset(w,0,sizeof*w); w->id=id; w->c=c; linkw(w,up); put(id,T_WIN,c,w); return w; }

// ---- The keyboard as X11 programs see it ----
static const char us0[]="\0\0331234567890-=\177\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ",us1[]="\0\033!@#$%^&*()_+\177\tQWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ",jp0[]="\0\0331234567890-^\177\tqwertyuiop@[\r\0asdfghjkl;:`\0]zxcvbnm,./\0*\0 ",jp1[]="\0\033!\"#$%&'()\0=~\177\tQWERTYUIOP`{\r\0ASDFGHJKL+*~\0}ZXCVBNM<>?\0*\0 ";   // Same as in kernel/dev.c
static u32 keysym(int kc,int shift){
  static const u16 sp[][2]={{1,0xff1b},{14,0xff08},{15,0xff09},{28,0xff0d},{29,0xffe3},{42,0xffe1},{54,0xffe2},{56,0xffe9},{58,0xffe5},{59,0xffbe},{60,0xffbf},{61,0xffc0},{62,0xffc1},{63,0xffc2},{64,0xffc3},{65,0xffc4},{66,0xffc5},{67,0xffc6},{68,0xffc7},{87,0xffc8},{88,0xffc9},{96,0xff8d},{97,0xffe4},{98,0xffaf},{100,0xffea},{102,0xff50},{103,0xff52},{104,0xff55},{105,0xff51},{106,0xff53},{107,0xff57},{108,0xff54},{109,0xff56},{110,0xff63},{111,0xffff},{125,0xffeb},{126,0xffec},{71,0xff50},{72,0xff52},{73,0xff55},{75,0xff51},{77,0xff53},{79,0xff57},{80,0xff54},{81,0xff56},{82,0xff63},{83,0xffff}};
  static int jp=-1; if(jp<0){ char b[8]={0}; i64 f=open("/dev/keymap",0,0); jp=1; if(f>=0){ read(f,b,7); close(f); jp=b[0]!='u'; } } int e=kc-8; if(e==15&&shift) return 0xfe20; for(int i=0;i<(int)(sizeof sp/sizeof*sp);i++) if(sp[i][0]==e) return sp[i][1]; if(e==89) return shift?'_':'\\'; if(e==124) return shift?'|':'\\'; if(e==86) return shift?'_':'\\'; if(e<1||e>=58) return 0; return (u8)(jp?shift?jp1:jp0:shift?us1:us0)[e]; }

// ---- The clipboard ----
// While no program owns CLIPBOARD, x11 answers for the clipboard of Lamella (/dev/clip). When a program takes it, x11 asks for the text at once and passes it on.
static struct win cw; static int cf=-1; static u8*inc; static u32 incn;   // cw: a window that nobody sees, which asks and answers  inc: a long text that comes in pieces
#define CLIP A("CLIPBOARD")
static int clipsel(void){ for(int i=0;i<nsel;i++) if(S_[i].atom==CLIP) return i; return -1; }
static int cliphas(void){ int v[2]={0,0}; if(cf<0) return 0; ioctl(cf,0x4c20,v); return v[1]; }
static void clipstart(void){ cw.id=CLIPW; cw.c=-1; cw.up=&root; cw.w=cw.h=1; put(CLIPW,T_WIN,-1,&cw); cf=open("/dev/clip",O_RDWR|O_CLOEXEC,0); cliphas(); }
static void clipask(int ci,u32 owner){ if(cf<0) return; u8 e[32]={30}; *(u32*)(e+4)=now_; *(u32*)(e+8)=owner; *(u32*)(e+12)=CLIPW; *(u32*)(e+16)=CLIP; *(u32*)(e+20)=A("UTF8_STRING"); *(u32*)(e+24)=A("LAMELLA_CLIP"); event(ci,e); }
static void clipin(const u8*b,u32 n){ if(n&&n<=1<<20) write(cf,b,n); }
static void clipgot(int more){   // The answer is in the property. INCR: it comes in pieces, the next one after each is deleted, and an empty one ends it
  u32 a=A("LAMELLA_CLIP"); struct prop*p=prop(&cw,a); if(!p) return; if(p->type==A("INCR")){ free(inc); inc=malloc(1); incn=0; delprop(&cw,a); return; }
  if(inc){ if(!more) return; u32 n=p->n; if(n&&incn+n<=1<<20){ inc=realloc(inc,incn+n+1); memcpy(inc+incn,p->d,n); } incn+=n; delprop(&cw,a); if(n) return; clipin(inc,incn); free(inc); inc=NULL; return; } if(more) return; clipin(p->d,p->n); delprop(&cw,a); }
static void clipnew(void){ cliphas(); int i=clipsel(); if(i<0||!S_[i].w) return; u8 r[32]={29}; r32(4)=now_; r32(8)=wid(S_[i].w); r32(12)=CLIP; event(S_[i].c,r); S_[i].w=NULL; }   // Somebody else copied: the program loses it
static u32 clipgive(u32 to,u32 target,u32 pr){   // Puts what is wanted into a property of the window that asks. 0 = we do not have that
  struct win*w=get(to,T_WIN); if(!w||!cliphas()) return 0; if(!pr) pr=target; u32 u8s=A("UTF8_STRING"),t[]={A("TARGETS"),u8s,A("text/plain;charset=utf-8"),A("text/plain"),31,A("TEXT")}; if(target==t[0]){ setprop(w,pr,4,32,0,(u8*)t,sizeof t); return pr; }
  int k=1; while(k<6&&t[k]!=target) k++; if(k==6) return 0; int cap=65536,n=0; u8*b=malloc(cap); i64 r,f=open("/dev/clip",O_CLOEXEC,0); while((r=read(f,b+n,cap-n))>0){ n+=r; if(n==cap) b=realloc(b,cap*=2); } close(f); if(r<0){ free(b); return 0; } setprop(w,pr,k==5?u8s:target,8,0,b,n); free(b); return pr; }

// ---- Requests ----
static u32 named(const u8*s,int n){ static const struct { const char*n; u32 c; } t[]={{"white",0xffffff},{"black",0},{"red",0xff0000},{"green",0xff00},{"blue",0xff},{"gray",0xbebebe},{"grey",0xbebebe},{"yellow",0xffff00}}; for(int i=0;i<8;i++) if((int)strlen(t[i].n)==n){ int k=0; while(k<n&&(s[k]|32)==t[i].n[k]) k++; if(k==n) return t[i].c; } return 0x808080; }
static void rgb16(u8*r,int o,u32 c){ r16(o)=(c>>16&255)*257; r16(o+2)=(c>>8&255)*257; r16(o+4)=(c&255)*257; }
static struct gc*dgc(struct cl*c,const u8*r,int op,int d,int g){ struct gc*x=get(r32(g),T_GC); if(!x){ err(c,13,r32(g),op); return NULL; } if(!target(r32(d),x)){ err(c,9,r32(d),op); return NULL; } return x; }
static u32*bits(const u8*q,int fmt,int depth,int w,int h,int pad,struct gc*g,u32 len){   // Any picture format to 32 bits for each pixel
  static u32*b; static u64 cap; u64 z=(u64)w*h*4; if(z>cap) free(b),b=malloc(cap=z); int one=depth==1||fmt<2,st=one?(w+pad+31)/32*4:depth==8?(w+3)&~3:w*4; if((u64)st*h>len) return NULL;
  for(int y=0;y<h;y++){ const u8*s=q+(i64)y*st; u32*o=b+(i64)y*w; if(!one&&depth!=8){ memcpy(o,s,w*4); continue; } for(int x=0;x<w;x++) o[x]=one?(s[(x+pad)>>3]>>((x+pad)&7)&1?fmt==0?g->fg:1:fmt==0?g->bg:0):s[x]; } return b; }
static int source(u32 id,int x,int y,int w,int h,u32*o){   // Reads a part of a drawable. What is outside becomes 0
  struct win*sw_=get(id,T_WIN); struct surf s; int W,H_; if(sw_){ int a,b; struct win*t=topw(sw_); if(!t||!t->t||!t->t->px){ memset(o,0,(u64)w*h*4); return 0; } absin(sw_,&a,&b); s=(struct surf){t->t->px,t->t->bw}; x+=a; y+=b; W=t->t->bw; H_=t->t->bh; } else { struct pix*p=get(id,T_PIX); if(!p) return -1; s=(struct surf){p->px,p->w}; W=p->w; H_=p->h; }
  for(int j=0;j<h;j++){ int yy=y+j,a=MAX(0,-x),b=MIN(w,W-x); u32*q=o+(i64)j*w; if(yy<0||yy>=H_||a>=b){ memset(q,0,w*4); continue; } memset(q,0,a*4); memcpy(q+a,s.px+(i64)yy*s.stride+x+a,(b-a)*4); if(b<w) memset(q+b,0,(w-b)*4); } return 0; }
// The pictures of a program are read straight from its memory. A size that goes past the end of that memory is refused
static void shm(int ci,const u8*r,u32 len){
  struct cl*c=&C[ci]; int op=r[1]; if(op==0){ u8*q=rep(c,0); q[1]=0; *(u16*)(q+8)=1; *(u16*)(q+10)=1; q[16]=2; return; } if(len<8){ err(c,16,0,134); return; }
  if(op==1){ u64 b[14]; int id=r32(8); if(len<16||SC(31,id,2,b,0)<0){ err(c,130,r32(4),134); return; } i64 m=SC(30,id,0,010000,0); if(m<0&&m>-4096){ err(c,10,id,134); return; } struct shm*s=malloc(sizeof*s); s->p=(u8*)m; s->n=b[6]; put(r32(4),T_SHM,ci,s); return; }
  if(op==2){ struct res*x=find(r32(4),T_SHM); if(!x){ err(c,130,r32(4),134); return; } drop(x); return; }
  if(op!=3){ err(c,op==4||op==5?17:1,0,134); return; } if(len<40){ err(c,16,0,134); return; } struct shm*s=get(r32(32),T_SHM); if(!s){ err(c,130,r32(32),134); return; } struct gc*g=dgc(c,r,134,4,8); if(!g) return;
  u32 tw=r16(12),th=r16(14),sx=r16(16),sy=r16(18),w=r16(20),h=r16(22); u64 off=r32(36); if(r[28]<24||r[29]!=2||sx+w>tw||sy+h>th||off>s->n||(u64)tw*th*4>s->n-off||(off&3)){ err(c,2,0,134); return; } if(w&&h) blit(g,(u32*)(s->p+off)+(u64)sy*tw+sx,tw,i16_(24),i16_(26),w,h);
  if(r[30]){ u8 e[32]={65}; *(u32*)(e+4)=r32(4); *(u16*)(e+8)=3; e[10]=134; *(u32*)(e+12)=r32(32); *(u32*)(e+16)=r32(36); event(ci,e); } }
static void request(int ci,u8*r,u32 len){
  struct cl*c=&C[ci]; int op=r[0]; struct win*w=NULL; struct gc*g; u8*q; if((op>=2&&op<=15&&op!=5&&op!=9&&op!=11&&op!=14)||(op>=18&&op<=21)||op==5||op==9||op==11||op==61){ w=get(r32(4),T_WIN); if(!w){ err(c,3,r32(4),op); return; } }
  switch(op){
  case 1: { struct win*u=get(r32(8),T_WIN); if(!u){ err(c,3,r32(8),op); return; } w=mkwin(ci,r32(4),u); w->x=i16_(12); w->y=i16_(14); w->w=MAX(1,r16(16)); w->h=MAX(1,r16(18)); w->bw=u==&root?0:r16(20); w->ionly=r16(22)==2||(r16(22)==0&&u->ionly); attrs(ci,w,r32(28),r+32); u32 p=wid(u),id=w->id; u8 r[32]={16}; r32(4)=p; r32(8)=id; r16(12)=w->x; r16(14)=w->y; r16(16)=w->w; r16(18)=w->h; r16(20)=w->bw; r[22]=w->over; deliver(u,1<<19,r); break; }
  case 2: attrs(ci,w,r32(8),r+12); break;
  case 3: { u8*r=rep(c,12); r32(8)=VIS; r16(12)=w->ionly?2:1; r32(16)=~0u; r[25]=1; r[26]=w->map?viewable(w)?2:1:0; r[27]=w->over; r32(28)=CMAP; r32(32)=masksof(w); for(struct sel*s=w->sel;s;s=s->next) if(s->c==ci) r32(36)=s->mask; r16(40)=w->noprop; break; }
  case 4: if(w!=&root&&w!=&cw) destroy(w); break; case 5: while(w->kid) destroy(w->kid); break; case 6: break;
  case 7: { struct win*u=get(r32(8),T_WIN); if(!u||w==&root||w==&cw||u==&cw) break; int m=w->map; unmap(w); unlinkw(w); linkw(w,u); w->x=i16_(12); w->y=i16_(14); u32 a=wid(w),b=wid(u); u8 r[32]={21}; r32(8)=a; r32(12)=b; r16(16)=w->x; r16(18)=w->y; r[20]=w->over; r32(4)=a; deliver(w,1<<17,r); r32(4)=b; deliver(u,1<<19,r); if(m) show(w); break; }
  case 8: if(w!=&root&&w!=&cw) show(w); break; case 9: for(struct win*k=w->kid;k;k=k->next) show(k); break; case 10: if(w!=&root&&w!=&cw) unmap(w); break; case 11: for(struct win*k=w->kid;k;k=k->next) unmap(k); break;
  case 12: if(w!=&root&&w!=&cw) configure(w,r16(8),r+12); break; case 13: break;
  case 14: { u32 id=r32(4); w=get(id,T_WIN); struct pix*p=w?NULL:get(id,T_PIX); if(!w&&!p){ err(c,9,id,op); return; } u8*r=rep(c,0); r[1]=w?24:p->depth; r32(8)=ROOT; r16(12)=w?w->x:0; r16(14)=w?w->y:0; r16(16)=w?w->w:p->w; r16(18)=w?w->h:p->h; r16(20)=w?w->bw:0; break; }
  case 15: { int n=0; for(struct win*k=w->kid;k;k=k->next) n++; u8*r=rep(c,n*4); r32(8)=ROOT; r32(12)=wid(w->up); r16(16)=n; n=0; for(struct win*k=w->kid;k;k=k->next) r32(32+4*n++)=wid(k); break; }
  case 16: { u32 a=atom((char*)r+8,r16(4),r[1]); u8*r=rep(c,0); r32(8)=a; break; }
  case 17: { u32 a=r32(4); if(!a||a>(u32)nat){ err(c,5,a,op); return; } int n=strlen(AT[a-1]); u8*r=rep(c,n); r16(8)=n; memcpy(r+32,AT[a-1],n); break; }
  case 18: { int f=r[16]; u32 n=r32(20)*(f/8); if(n>len-24) break; setprop(w,r32(8),r32(12),f,r[1],r+24,n); if(w->t&&(r32(8)==39||r32(8)==A("_NET_WM_NAME"))) title(w); if(w==&cw&&inc) clipgot(1); break; } case 19: delprop(w,r32(8)); break;
  case 20: { struct prop*p=prop(w,r32(8)); u32 ty=r32(12),at=r32(16)*4,n=r32(20),del=r[1]; if(!p){ rep(c,0); break; } if(ty&&ty!=p->type){ u8*r=rep(c,0); r[1]=p->fmt; r32(8)=p->type; r32(12)=p->n; break; } if(at>p->n){ err(c,2,at,op); return; } n=n>p->n/4?p->n-at:MIN(n*4,p->n-at); u8*r=rep(c,n); r[1]=p->fmt; r32(8)=p->type; r32(12)=p->n-at-n; r32(16)=n/(p->fmt/8); memcpy(r+32,p->d+at,n); if(del&&at+n==p->n) delprop(w,p->atom); break; }
  case 21: { int n=0; for(struct prop*p=w->prop;p;p=p->next) n++; u8*r=rep(c,n*4); r16(8)=n; n=0; for(struct prop*p=w->prop;p;p=p->next) r32(32+4*n++)=p->atom; break; }
  case 22: { u32 a=r32(8); w=get(r32(4),T_WIN); int i=0; while(i<nsel&&S_[i].atom!=a) i++; if(i==32) break; if(i==nsel) nsel++,S_[i].w=NULL,S_[i].atom=a; if(S_[i].w&&(S_[i].w!=w||S_[i].c!=ci)){ u8 r[32]={29}; r32(4)=now_; r32(8)=wid(S_[i].w); r32(12)=a; event(S_[i].c,r); } S_[i].w=w; S_[i].c=ci; S_[i].time=now_; if(w&&a==CLIP) free(inc),inc=NULL,clipask(ci,wid(w)); break; }
  case 23: { u32 a=r32(4),o=0; for(int i=0;i<nsel;i++) if(S_[i].atom==a) o=wid(S_[i].w); if(!o&&a==CLIP&&cliphas()) o=CLIPW; u8*r=rep(c,0); r32(8)=o; break; }
  case 24: { u32 a=r32(8); int i=0; while(i<nsel&&S_[i].atom!=a) i++; u8 e[32]={0}; if(i<nsel&&S_[i].w){ e[0]=30; *(u32*)(e+4)=now_; *(u32*)(e+8)=wid(S_[i].w); *(u32*)(e+12)=r32(4); *(u32*)(e+16)=a; *(u32*)(e+20)=r32(12); *(u32*)(e+24)=r32(16); event(S_[i].c,e); } else { u32 got=a==CLIP?clipgive(r32(4),r32(12),r32(16)):0; e[0]=31; *(u32*)(e+20)=got; *(u32*)(e+4)=now_; *(u32*)(e+8)=r32(4); *(u32*)(e+12)=a; *(u32*)(e+16)=r32(12); event(ci,e); } break; }
  case 25: { u32 d=r32(4),m=r32(8); w=d==0?pwin:d==1?focus:get(d,T_WIN); if(!w) break; u8 e[32]; memcpy(e,r+12,32); if(w==&cw){ if((e[0]&127)==31&&*(u32*)(e+20)) clipgot(0); break; } e[0]|=0x80; if(!m){ if(w!=&root) event(w->c,e); break; } for(;w;w=w->up) if(deliver(w,m,e)||!r[1]) break; break; }
  case 26: { w=get(r32(4),T_WIN); int st=0; if(!w||!viewable(w)) st=3; else if(G_.on&&!G_.imp&&G_.c!=ci) st=1; else { if(G_.on&&!G_.imp&&topw(G_.w)!=topw(w)) ungrab(); G_.on=1; G_.imp=0; G_.c=ci; G_.w=w; G_.own=r[1]; G_.mask=r16(8); grabbed(); } u8*r=rep(c,0); r[1]=st; break; } case 27: if(G_.on&&G_.c==ci) ungrab(); break;
  case 30: if(G_.on&&G_.c==ci) G_.mask=r16(12); break; case 31: kgrab=get(r32(4),T_WIN); rep(c,0); break; case 32: kgrab=NULL; break; case 28: case 29: case 33: case 34: case 35: case 36: case 37: break;
  case 38: { int x,y,a,b; struct win*k=get(r32(4),T_WIN); if(!k){ err(c,3,r32(4),op); return; } absroot(k,&x,&y); struct win*u=under(mx,my,&a,&b); while(u&&u->up!=k) u=u->up; u8*r=rep(c,0); r[1]=1; r32(8)=ROOT; r32(12)=wid(u); r16(16)=mx; r16(18)=my; r16(20)=mx-x; r16(22)=my-y; r16(24)=mods|btns; break; }
  case 39: rep(c,0); break; case 40: { struct win*a=get(r32(4),T_WIN),*b=get(r32(8),T_WIN); if(!a||!b){ err(c,3,r32(4),op); return; } int ax,ay,bx,by,x=i16_(12),y=i16_(14); absroot(a,&ax,&ay); absroot(b,&bx,&by); u8*r=rep(c,0); r[1]=1; x+=ax-bx; y+=ay-by; r16(12)=x; r16(14)=y; for(struct win*k=b->kid;k;k=k->next) if(k->map&&x>=k->x&&y>=k->y&&x<k->x+k->w&&y<k->y+k->h) r32(8)=wid(k); break; }
  case 41: break; case 42: { u32 f=r32(4); setfocus(f==1?&root:f?get(f,T_WIN):NULL); break; } case 43: { u8*r=rep(c,0); r[1]=1; r32(8)=focus?wid(focus):1; break; } case 44: rep(c,8); break;
  case 45: put(r32(4),T_FONT,ci,NULL); break; case 46: case 60: case 54: case 95: case 79: { struct res*x=find(r32(4),0); if(x&&x->type!=T_WIN&&x->type!=T_SHM) drop(x); break; }
  case 47: { u8*r=rep(c,28); for(int o=8;o<=24;o+=16){ r16(o+2)=8; r16(o+4)=8; r16(o+6)=12; r16(o+8)=4; } r16(40)=32; r16(42)=255; r16(44)=32; r[51]=1; r16(52)=12; r16(54)=4; break; }
  case 48: { int n=(len-8)/2-(r[1]&1); u8*r=rep(c,0); r16(8)=r16(12)=12; r16(10)=r16(14)=4; r32(16)=r32(24)=n*8; break; } case 49: { u8*r=rep(c,6); r16(8)=1; memcpy(r+32,"\5fixed",6); break; } case 50: { u8*r=rep(c,28); (void)r; break; } case 51: break; case 52: rep(c,0); break;
  case 53: { struct pix*p=newpix(r16(12),r16(14),r[1]); if(!p){ err(c,11,r32(4),op); return; } put(r32(4),T_PIX,ci,p); break; }
  case 55: g=malloc(sizeof*g); memset(g,0,sizeof*g); g->func=3; g->bg=1; g->gexp=1; g->ncl=-1; gcset(g,r32(12),r+16); put(r32(4),T_GC,ci,g); break; case 56: if((g=get(r32(4),T_GC))) gcset(g,r32(8),r+12); else err(c,13,r32(4),op); break;
  case 57: { struct gc*a=get(r32(4),T_GC),*b=get(r32(8),T_GC); if(!a||!b) break; u32 m=r32(12); struct gc o=*b; *b=*a; if(b->tile) b->tile->refs++; if(b->stip) b->stip->refs++; if(b->clipm) b->clipm->refs++; b->cl=NULL; if(a->ncl>0){ b->cl=malloc(a->ncl*sizeof*b->cl); memcpy(b->cl,a->cl,a->ncl*sizeof*b->cl); } if(!(m&4)) b->fg=o.fg; if(!(m&8)) b->bg=o.bg; if(!(m&1)) b->func=o.func; unpix(o.tile); unpix(o.stip); unpix(o.clipm); free(o.cl); break; }
  case 58: break; case 59: if((g=get(r32(4),T_GC))){ int n=(len-12)/8; g->cx=i16_(8); g->cy=i16_(10); unpix(g->clipm); g->clipm=NULL; free(g->cl); g->cl=malloc(n*sizeof*g->cl+1); g->ncl=n; for(int i=0;i<n;i++) g->cl[i]=(struct rect){i16_(12+i*8),i16_(14+i*8),r16(16+i*8),r16(18+i*8)}; } break;
  case 61: { int x=i16_(8),y=i16_(10),a=r16(12),b=r16(14); if(!a) a=w->w-x; if(!b) b=w->h-y; if(w->bgset&&target(wid(w),NULL)){ struct gc k={3,w->bgp?1:0,0,0,0,0,0,0,0,-1,w->bg}; k.tile=w->bgp; fill(&k,x,y,a,b); } if(r[1]){ int ax,ay; absin(w,&ax,&ay); int s=w->bgset; w->bgset=0; exposed(w,(struct rect){ax+x,ay+y,a,b},0); w->bgset=s; } break; }
  case 62: case 63: { int a=r16(24),b=r16(26); u32 id=r32(8); if(!(g=dgc(c,r,op,8,12))) return; if((u64)a*b>64<<20) break; u32*t=malloc((u64)a*b*4+4); if(source(r32(4),i16_(16),i16_(18),a,b,t)){ err(c,9,r32(4),op); free(t); return; } if(op==63){ u32 m=r32(28); for(int i=0;i<a*b;i++) t[i]=t[i]&m?g->fg:g->bg; } blit(g,t,a,i16_(20),i16_(22),a,b); free(t); if(g->gexp){ u8 r[32]={14}; r32(4)=id; r[10]=op; event(ci,r); } break; }
  case 64: if(!(g=dgc(c,r,op,4,8))) return; { int x=0,y=0; for(u32 i=12;i+4<=len;i+=4){ if(r[1]) x+=i16_(i),y+=i16_(i+2); else x=i16_(i),y=i16_(i+2); fill(g,x,y,1,1); } } break;
  case 65: if(!(g=dgc(c,r,op,4,8))) return; { int x=0,y=0; for(u32 i=12;i+4<=len;i+=4){ int a=i16_(i),b=i16_(i+2); if(r[1]&&i>12) a+=x,b+=y; if(i>12) line(g,x,y,a,b); x=a; y=b; } } break;
  case 66: if(!(g=dgc(c,r,op,4,8))) return; for(u32 i=12;i+8<=len;i+=8) line(g,i16_(i),i16_(i+2),i16_(i+4),i16_(i+6)); break;
  case 67: if(!(g=dgc(c,r,op,4,8))) return; for(u32 i=12;i+8<=len;i+=8){ int x=i16_(i),y=i16_(i+2),a=r16(i+4),b=r16(i+6); line(g,x,y,x+a,y); line(g,x+a,y,x+a,y+b); line(g,x+a,y+b,x,y+b); line(g,x,y+b,x,y); } break;
  case 68: case 71: if(!(g=dgc(c,r,op,4,8))) return; for(u32 i=12;i+12<=len;i+=12) arc(g,i16_(i),i16_(i+2),r16(i+4),r16(i+6),i16_(i+8),i16_(i+10),op==71); break;
  case 69: if(!(g=dgc(c,r,op,4,8))) return; { int n=MIN(512,(len-16)/4); static int p[1024]; for(int i=0;i<n;i++){ p[i*2]=i16_(16+i*4); p[i*2+1]=i16_(18+i*4); if(r[13]&&i) p[i*2]+=p[i*2-2],p[i*2+1]+=p[i*2-1]; } poly(g,p,n); } break;
  case 70: if(!(g=dgc(c,r,op,4,8))) return; for(u32 i=12;i+8<=len;i+=8) fill(g,i16_(i),i16_(i+2),r16(i+4),r16(i+6)); break;
  case 72: { int a=r16(12),b=r16(14); if(!(g=dgc(c,r,op,4,8))) return; if(!a||!b) break; u32*t=bits(r+24,r[1],r[21],a,b,r[20],g,len-24); if(!t){ err(c,16,0,op); return; } blit(g,t,a,i16_(16),i16_(18),a,b); break; }
  case 73: { int a=r16(12),b=r16(14); u32 id=r32(4); struct pix*p=get(id,T_PIX); int dep=p?p->depth:24,x=i16_(8),y=i16_(10); if((u64)a*b>64<<20) break; u32*t=malloc((u64)a*b*4+4); if(source(id,x,y,a,b,t)){ err(c,9,id,op); free(t); return; } int st=dep==1?(a+31)/32*4:dep==8?(a+3)&~3:a*4; u8*r=rep(c,st*b); r[1]=dep; r32(8)=p?0:VIS; for(int j=0;j<b;j++){ u8*o=r+32+(i64)j*st; u32*s=t+(i64)j*a; if(dep>8) memcpy(o,s,a*4); else for(int i=0;i<a;i++) if(dep==8) o[i]=s[i]; else if(s[i]) o[i>>3]|=1<<(i&7); } free(t); break; }
  case 74: case 75: if(!(g=dgc(c,r,op,4,8))) return; { int x=i16_(12),y=i16_(14); for(u32 i=16;i+2<=len;){ int n=r[i]; if(n==255){ i+=5; continue; } if(!n) break; x+=(signed char)r[i+1]; int z=op==75?n*2:n; if(i+2+z>len) break; text(g,x,y,r+i+2,n,op==75,0); x+=n*8; i+=2+z; } } break;
  case 76: case 77: if(!(g=dgc(c,r,op,4,8))) return; if(16+(op==77?2u:1u)*r[1]<=len) text(g,i16_(12),i16_(14),r+16,r[1],op==77,1); break;
  case 78: put(r32(4),T_CM,ci,NULL); break; case 80: case 81: case 82: case 86: case 88: case 89: case 90: break; case 83: { u8*r=rep(c,4); r16(8)=1; r32(32)=CMAP; break; }
  case 84: { u32 p=(r16(8)>>8)<<16|(r16(10)>>8)<<8|r16(12)>>8; u8*r=rep(c,0); rgb16(r,8,p); r32(16)=p; break; } case 85: { u32 p=named(r+12,r16(8)); u8*r=rep(c,0); r32(8)=p; rgb16(r,12,p); rgb16(r,18,p); break; } case 92: { u32 p=named(r+12,r16(8)); u8*r=rep(c,0); rgb16(r,8,p); rgb16(r,14,p); break; }
  case 91: { int n=(len-8)/4; q=r+8; u32*v=(u32*)q; u8*r=rep(c,n*8); r16(8)=n; for(int i=0;i<n;i++) rgb16(r,32+i*8,v[i]); break; }
  case 93: case 94: put(r32(4),T_CUR,ci,NULL); break; case 96: break; case 97: { int a=r16(8),b=r16(10); u8*r=rep(c,0); r16(8)=a; r16(10)=b; break; }
  case 98: { int n=r16(4),big=n==12&&!memcmp(r+8,"BIG-REQUESTS",12),sm=n==7&&!memcmp(r+8,"MIT-SHM",7); if(debug) eprintf("x11: asks for %.*s\n",n,r+8),write(2,r+8,n),write(2,"\n",1); u8*r=rep(c,0); r[8]=big|sm; r[9]=big?133:sm?134:0; r[10]=sm?65:0; r[11]=sm?130:0; break; } case 99: { u8*r=rep(c,21); r[1]=2; memcpy(r+32,"\14BIG-REQUESTS\7MIT-SHM",21); break; } case 134: shm(ci,r,len); break; case 133: { c->big=1; u8*r=rep(c,0); r32(8)=4<<20; break; }
  case 100: case 102: case 104: case 105: case 107: case 109: case 111: case 112: case 113: case 114: case 115: case 127: break; case 101: { int f=r[4],n=r[5]; u8*r=rep(c,n*8); r[1]=2; for(int i=0;i<n;i++) r32(32+i*8)=keysym(f+i,0),r32(36+i*8)=keysym(f+i,1); break; }
  case 103: { u8*r=rep(c,20); r[1]=1; break; } case 106: { u8*r=rep(c,0); r16(8)=r16(10)=1; r16(12)=4; break; } case 108: rep(c,0); break; case 110: rep(c,0); break; case 116: rep(c,0); break; case 117: { u8*r=rep(c,8); r[1]=5; for(int i=0;i<5;i++) r[32+i]=i+1; break; } case 118: rep(c,0); break;
  case 119: { u8*r=rep(c,16); r[1]=2; static const u8 m[16]={50,62,66,0,37,105,64,108,0,0,0,0,133,134,0,0}; memcpy(r+32,m,16); break; }
  default: err(c,1,0,op); } }

// ---- Connections ----
static void hello(int ci){
  struct cl*c=&C[ci]; int d[2]; i64 f=open("/dev/display",O_RDWR|O_CLOEXEC,0); if(f>=0&&ioctl(f,0x4c01,d)>=0) sw=d[0],sh=d[1]; close(f); root.w=sw; root.h=sh-40; static const u8 dep[4]={1,8,24,32}; int vl=8,n=32+vl+4*8+40+4*8+24; u8*r=room(c,8+n); r[0]=1; r16(2)=11; r16(6)=n/4; r+=8; r32(0)=1; r32(4)=(ci+1)<<21; r32(8)=0x1fffff; r16(16)=vl; r16(18)=65535; r[20]=1; r[21]=4; r[24]=32; r[25]=32; r[26]=8; r[27]=255; memcpy(r+32,"Lamella",7); r+=32+vl;
  for(int i=0;i<4;i++,r+=8) r[0]=dep[i],r[1]=dep[i]==1?1:dep[i]==8?8:32,r[2]=32; r32(0)=ROOT; r32(4)=CMAP; r32(8)=0xffffff; r32(16)=0; r16(20)=root.w; r16(22)=root.h; r16(24)=root.w*254/960; r16(26)=root.h*254/960; r16(28)=r16(30)=1; r32(32)=VIS; r[38]=24; r[39]=4; r+=40; r[0]=24; r16(2)=1; r+=8; r32(0)=VIS; r[4]=4; r[5]=8; r16(6)=256; r32(8)=0xff0000; r32(12)=0xff00; r32(16)=0xff; r+=24; r[0]=1; r+=8; r[0]=8; r+=8; r[0]=32; c->ok=1; }
static void feed(int ci){
  struct cl*c=&C[ci]; for(int k=0;k<64;k++){ if(c->cap-c->n<65536){ c->cap=c->cap*2+131072; c->in=realloc(c->in,c->cap); } i64 n=read(c->fd,c->in+c->n,c->cap-c->n-1); if(n==-11) break; if(n<=0){ c->dead=1; break; } c->n+=n; u32 at=0;
    for(;;){ u8*r=c->in+at; u32 have=c->n-at; if(!c->ok){ if(have<12) break; u32 z=12+((r16(6)+3)&~3)+((r16(8)+3)&~3); if(have<z) break; if(r[0]!='l'){ c->dead=1; return; } at+=z; hello(ci); continue; } if(have<4) break; u32 z=r16(2)*4,h=0; if(!z){ if(have<8) break; z=r32(4)*4; h=4; if(z<8||z>64<<20){ c->dead=1; return; } } if(have<z) break; c->seq++; if(h) memmove(r+4,r,4),r+=4; if(debug>1) eprintf("x11: %d request %d length %d\n",ci,r[0],z-h); request(ci,r,z-h); at+=z; if(c->dead) return; }
    memmove(c->in,c->in+at,c->n-at); c->n-=at; } if(c->cap>1<<20&&!c->n){ free(c->in); c->in=NULL; c->cap=0; } }
static int bind_(const char*p,int abs){ struct { u16 fam; char p[108]; } a={1,{0}}; strcpy(a.p+abs,p); i64 f=SC(41,1,1|04000|O_CLOEXEC,0,0); if(f<0||SC(49,f,&a,2+abs+strlen(p)+!abs,0)<0||SC(50,f,16,0,0)<0){ close(f); return -1; } return f; }
int main(int argc,char**argv){
  for(int i=1;i<argc;i++) if(!strcmp(argv[i],"--debug")) debug++; g_init(); sigset(13,(void*)1); sv=open(GDIR"/server",O_WR|04000|O_CLOEXEC,0); if(sv<0){ eprintf("x11: the desktop is not running (type: desktop)\n"); return 1; } mkdir("/tmp/.X11-unix",01777); unlink("/tmp/.X11-unix/X0"); int l[2]={bind_("/tmp/.X11-unix/X0",0),bind_("/tmp/.X11-unix/X0",1)}; if(l[0]<0){ eprintf("x11: cannot listen\n"); return 1; }
  for(const char*s=pre;*s;){ const char*e=s; while(*e&&*e!=' ') e++; atom(s,e-s,0); s=*e?e+1:e; } root.id=ROOT; root.map=1; root.c=-1; clipstart(); mx=my=-1; for(int i=0;i<MAXC;i++) C[i].fd=-1;
  for(;;){
    static struct pollfd p[MAXC+301]; static struct top*tt[300]; int n=0; p[n++]=(struct pollfd){l[0],1,0}; p[n++]=(struct pollfd){l[1],1,0}; p[n++]=(struct pollfd){sv,0,0}; for(int i=0;i<MAXC;i++) p[n++]=(struct pollfd){C[i].fd,1|(C[i].on?4:0),0}; int nt=0; for(struct top*t=tops;t&&nt<290;t=t->next) if(t->open) tt[nt]=t,p[n++]=(struct pollfd){t->ef,1,0},nt++; int cp=n; p[n++]=(struct pollfd){cf,1,0};
    i64 r=SC(7,p,n,-1,0); if((r<0&&r!=-4)||p[2].re) return 0;   // The desktop ended
    now_=now_ms(); if(p[cp].re&1) clipnew(); for(int k=0;k<2;k++) if(p[k].re&1){ i64 f=SC(288,l[k],0,0,04000|O_CLOEXEC); int i=0; while(i<MAXC&&C[i].fd>=0) i++; if(f>=0&&i==MAXC) close(f); else if(f>=0){ memset(&C[i],0,sizeof C[i]); C[i].fd=f; } }
    for(int i=0;i<nt;i++) if(p[3+MAXC+i].re){ struct top*t=tops; while(t&&t!=tt[i]) t=t->next; if(!t||!t->open) continue; input(t); }
    for(int i=0;i<MAXC;i++) if(p[3+i].re&&C[i].fd>=0) feed(i); for(struct top*t=tops;t;t=t->next) if(t->dirty&&t->open){ struct req q={RQ_DAMAGE}; q.x=t->d.x; q.y=t->d.y; q.w=t->d.w; q.h=t->d.h; ask(t,q); t->dirty=0; }
    for(int i=0;i<MAXC;i++){ if(C[i].fd>=0&&C[i].on&&!C[i].dead) out(&C[i]); if(C[i].fd>=0&&C[i].dead) bye(i); } } }
