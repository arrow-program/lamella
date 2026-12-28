#include "gui.h"
int r_and(struct rect a,struct rect b,struct rect*o){ int x=MAX(a.x,b.x),y=MAX(a.y,b.y),w=MIN(a.x+a.w,b.x+b.w)-x,h=MIN(a.y+a.h,b.y+b.h)-y; if(w<=0||h<=0) return 0; if(o) *o=(struct rect){x,y,w,h}; return 1; }
static void span(u32*p,int n,u32 c){ if(n&&((u64)p&4)) *p++=c,n--; u64 q=n>>1; __asm__ volatile("rep stosq":"+D"(p),"+c"(q):"a"(c|(u64)c<<32):"memory"); if(n&1) *p=c; }
void g_fill(struct surf*s,int x,int y,int w,int h,u32 c){ struct rect r; if(!r_and((struct rect){x,y,w,h},s->c,&r)) return; u32*p=s->px+(i64)(r.y-s->oy)*s->stride+r.x-s->ox; for(int i=0;i<r.h;i++,p+=s->stride) span(p,r.w,c); }
void g_frame(struct surf*s,int x,int y,int w,int h,u32 c){ g_fill(s,x,y,w,1,c); g_fill(s,x,y+h-1,w,1,c); g_fill(s,x,y+1,1,h-2,c); g_fill(s,x+w-1,y+1,1,h-2,c); }
struct theme T; int g_theme=-1; u32 g_ink;
static const struct theme themes[3]={
 { // 0 = blue of the logo
  .desk={0x0d1830,0x122040,0x1a3461,0x28528f,0x4a8fce}, .bar=0x0f1a33, .bar_line=0x2b3d63, .tab=0x1f2d4e, .panel=0x262c3a, .card=0x2f3749, .field=0x1e2430, .line=0x46516a, .text=0xf2f6fc, .dim=0xa9b7cf,
  .acc=0x5aa9e6, .pri=0x8fd0ff, .on=0x0d1626, .btn=0x3a4459, .btn_line=0x8391ab, .off=0x343d52, .off_text=0xb4c0d4, .edge=0x4a566f, .danger=0xff8a75, .term=0x10141f, .i1=0x3d7fc4, .i2=0x8fd0ff, .i3=0xdceffd },
 { // 1 = teal
  .desk={0x0c2022,0x102a2c,0x16464a,0x1f7470,0x4fb3a6}, .bar=0x0d2224, .bar_line=0x285052, .tab=0x1b3a3c, .panel=0x262c3a, .card=0x2f3749, .field=0x1e2430, .line=0x46516a, .text=0xf1f8f6, .dim=0xa9bfbe,
  .acc=0x20a096, .pri=0x6edccd, .on=0x081a1a, .btn=0x3a4459, .btn_line=0x8391ab, .off=0x343d52, .off_text=0xb4c4c6, .edge=0x4a566f, .danger=0xff8a75, .term=0x0f1719, .i1=0x20857c, .i2=0x6edccd, .i3=0xd6f6ef },
 { // 2 = high contrast
  .desk={0x000000,0x000000,0x101010,0x1c1c1c,0x303030}, .bar=0x000000, .bar_line=0xffffff, .tab=0x1a1a1a, .panel=0x000000, .card=0x101010, .field=0x000000, .line=0xffffff, .text=0xffffff, .dim=0xe6e6e6,
  .acc=0x4ce0ff, .pri=0xffe600, .on=0x000000, .btn=0x000000, .btn_line=0xffffff, .off=0x262626, .off_text=0xffffff, .edge=0xffffff, .danger=0xff9d8a, .term=0x000000, .i1=0x4ce0ff, .i2=0xffe600, .i3=0xffffff } };
void theme_set(int i){ g_theme=i; T=themes[i]; }
u32 g_blend(u32 b,u32 c,int a){ int v=255-a; return ((c>>16&255)*a+(b>>16&255)*v)/255<<16|((c>>8&255)*a+(b>>8&255)*v)/255<<8|((c&255)*a+(b&255)*v)/255; }
// How much of pixel (x,y) is inside the circle in a top left corner of radius r (0-255). Counts 4x4 parts of the pixel and remembers the result
int g_cov(int r,int x,int y){ static u8 t[24][576],done[24]; if(r>23) r=23; if(x<0||y<0) return 0; if(x>=r||y>=r) return 255; if(!done[r]){ done[r]=1; for(int j=0;j<r;j++) for(int i=0;i<r;i++){ int n=0; for(int k=0;k<16;k++){ int a=8*(i-r)+k%4*2+1,b=8*(j-r)+k/4*2+1; n+=a*a+b*b<=64*r*r; } t[r][j*24+i]=n*255/16; } } return t[r][y*24+x]; }
static void corners(struct surf*s,int x,int y,int w,int h,int r,u32 c,int ring){ for(int q=0;q<4;q++){ struct rect o,b={q&1?x+w-r:x,q&2?y+h-r:y,r,r}; if(!r_and(b,s->c,&o)) continue; for(int yy=o.y;yy<o.y+o.h;yy++) for(int xx=o.x;xx<o.x+o.w;xx++){ int i=q&1?x+w-1-xx:xx-x,j=q&2?y+h-1-yy:yy-y,a=ring?255-g_cov(r-1,i-1,j-1):g_cov(r,i,j); u32*p=s->px+(i64)(yy-s->oy)*s->stride+xx-s->ox; if(a) *p=g_blend(*p,c,a); } } }
void g_round(struct surf*s,int x,int y,int w,int h,int r,u32 c){ g_fill(s,x,y+r,w,h-2*r,c); g_fill(s,x+r,y,w-2*r,r,c); g_fill(s,x+r,y+h-r,w-2*r,r,c); corners(s,x,y,w,h,r,c,0); }
void g_ring(struct surf*s,int x,int y,int w,int h,int r,u32 c){ corners(s,x,y,w,h,r,c,1); }   // Fills in the corners of a square frame so that it looks round
// Replacing pictures: /lamella/icons.bin = pixels in 16x16, 24x24 and 32x32 for each kind (top 8 bits are the opacity, 0 is transparent). If all of it is transparent, our own picture below is used
enum { ISZ=16*16+24*24+32*32 }; static const u32*ico; static u8 icok[I_MAX];
static void icons_load(void){ i64 h=open("/lamella/icons.bin",O_CLOEXEC,0); struct st s; if(h<0) return; if(SC(5,h,&s,0,0)>=0&&s.size==I_MAX*ISZ*4){ i64 m=sys6(9,0,s.size,1,1,h,0); if(m>0){ ico=(u32*)m; for(int k=0;k<I_MAX;k++) for(int i=0;i<ISZ&&!icok[k];i++) icok[k]=ico[k*ISZ+i]>>24!=0; } } close(h); }
// The Lamella mark (the original is assets/logo.png, and the coordinates are from its 1024x1024): the left half is 3 layers, the right half is the same turned by half a turn.
// To stay sharp when small, it is drawn directly with 8x8 parts for each pixel, and the gap in the middle is widened to almost 1 pixel
static void logo(u32*o,int n){ static const u32 col[3]={0x8fd0ff,0x5aa9e6,0x3d7fc4}; double u=685./n,half=MAX(14,.45*u); for(int y=0;y<n;y++) for(int x=0;x<n;x++){ int hit[3]={0}; for(int i=0;i<64;i++){ double px=512+(x+(i%8+.5)/8-n/2.)*u,py=512+(y+(i/8+.5)/8-n/2.)*u; if(px>512) px=1024-px,py=1024-py; if(px>512-half) continue; double a=(507-px)/320; if(a<0) a=0;
    for(int k=0;k<3;k++){ double v=(py-352-k*160)/160; if(a+(v<0?-v:v)<=1&&(!k||v>=.3-1.1224*a)){ hit[k]++; break; } } }
  int t=hit[0]+hit[1]+hit[2]; u32 c=0; if(t) for(int sh=0;sh<24;sh+=8) c|=(((col[0]>>sh&255)*hit[0]+(col[1]>>sh&255)*hit[1]+(col[2]>>sh&255)*hit[2])/t)<<sh; *o++=c|(u32)(t*255/64)<<24; } }
void g_logo(struct surf*s,int x,int y,int n){ static u32*b; static int bn; if(bn!=n){ b=realloc(b,n*n*4); logo(b,bn=n); } struct rect r; if(!r_and((struct rect){x,y,n,n},s->c,&r)) return; for(int yy=r.y;yy<r.y+r.h;yy++) for(int xx=r.x;xx<r.x+r.w;xx++){ u32 c=b[(yy-y)*n+xx-x],*p=s->px+(i64)(yy-s->oy)*s->stride+xx-s->ox; if(c>>24) *p=g_blend(*p,c&0xffffff,c>>24); } }
// Draws 16x16 pictures from rectangles only. u is the size: 1=16 2=32 3=24 (24 is for the logo)
void g_icon(struct surf*s,int x,int y,int u,int k){
  static int once; static u32*lg; if(!once) once=1,icons_load(); int n=u==3?24:16*u,at=u==1?0:u==3?256:256+576; const u32*q=icok[k]?ico+k*ISZ+at:NULL;
  if(!q&&(k==I_LOGO||k==I_CONSOLE)){ if(!lg){ lg=malloc(ISZ*4); logo(lg,16); logo(lg+256,24); logo(lg+832,32); } q=icok[I_LOGO]?ico+I_LOGO*ISZ+at:lg+at; }
  if(q){ struct rect r; if(!r_and((struct rect){x,y,n,n},s->c,&r)) return; for(int yy=r.y;yy<r.y+r.h;yy++) for(int xx=r.x;xx<r.x+r.w;xx++){ u32 c=q[(yy-y)*n+xx-x],a=c>>24,*p=s->px+(i64)(yy-s->oy)*s->stride+xx-s->ox; if(a==255) *p=c&0xffffff; else if(a) *p=g_blend(*p,c,a); } return; }
#define B(a,b,w,h,c) g_fill(s,x+(a)*u,y+(b)*u,(w)*u,(h)*u,c)
  u32 d=g_ink?g_ink:T.dim; switch(k){
  case I_TERM: B(0,1,16,14,T.i1); B(1,2,14,12,T.term); for(int i=0;i<5;i++) B(3+(i<3?i:4-i),5+i,2,1,T.i2); B(8,10,5,1,T.i3); break;
  case I_FILES: B(3,1,12,8,T.i1); B(1,1,6,2,T.i1); B(2,4,13,8,T.i2); B(0,7,15,8,T.i3); break;   // A folder of thin layers
  case I_SET: B(0,3,16,2,d); B(0,7,16,2,d); B(0,11,16,2,d); B(3,1,4,5,0xe0a45a); B(9,6,4,5,T.i2); B(5,10,4,5,T.i1); break;
  case I_RESTART: B(3,2,8,2,d); B(2,3,2,10,d); B(3,12,10,2,d); B(12,7,2,6,d); B(9,0,2,6,d); B(11,2,2,2,d); break;
  case I_POWER: B(7,0,2,7,d); B(2,3,3,2,d); B(11,3,3,2,d); B(1,5,2,7,d); B(13,5,2,7,d); B(2,11,3,2,d); B(11,11,3,2,d); B(4,13,8,2,d); break;
  case I_DOC: B(2,0,12,16,T.dim); B(3,1,10,14,T.i3); for(int i=0;i<3;i++) B(4,4+i*3,8,1,T.i1); break;
  case I_NET: B(7,5,2,4,d); B(3,8,10,2,d); B(3,8,2,3,d); B(11,8,2,3,d); B(5,0,6,5,T.i2); B(1,11,6,5,T.i1); B(9,11,6,5,T.i1); break;   // Three connected machines
  case I_TASKS: B(0,1,16,14,T.i1); B(1,2,14,12,T.term); B(3,9,2,4,T.i2); B(6,6,2,7,T.i2); B(9,4,2,9,T.i3); B(12,8,2,5,T.i2); break;   // Bars
  default: B(0,1,16,14,T.i1); B(1,5,14,9,T.i3); B(1,2,14,2,T.i2); } }

// ---- The side of the app ----
struct surf G; int gw,gh; static int sv=-1,ef=-1,serial,alive; static u64 bufsz;
void gui_send(struct req*r){ r->pid=getpid(); r->serial=serial; if(write(sv,r,sizeof*r)==-32) exit(0); }
static void give(const char*p){ struct st s; if(!SC(107,0,0,0,0)&&stat(GDIR,&s)>=0&&s.uid) SC(92,p,s.uid,s.gid,0); }   // A program run with sudo: the desktop of the user must be able to open it
static int newbuf(int w,int h){
  char p[64]; snprintf(p,64,GDIR"/%d.%d",(int)getpid(),++serial); u64 sz=((u64)w*h*4+4095)&~4095ULL; i64 f=open(p,O_RDWR|O_CREAT|O_TRUNC,0600); if(f<0) return -1; give(p); SC(77,f,sz,0,0); i64 m=sys6(9,0,sz,3,1,f,0); close(f); if(m<0){ unlink(p); return -1; }
  if(G.px) SC(11,G.px,bufsz,0,0); G=(struct surf){(u32*)m,w,0,0,{0,0,w,h}}; bufsz=sz; gw=w; gh=h; return 0; }
int gui_size(int w,int h){ if(newbuf(w,h)) return -1; struct req r={RQ_BUF}; r.w=w; r.h=h; gui_send(&r); return 0; }   // A card changes its own size. Draw before sending the damage
static int bare; int gui_card(int w,int h){ bare=1; return gui_open("Lamella",w,h,I_LOGO); }
int gui_open(const char*title,int w,int h,int icon){
  g_init(); sigset(13,(void*)1); sv=open(GDIR"/server",O_WR|04000|O_CLOEXEC,0); if(sv<0){ eprintf("%s: the desktop is not running (type: desktop)\n",title); return -1; }
  char p[64]; snprintf(p,64,GDIR"/%d.ev",(int)getpid()); unlink(p); if(SC(133,p,010600,0,0)<0) return -1; give(p); ef=open(p,04000|O_CLOEXEC,0); if(newbuf(w,h)){ eprintf("%s: out of memory\n",title); return -1; }
  struct req r={RQ_OPEN}; r.x=icon; r.y=bare; r.w=w; r.h=h; snprintf(r.text,36,"%s",title); gui_send(&r); return 0; }
void gui_hide(void){ close(ef); close(sv); ef=sv=-1; }   // The window goes, the program stays
void gui_title(const char*t){ struct req r={RQ_TITLE}; snprintf(r.text,36,"%s",t); gui_send(&r); }
void gui_damage(int x,int y,int w,int h){ struct rect o; if(!r_and((struct rect){x,y,w,h},(struct rect){0,0,gw,gh},&o)) return; struct req r={RQ_DAMAGE,0,0,o.x,o.y,o.w,o.h}; gui_send(&r); }
void gui_frame(void){ struct req r={RQ_FRAME}; gui_send(&r); }
// Takes out the next event. Of waiting moves and size changes, returns only the last one
int gui_wait(struct uev*e,int fd,int ms){
  static struct uev q[64]; static int n,i;
  for(;;){
    if(i==n){ i=n=0; struct pollfd p[2]={{ef,1,0},{fd,1,0}}; i64 r=SC(7,p,fd<0?1:2,ms,0); if(r==-4) continue; if(r==0){ e->type=EV_TIME; return 0; }
      if(p[0].re&1){ i64 k=read(ef,q,sizeof q); if(k>0) n=k/sizeof*q,alive=1; } else if(p[0].re&16){ if(alive) exit(0); SC(24,0,0,0,0); }   // The app ends when the server ends
      if(i==n){ if(fd>=0&&p[1].re){ e->type=EV_FD; e->code=p[1].re; return 1; } continue; } }
    *e=q[i++]; if(i<n&&(e->type==EV_MOVE||e->type==EV_SIZE)&&q[i].type==e->type) continue; if(i<n&&e->type==EV_WHEEL&&q[i].type==EV_WHEEL){ q[i].code+=e->code; continue; }
    if(e->type==EV_THEME) g_init();
    if(e->type==EV_SIZE){ if(e->w==gw&&e->h==gh) continue; if(newbuf(e->w,e->h)) continue; }
    return 1; } }
char*clip_get(int*n){ i64 f=open("/dev/clip",O_CLOEXEC,0),r; int cap=65536; char*b=malloc(cap); *n=0; if(f>=0){ while((r=read(f,b+*n,cap-*n-1))>0){ *n+=r; if(cap-*n<4096) b=realloc(b,cap*=2); } close(f); } b[*n]=0; if(!*n){ free(b); return NULL; } return b; }
int clip_set(const char*s,int n){ i64 f=open("/dev/clip",O_WR|O_CLOEXEC,0); if(f<0) return -1; i64 r=write(f,s,n); close(f); return r==n?0:-1; }
int ui_button(struct uev*e,int x,int y,int w,int h,const char*l,int on){
  static int px=-1,py; int in=e->x>=x&&e->x<x+w&&e->y>=y&&e->y<y+h; if(e->type==EV_DOWN&&e->code==1&&in) px=x,py=y; int held=px==x&&py==y,hit=0; if(e->type==EV_UP&&held){ hit=in; px=-1; held=0; }
  held=held&&in; u32 c=held?T.acc:on?T.pri:T.btn; g_round(&G,x,y,w,h,R_BTN,on||held?c:T.btn_line); if(!on&&!held) g_round(&G,x+1,y+1,w-2,h-2,R_BTN-1,c); g_text(&G,x+(w-g_textw(l,-1))/2,y+(h-16)/2-1,l,-1,on||held?T.on:T.text); return hit; }
