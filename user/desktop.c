// Display server and window manager in one. Draws only the rectangles that changed, and of those only the visible part, from the top window down
#include "gui.h"
#define MAXWIN 32
#define TH 32      // Title bar of a window
static int greet,gpid,gret;   // greet: one card in the middle of the wallpaper and nothing else (signing in, installing). gpid,gret: that program and how it ended
#define BAR (greet?0:40)   // Taskbar at the bottom of the screen
#define EDGE 5     // Width where an edge can be grabbed
struct win { int pid,fd,x,y,w,h,bw,bh,min,max,icon,frame,hover,hid,bare; struct rect mf,mg; u64 mt; u32*px; u64 sz; char title[36]; struct rect old; };   // bare: only contents, no frame (menus of X11 programs)  hid: a moving picture is shown in its place  mf,mg,mt: gliding from mf to mg since mt.  x,y,w,h include the frame. The contents are (w-2)x(h-TH-1) from (x+1, y+TH)
static struct win*W[MAXWIN]; static int nw,sw,sh,inf,disp,srv,mx,my,menu,hot=-1,quit; static struct rect dm[32]; static int nd; static u32*scr; static int scrn; static i16*hill[4]; static u64 st_px,st_blit; static int clockm=-1; static int fps,frames,cost; static u64 due,since;   // fps: how often it was drawn in the last 0.5 seconds (per second) due: when it may draw next
#define FW (g_meter?72:0)   // Width of the number shown
static u64 us(void){ u64 t[2]; SC(228,1,t,0,0); return t[0]*1000000+t[1]/1000; }

struct item { const char*s; int icon; }; enum { IH=34, MW=248, ST=48, CK=112, BW=32, GAP=8 };   // ST: width of the start button CK: width of the clock BW: width of a window button GAP: space between the menu and the edge
static const struct item mstart[]={{"Terminal",I_TERM},{"Files",I_FILES},{"Settings",I_SET},{"Network",I_NET},{"Task Manager",I_TASKS},{0},{"Back to console",I_CONSOLE},{"Restart",I_RESTART},{"Power off",I_POWER}},mdesk[]={{"Open Terminal",I_TERM},{"Open Files",I_FILES},{0},{"Display settings",I_SET}};
static int user_;   // Someone signed in: "Back to console" becomes "Sign out"
static const struct item*items; static struct item mfull[24]; static struct prog { char name[40],cmd[200]; } prog[8]; static int np; static int NI,px_,py_; static const struct item dicon[3]={{"Files",I_FILES},{"Terminal",I_TERM},{"Settings",I_SET}}; static int isel=-1; static struct win*hw; static int hb;   // hw/hb: the window button under the mouse
static struct rect menur(void){ return (struct rect){px_,py_,MW,NI*IH+8}; }
static struct rect icr(int i){ return (struct rect){12,14+i*88,76,78}; }
static struct rect wr(struct win*w){ return (struct rect){w->x,w->y,w->w,w->h}; }
static struct rect cr(struct win*w){ return w->bare?wr(w):(struct rect){w->x+1,w->y+TH,w->w-2,w->h-TH-1}; }   // The contents
// Moving pictures: a copy of a window or menu that grows, shrinks and fades on top of the windows. How far it is depends only on the time, so a slow computer shows fewer steps but is not later
struct ghost { u32*px; u64 sz,t0; int w,h,a0,a1,al,ms,stale,menu; struct rect o,f,t,c; struct win*win; };   // o: where the original is  f,t: from and to  c: now  a0,a1,al: opacity (0-256)  t0: when it begins. For a new window this is in the future until the first contents come
static struct ghost GH[8]; static int ng,nspp,steps;   // nspp: time to draw one pixel while something moves (ns). One slow step alone does not count for much

// ---- List of changed places ----
static void damage(struct rect r){
  if(!r_and(r,(struct rect){0,0,sw,sh},&r)) return;
  for(int i=0;i<nd;i++){ struct rect a=dm[i]; int x=MIN(a.x,r.x),y=MIN(a.y,r.y),w=MAX(a.x+a.w,r.x+r.w)-x,h=MAX(a.y+a.h,r.y+r.h)-y; if((i64)w*h<=(i64)a.w*a.h+(i64)r.w*r.h){ dm[i]=dm[--nd]; damage((struct rect){x,y,w,h}); return; } }   // Join only when nothing is wasted
  if(nd==32){ int x=0,y=0,x2=0,y2=0; x=sw; y=sh; for(int i=0;i<nd;i++) x=MIN(x,dm[i].x),y=MIN(y,dm[i].y),x2=MAX(x2,dm[i].x+dm[i].w),y2=MAX(y2,dm[i].y+dm[i].h); nd=0; damage((struct rect){x,y,x2-x,y2-y}); }
  dm[nd++]=r; }
// Marks what is left of a after taking away b as changed
static void damage_minus(struct rect a,struct rect b){ struct rect i; if(!r_and(a,b,&i)){ damage(a); return; } damage((struct rect){a.x,a.y,a.w,i.y-a.y}); damage((struct rect){a.x,i.y+i.h,a.w,a.y+a.h-i.y-i.h}); damage((struct rect){a.x,i.y,i.x-a.x,i.h}); damage((struct rect){i.x+i.w,i.y,a.x+a.w-i.x-i.w,i.h}); }

// ---- Drawing ----
static const u16 cur[19]={0x8000,0xc000,0xa000,0x9000,0x8800,0x8400,0x8200,0x8100,0x8080,0x8040,0x83e0,0x9200,0xa900,0xc900,0x8480,0x0480,0x0240,0x0240,0x0180},
 curf[19]={0,0,0x4000,0x6000,0x7000,0x7800,0x7c00,0x7e00,0x7f00,0x7f80,0x7c00,0x6c00,0x4600,0x0600,0x0300,0x0300,0x0180,0x0180,0};
static struct rect curr(void){ return (struct rect){mx,my,12<<g_big,19<<g_big}; }
static struct win*top(void){ for(int i=nw-1;i>=0;i--) if(!W[i]->min&&!W[i]->bare) return W[i]; return NULL; }
static void hills(void){ // Wallpaper of thin overlapping layers. Only the height of each edge is kept for every column
  for(int k=0;k<4;k++){ hill[k]=realloc(hill[k],sw*2); int per=sw*(5+k*2)/6+1,ph=sw*(k*37%100)/100,amp=sh*(9-k)/100,base=sh*(34+k*17)/100;
    for(int x=0;x<sw;x++){ int t=(x+ph)%per*2000/per-1000,a=t<0?-t:t; hill[k][x]=base-(t<0?-1:1)*(i64)amp*a*(1000-a)/250000; } } }
static void wall(struct surf*s){
  for(int x=s->c.x;x<s->c.x+s->c.w;x++){ u32*p=s->px+(i64)(s->c.y-s->oy)*s->stride+x-s->ox; int y=s->c.y,e=y+s->c.h; for(int k=0;k<5&&y<e;k++){ int b=k<4?MIN(hill[k][x],e):e; for(;y<b;y++,p+=s->stride) *p=T.desk[k]; } } }
static void fmt_time(char*b){ u64 t; SC(201,&t,0,0,0); t+=tz_off(t); int m=t/60%1440; snprintf(b,8,"%02d:%02d",m/60,m%60); clockm=m; }
static int tabs(void){ int n=0; for(int i=0;i<nw;i++) n+=!W[i]->bare; return n; }
static int tabw(void){ int n=tabs(); if(!n) n=1; return MIN(168,(sw-ST-8-CK-FW)/n); }
static struct win*tab(int i){ // The taskbar is in the order of opening (order of pid)
  struct win*l=NULL; for(int k=0;k<=i;k++){ struct win*b=NULL; for(int j=0;j<nw;j++) if(!W[j]->bare&&(!l||W[j]->pid>l->pid)&&(!b||W[j]->pid<b->pid)) b=W[j]; if(!b) return NULL; l=b; } return l; }
static void date(char*b){ u64 t; SC(201,&t,0,0,0); i64 z=(t+tz_off(t))/86400+719468,era=z/146097,doe=z%146097,yoe=(doe-doe/1460+doe/36524-doe/146096)/365,doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153; int d=doy-(153*mp+2)/5+1,m=mp<10?mp+3:mp-9; snprintf(b,16,"%d/%02d/%02d",(int)(yoe+era*400+(m<=2)),m,d); }
static void bar(struct surf*s){
  int y=sh-BAR; g_fill(s,0,y,sw,BAR,T.bar); g_fill(s,0,y,sw,1,T.bar_line); if(menu==1) g_round(s,5,y+5,ST-9,BAR-9,R_BTN,T.bar_line);
  g_icon(s,12,y+8,3,I_LOGO);
  int w=tabw(); struct win*f=top(); for(int i=0;i<nw;i++){ struct win*t=tab(i); if(!t) break; int x=ST+4+i*w,a=t==f; if(a||!t->min) g_round(s,x,y+5,w-6,BAR-9,R_BTN,a?T.acc:T.tab); g_ink=a?T.on:0; g_icon(s,x+9,y+12,1,t->icon); g_ink=0; int n=g_fit(t->title,-1,w-44,NULL); if(n>0) g_text(s,x+32,y+11,t->title,n,a?T.on:t->min?T.dim:T.text); }
  char b[24],h[8]; date(b); fmt_time(h); char*d=strchr(b,'/')+1; int x=sw-16-g_textw(h,-1); g_text(s,x,y+11,h,-1,T.text); g_text(s,x-10-g_textw(d,-1),y+11,d,-1,T.dim);
  if(g_meter){ char m[16]; snprintf(m,16,fps?"%d fps":"idle",fps); g_text(s,sw-CK-8-g_textw(m,-1),y+11,m,-1,fps?T.pri:T.dim); } }
static void drawmenu(struct surf*s){ struct rect r=menur(); g_fill(s,r.x,r.y,r.w,r.h,T.panel); g_frame(s,r.x,r.y,r.w,r.h,T.btn_line); g_ring(s,r.x,r.y,r.w,r.h,R_WIN,T.btn_line); for(int i=0;i<NI;i++){ int y=r.y+4+i*IH; if(!items[i].s){ g_fill(s,r.x+14,y+IH/2,r.w-28,1,T.line); continue; } if(i==hot) g_round(s,r.x+5,y+1,r.w-10,IH-2,R_BTN,T.acc); g_ink=i==hot?T.on:0; g_icon(s,r.x+16,y+9,1,items[i].icon>=I_MAX?I_APP:items[i].icon); g_ink=0; g_text(s,r.x+44,y+8,items[i].s,-1,i==hot?T.on:T.text); } }
static void icons(struct surf*s){ struct rect c=s->c; for(int i=0;i<3;i++){ struct rect r=icr(i); if(!r_and(c,r,&s->c)) continue; if(i==isel) for(int y=s->c.y;y<s->c.y+s->c.h;y++) for(int x=s->c.x;x<s->c.x+s->c.w;x++){ u32*p=s->px+(i64)(y-s->oy)*s->stride+x-s->ox; *p=g_blend(*p,T.acc,96); } g_icon(s,r.x+22,r.y+8,2,dicon[i].icon); int n=strlen(dicon[i].s),x=r.x+(r.w-g_textw(dicon[i].s,n))/2; g_text(s,x+1,r.y+53,dicon[i].s,n,T.on); g_text(s,x,r.y+52,dicon[i].s,n,T.text); } s->c=c; }
static void drawwin(struct surf*s,struct win*w){
  int f=w==top(),cw=w->w-2,ch=w->h-TH-1; u32 t=f?T.acc:T.off,c=f?T.on:T.off_text,bd=f?T.acc:T.edge; struct rect in={w->x+1,w->y+TH,cw,ch},v;
  if(w->bare){ struct rect b={w->x,w->y,MIN(w->w,w->bw),MIN(w->h,w->bh)}; if(r_and(s->c,b,&v)) for(int y=v.y;y<v.y+v.h;y++) memcpy(s->px+(i64)(y-s->oy)*s->stride+v.x-s->ox,w->px+(i64)(y-w->y)*w->bw+v.x-w->x,v.w*4); return; }
  g_frame(s,w->x,w->y,w->w,w->h,bd); g_fill(s,w->x+1,w->y+1,cw,TH-1,t); g_ink=f?T.on:0; g_icon(s,w->x+10,w->y+8,1,w->icon); g_ink=0; int n=g_fit(w->title,-1,w->w-34-104,NULL); if(n>0) g_text(s,w->x+34,w->y+8,w->title,n,c);
  int bx=w->x+w->w-1-BW-2,by=w->y+12; if(hw==w&&hb) g_round(s,bx-(hb-1)*BW+3,w->y+5,BW-6,22,R_BTN,hb==1?T.danger:f?T.pri:T.btn); u32 k=hw==w&&hb==1?T.on:c; int m=BW/2-5;
  for(int i=0;i<10;i++){ g_fill(s,bx+m+i,by+i,1,1,k); g_fill(s,bx+m+9-i,by+i,1,1,k); } if(w->max==1){ g_frame(s,bx-BW+m,by+2,8,8,c); g_fill(s,bx-BW+m+2,by,8,1,c); g_fill(s,bx-BW+m+9,by,1,8,c); } else g_frame(s,bx-BW+m,by,10,10,c); g_fill(s,bx-BW*2+m,by+8,10,2,c);
  struct rect b={in.x,in.y,MIN(cw,w->bw),MIN(ch,w->bh)}; if(r_and(s->c,b,&v)) for(int y=v.y;y<v.y+v.h;y++) memcpy(s->px+(i64)(y-s->oy)*s->stride+v.x-s->ox,w->px+(i64)(y-in.y)*w->bw+v.x-in.x,v.w*4);
  if(b.w<cw) g_fill(s,in.x+b.w,in.y,cw-b.w,ch,T.panel); if(b.h<ch) g_fill(s,in.x,in.y+b.h,b.w,ch-b.h,T.panel); if(!w->max) g_ring(s,w->x,w->y,w->w,w->h,R_WIN,bd); }
static u32 mix(u32 b,u32 c,int a){ int v=256-a; return (((c&0xff00ff)*a+(b&0xff00ff)*v)>>8&0xff00ff)|(((c>>8&255)*a+(b>>8&255)*v)&0xff00); }
static void drawghost(struct surf*s,struct ghost*g,struct rect i){
  struct rect c=g->c; int ux=((u32)g->w<<16)/c.w,w=g->w,h=g->h; if(!g->al) return;
  for(int y=i.y;y<i.y+i.h;y++){ int sy=(i64)(y-c.y)*h/c.h,e=sy<R_WIN?sy:h-1-sy; u32*q=g->px+(i64)sy*w,*p=s->px+(i64)(y-s->oy)*s->stride+i.x-s->ox; u32 fx=(u32)(i.x-c.x)*ux+ux/2;
    for(int n=i.w;n--;fx+=ux,p++){ int sx=fx>>16,k=sx<R_WIN?sx:w-1-sx,a=g->al; if(e<R_WIN&&k<R_WIN) a=a*g_cov(R_WIN,k,e)/255; *p=a>255?q[sx]:mix(*p,q[sx],a); } } }
// k: 0=menu 1=taskbar 2..=moving pictures, then windows from the top last=wallpaper. Where they overlap, only the top one is drawn
static void visit(struct surf*s,struct rect r,int k);
static int menuhid(void){ for(int i=0;i<ng;i++) if(GH[i].menu==1) return 1; return 0; }
// Layer with round corners: drawn square first, then what is below is blended in at the four corners
static void cutcorners(struct surf*s,struct rect i,struct rect l,int k){
  for(int q=0;q<4;q++){ struct rect o,b={q&1?l.x+l.w-R_WIN:l.x,q&2?l.y+l.h-R_WIN:l.y,R_WIN,R_WIN}; if(!r_and(i,b,&o)) continue; u32 t[R_WIN*R_WIN],*p=s->px+(i64)(o.y-s->oy)*s->stride+o.x-s->ox;
    for(int y=0;y<o.h;y++) memcpy(t+y*R_WIN,p+(i64)y*s->stride,o.w*4); visit(s,o,k+1);
    for(int y=0;y<o.h;y++) for(int x=0;x<o.w;x++){ int xx=o.x+x,yy=o.y+y; u32*d=p+(i64)y*s->stride+x; *d=g_blend(*d,t[y*R_WIN+x],g_cov(R_WIN,q&1?l.x+l.w-1-xx:xx-l.x,q&2?l.y+l.h-1-yy:yy-l.y)); } } }
static void visit(struct surf*s,struct rect r,int k){
  for(;;k++){
    struct rect l,i; struct win*w=NULL; if(k==0){ if(!menu||menuhid()) continue; l=menur(); } else if(k==1) l=(struct rect){0,sh-BAR,sw,BAR}; else if(k<2+ng){ l=GH[ng+1-k].c; } else if(k<2+ng+nw){ w=W[ng+nw+1-k]; if(w->min||w->hid) continue; l=wr(w); } else { s->c=r; wall(s); if(!greet) icons(s); return; }
    if(!r_and(r,l,&i)) continue; if(k>1&&k<2+ng){ visit(s,i,k+1); drawghost(s,&GH[ng+1-k],i); } s->c=i; if(k==0) drawmenu(s); else if(k==1) bar(s); else if(w) drawwin(s,w); if(k==0||(w&&!w->max&&(!w->bare||greet))) cutcorners(s,i,l,k);
    if(i.y>r.y) visit(s,(struct rect){r.x,r.y,r.w,i.y-r.y},k+1); if(i.y+i.h<r.y+r.h) visit(s,(struct rect){r.x,i.y+i.h,r.w,r.y+r.h-i.y-i.h},k+1); if(i.x>r.x) visit(s,(struct rect){r.x,i.y,i.x-r.x,i.h},k+1); if(i.x+i.w<r.x+r.w) visit(s,(struct rect){i.x+i.w,i.y,r.x+r.w-i.x-i.w,i.h},k+1); return; } }
static int paint(void){
  static struct rect old; struct rect now=curr(); if(old.x!=now.x||old.y!=now.y||old.w!=now.w){ damage(old); damage(now); old=now; } if(!nd) return 0;   // For the pointer, only where it was drawn last and where it is now
  struct win*f=top(); struct rect in={0}; if(f&&f==W[nw-1]&&!menu&&!ng&&!f->hid){ in=(struct rect){f->x+1,f->y+TH,MIN(f->w-2,f->bw),MIN(f->h-TH-1,f->bh)}; if(!f->max) in.h=MIN(in.h,f->h-TH-R_WIN); in.h=MIN(in.h,sh-BAR-in.y); }   // Contents of the front window (without round corners and the menu)
  for(int d=0;d<nd;d++){ struct rect r=dm[d]; int step=MAX(1,scrn/r.w);
    for(int y=r.y;y<r.y+r.h;y+=step){ struct rect b={r.x,y,r.w,MIN(step,r.y+r.h-y)},c; int more=y+step<r.y+r.h; if(b.x>=in.x&&b.y>=in.y&&b.x+b.w<=in.x+in.w&&b.y+b.h<=in.y+in.h&&!r_and(b,now,NULL)){ struct { u64 buf; int st,x,y,w,h,more; } q={(u64)(f->px+(i64)(b.y-in.y)*f->bw+b.x-in.x),f->bw,b.x,b.y,b.w,b.h,more}; ioctl(disp,0x4c02,&q); st_px+=(u64)b.w*b.h; st_blit++; continue; }   // If nothing overlaps, copy the picture of the app as it is
      struct surf s={scr,b.w,b.x,b.y,b}; visit(&s,b,0);
      if(r_and(b,curr(),&c)) for(int yy=c.y;yy<c.y+c.h;yy++) for(int xx=c.x;xx<c.x+c.w;xx++){ int m=0x8000>>((xx-mx)>>g_big),l=(yy-my)>>g_big; u32*p=scr+(i64)(yy-b.y)*b.w+xx-b.x; if(cur[l]&m) *p=0x0a1216; else if(curf[l]&m) *p=0xffffff; }
      struct { u64 buf; int st,x,y,w,h,pad; } q={(u64)scr,b.w,b.x,b.y,b.w,b.h,more}; ioctl(disp,0x4c02,&q); st_px+=(u64)b.w*b.h; st_blit++; } }
  nd=0; return 1; }

// ---- Movement ----
static int span_(void){ static const u8 t[4]={0,11,18,40}; return t[g_anim]*10; }   // Milliseconds of one movement
static int may(int px){ if(!g_anim) return 0; if((i64)px*nspp<45000000) return 1; nspp-=nspp/16+1; return 0; }   // Not where one step would take more than 45ms. Tried again after a while
static void endghost(int i){ struct ghost g=GH[i]; damage(g.c); if(g.win&&g.win->hid){ g.win->hid=0; damage(wr(g.win)); } if(g.menu==1&&menu) damage(g.o); SC(11,g.px,g.sz,0,0); for(ng--;i<ng;i++) GH[i]=GH[i+1]; }
static void nomove(struct win*w,int m){ for(int i=ng-1;i>=0;i--) if((w&&GH[i].win==w)||(m&&GH[i].menu)) endghost(i); }
static void copy(struct ghost*g){ struct rect l=g->o; struct surf s={g->px,g->w,l.x,l.y,l}; if(g->menu) drawmenu(&s); else if(g->win) drawwin(&s,g->win); g->stale=0; }
static struct ghost*ghost(struct win*w,int m,struct rect o,struct rect f,struct rect t,int a0,int a1,int ms){
  if(!may(MAX(f.w*f.h,t.w*t.h)*2)) return NULL; if(ng==8) endghost(0); struct ghost*g=&GH[ng]; memset(g,0,sizeof*g); g->sz=((u64)o.w*o.h*4+4095)&~4095ULL; i64 p=sys6(9,0,g->sz,3,0x22,-1,0); if(p<0) return NULL;
  g->px=(u32*)p; g->w=o.w; g->h=o.h; g->o=o; g->c=g->f=f; g->t=t; g->al=g->a0=a0; g->a1=a1; g->ms=ms; g->win=w; g->menu=m; g->t0=us(); copy(g); ng++; return g; }
static struct rect small(struct rect r,int k){ int w=MAX(r.w*k/100,8),h=MAX(r.h*k/100,8); return (struct rect){r.x+(r.w-w)/2,r.y+(r.h-h)/2,w,h}; }
static int lerp(int a,int b,int q){ return a+(int)((i64)(b-a)*q/4096); }
static struct rect between(struct rect a,struct rect b,int q){ return (struct rect){lerp(a.x,b.x,q),lerp(a.y,b.y,q),MAX(8,lerp(a.w,b.w,q)),MAX(8,lerp(a.h,b.h,q))}; }
static int ease(u64 t,int ms){ int r=4096-(int)MIN(4096,t*4096/((u64)ms*1000)); return 4096-(int)((i64)r*r/4096*r/4096); }   // Fast at first, then slower. 0-4096
static struct rect tabr(struct win*w){ int n=tabw(); for(int i=0;i<nw;i++) if(tab(i)==w) return (struct rect){ST+4+i*n,sh-BAR+5,n-6,BAR-9}; return (struct rect){sw/2,sh-BAR,60,30}; }
static void place_(struct win*w,struct rect r); static void land(struct win*w);
static struct win*pw; static int pend,pmods; static u64 pt;   // Scrolling that is still to come. Spread over a few steps so that the eye can follow
static void scroll(void);
static void touch(struct win*w){ for(int i=0;i<ng;i++) if(GH[i].win==w) GH[i].stale=1,GH[i].t0=MIN(GH[i].t0,us()); }   // The contents changed
static int step(u64 t){   // Moves everything on. 1 while something moves
  int on=0; for(int i=ng-1;i>=0;i--){ struct ghost*g=&GH[i]; on=1; if(t<g->t0) continue; int q=ease(t-g->t0,g->ms); if(q>=4096){ endghost(i); continue; } if(g->stale||g->menu==1) copy(g); struct rect n=between(g->f,g->t,q); damage(g->c); damage(n); g->c=n; g->al=lerp(g->a0,g->a1,q); }
  if(pend){ if(t>=pt) scroll(),pt=t+16000; on=1; }
  for(int i=0;i<nw;i++) if(W[i]->mt){ struct win*w=W[i]; int q=ease(t-w->mt,span_()); if(q>=4096) w->mt=0; place_(w,q>=4096?w->mg:between(w->mf,w->mg,q)); on=1; }
  return on; }

// ---- Actions on windows ----
static void send(struct win*w,struct uev e){ write(w->fd,&e,sizeof e); }
static void ask(struct win*w){ if(!w->bare) send(w,(struct uev){EV_SIZE,0,0,w->w-2,w->h-TH-1}); }
static struct rect barr(void){ return (struct rect){0,sh-BAR,sw,BAR}; }
static void raise0(struct win*w){ struct win*o=top(); if(w->min){ w->min=0; damage(wr(w)); } int i=0; while(W[i]!=w) i++; for(;i<nw-1;i++) W[i]=W[i+1]; W[nw-1]=w; if(o==w){ damage(barr()); return; } damage(wr(w)); if(o) damage((struct rect){o->x,o->y,o->w,TH}),damage(wr(o)); damage(barr()); send(w,(struct uev){EV_FOCUS}); }
static void raise_(struct win*w){ int m=w->min; raise0(w); if(m&&ghost(w,0,wr(w),tabr(w),wr(w),0,256,span_())) w->hid=1; }
static void leave(struct win*w,struct rect to,int ms){ nomove(w,0); land(w); struct ghost*g=w->min?NULL:ghost(w,0,wr(w),wr(w),to,256,0,ms); if(g) g->win=NULL; }
static struct win*xg,*hov;   // xg: the X11 window that gets every mouse event  hov: the window the mouse was last over
static void drop(struct win*w){ if(!w->bare) leave(w,small(wr(w),94),span_()*2/3); damage(wr(w)); int i=0; if(hw==w) hw=NULL; if(xg==w) xg=NULL; if(hov==w) hov=NULL; if(pw==w) pw=NULL,pend=0; while(W[i]!=w) i++; nw--; for(;i<nw;i++) W[i]=W[i+1]; SC(11,w->px,w->sz,0,0); close(w->fd); free(w); struct win*t=top(); if(t) damage(wr(t)); damage(barr()); }
static void place_(struct win*w,struct rect r){ struct rect o=wr(w); w->x=r.x; w->y=r.y; w->w=r.w; w->h=r.h; damage(r); damage_minus(o,r); if(w->hover==2&&!w->mt){ struct rect c=cr(w); send(w,(struct uev){EV_POS,c.x,c.y}); } }
static void place(struct win*w,struct rect r){ nomove(w,0); struct rect o=w->mt?w->mg:wr(w); w->mt=0; place_(w,r); if(o.w!=r.w||o.h!=r.h) ask(w); }
static void land(struct win*w){ if(w->mt){ w->mt=0; place_(w,w->mg); } }
// Gets the new size at once, so the app draws only once while the frame is on its way
static void glide(struct win*w,struct rect r){ nomove(w,0); struct rect o=w->mt?w->mg:wr(w); if(!may(sw*sh)){ place(w,r); return; } w->mf=wr(w); w->mg=r; w->mt=us(); if(o.w!=r.w||o.h!=r.h) send(w,(struct uev){EV_SIZE,0,0,r.w-2,r.h-TH-1}); }
static struct rect snap(int m){ return m==2?(struct rect){0,0,sw/2,sh-BAR}:m==3?(struct rect){sw/2,0,sw-sw/2,sh-BAR}:(struct rect){0,0,sw,sh-BAR}; }
static void setmax_(struct win*w,int m,void(*go)(struct win*,struct rect)){ if(w->max==m) return; if(!w->max) w->old=w->mt?w->mg:wr(w); w->max=m; go(w,m?snap(m):w->old); damage(wr(w)); }
static void setmax(struct win*w,int m){ setmax_(w,m,glide); }   // 0=normal size 1=maximized 2=left half 3=right half
static void maximize(struct win*w){ setmax(w,w->max==1?0:1); }
static void minimize(struct win*w){ leave(w,tabr(w),span_()); w->min=1; damage(wr(w)); struct win*t=top(); if(t) damage(wr(t)); damage(barr()); }
static void run(char*const*a){ flush(); if(fork()==0){ SC(112,0,0,0,0); i64 n=open("/dev/null",O_RDWR,0); dup2(n,0); dup2(n,1); dup2(n,2); char p[64]; snprintf(p,64,"/bin/%s",a[0]); execve(p,a,environ); exit_now(127); } }
static void run1(const char*n){ char*a[]={(char*)n,NULL}; run(a); }
static void programs(void){   // Programs with windows that apt installed say so in this folder. They go at the top of the start menu
  np=0; i64 d=open("/usr/share/applications",0200000|O_CLOEXEC,0); if(d<0) return; static char b[8192],t[8192]; i64 n; while(np<8&&(n=getdents(d,b,sizeof b))>0) for(i64 o=0;o<n&&np<8;o+=*(u16*)(b+o+16)){ char*f=b+o+19,p[300]; int l=strlen(f); if(l<9||strcmp(f+l-8,".desktop")) continue; snprintf(p,300,"/usr/share/applications/%s",f); i64 h=open(p,O_CLOEXEC,0); if(h<0) continue; i64 z=read(h,t,sizeof t-1); close(h); t[MAX(z,0)]=0; struct prog*q=&prog[np]; memset(q,0,sizeof*q); int skip=0;
    char*s=strstr(t,"[Desktop Entry]"); if(!s) continue; for(s=strchr(s,'\n');s&&s[1]&&s[1]!='[';s=strchr(s,'\n')){ s++; char*e=s; while(*e&&*e!='\n') e++; int m=e-s; if(!strncmp(s,"Name=",5)) snprintf(q->name,MIN(40,m-4),"%s",s+5); else if(!strncmp(s,"NoDisplay=true",14)||!strncmp(s,"Terminal=true",13)||!strncmp(s,"Hidden=true",11)) skip=1; else if(!strncmp(s,"Exec=",5)){ int k=0; for(char*c=s+5;c<e&&k<190;c++) if(*c=='%'&&c+1<e){ if(*++c=='%') q->cmd[k++]='%'; } else q->cmd[k++]=*c; q->cmd[k]=0; } }
    if(!skip&&q->name[0]&&q->cmd[0]) np++; } close(d); }
static void setmenu(int on){ nomove(NULL,1); if(menu){ struct rect r=menur(),t=r; t.y+=8; if(!on) ghost(NULL,2,r,r,t,256,0,span_()/2); damage(r); damage(barr()); } menu=on; hot=-1; if(!on) return; if(on==1){ programs(); int k=0; for(;k<np;k++) mfull[k]=(struct item){prog[k].name,I_MAX+k}; if(np) mfull[k++]=(struct item){0}; memcpy(mfull+k,mstart,sizeof mstart); if(user_) mfull[k+6].s="Sign out"; NI=k+9; } else NI=4; items=on==1?mfull:mdesk; int h=NI*IH+8; px_=on==1?GAP:MIN(mx,sw-MW); py_=on==1?sh-BAR-h-GAP:MIN(my,sh-BAR-h); struct rect r=menur(),f=r; f.y+=12; ghost(NULL,1,r,f,r,0,256,span_()*2/3); damage(r); damage(barr()); }
static void setdisplay(void){ int n=0; while(environ[n]) n++; char**e=malloc((n+2)*8); memcpy(e,environ,n*8); e[n]="DISPLAY=:0"; e[n+1]=NULL; environ=e; }   // Where X11 programs find x11
static void open_(int k){ run1(k==I_TERM?"term":k==I_FILES?"files":k==I_SET?"settings":k==I_NET?"network":k==I_TASKS?"tasks":k==I_RESTART?"reboot":"poweroff"); }
static void choose(int i){ int k=items[i].icon; setmenu(0); if(k>=I_MAX){ char*a[]={"sh","-c",prog[k-I_MAX].cmd,NULL}; run(a); return; } if(k==I_CONSOLE) quit=1; else open_(k); }

// ---- Requests from apps ----
static u32*map(struct req*r,u64*sz){
  char p[64]; snprintf(p,64,GDIR"/%d.%d",r->pid,r->serial); i64 f=open(p,O_RDWR,0); if(f<0) return NULL; struct st s; i64 m=-1; *sz=((u64)r->w*r->h*4+4095)&~4095ULL; if(r->w>0&&r->h>0&&r->w<=8192&&r->h<=8192&&SC(5,f,&s,0,0)>=0&&(u64)s.size>=*sz) m=sys6(9,0,*sz,1,1,f,0); close(f); unlink(p); return m<0?NULL:(u32*)m; }
static void center(struct win*w){ damage(wr(w)); w->w=w->bw; w->h=w->bh; w->x=(sw-w->w)/2; w->y=MAX(0,(sh-w->h)/2); damage(wr(w)); }
static void request(struct req*r){
  struct win*w=NULL; for(int i=0;i<nw;i++) if(W[i]->pid==r->pid) w=W[i]; r->text[35]=0;
  if(r->type==RQ_OPEN&&!w&&nw<MAXWIN){
    char p[64]; snprintf(p,64,GDIR"/%d.ev",r->pid); i64 f=open(p,O_WR|04000|O_CLOEXEC,0); unlink(p); if(f<0) return; u64 sz; u32*m=map(r,&sz); if(!m){ close(f); return; } static int n; w=malloc(sizeof*w); memset(w,0,sizeof*w); w->pid=r->pid; w->fd=f; w->px=m; w->sz=sz; w->bw=r->w; w->bh=r->h; strcpy(w->title,r->text); w->icon=r->x;
    if(r->y){ w->bare=1; w->hover=2; w->x=w->y=-10000; w->w=r->w; w->h=r->h; W[nw++]=w; if(greet) center(w); return; }
    w->w=MIN(r->w+2,sw); w->h=MIN(r->h+TH+1,sh-BAR); w->x=MIN(100+n%6*30,sw-w->w); w->y=MIN(16+n%6*30,sh-BAR-w->h); n++; struct win*o=top(); W[nw++]=w; damage(wr(w)); if(o) damage(wr(o)); damage(barr()); send(w,(struct uev){EV_FOCUS}); if(w->w!=r->w+2||w->h!=r->h+TH+1) ask(w); struct ghost*g=ghost(w,0,wr(w),small(wr(w),94),wr(w),0,256,span_()); if(g) w->hid=1,g->t0+=150000; return; }
  if(r->type==RQ_STAT){ char b[128]; int k=snprintf(b,128,"%llu %llu %d\nframes %d cost %d us limit %d\nmoving %d pixel %d ns\n",st_px,st_blit,nw,frames,cost,g_fps,steps,nspp); i64 f=open(GDIR"/stat",O_WR|O_CREAT|O_TRUNC,0600); write(f,b,k); close(f); return; }
  if(r->type==RQ_THEME){ while(ng) endghost(0); g_init(); tz_load(); clockm=-1; ioctl(inf,0x4c10,(void*)(u64)g_speed); damage((struct rect){0,0,sw,sh}); for(int i=0;i<nw;i++) send(W[i],(struct uev){EV_THEME}); return; }
  if(r->type==RQ_REDRAW){ damage((struct rect){0,0,sw,sh}); return; }
  if(!w) return; if(w->hid&&(r->type==RQ_BUF||r->type==RQ_DAMAGE||r->type==RQ_TITLE)) touch(w);
  if(r->type==RQ_FRAME) w->frame=1;
  if(r->type==RQ_HOVER){ w->hover=r->x; if(r->x==2){ struct rect c=cr(w); send(w,(struct uev){EV_POS,c.x,c.y}); } }
  if(r->type==RQ_GRAB){ if(r->x) xg=w; else if(xg==w) xg=NULL; }
  if(r->type==RQ_PLACE){ if(w->bare){ for(int i=0;i<nw-1;i++) if(W[i]==w) W[i]=W[i+1],W[i+1]=w; place(w,(struct rect){r->x,r->y,r->w,r->h}); return; } if(w->max) return; struct rect o={r->x-1,r->y-TH,MIN(r->w+2,sw),MIN(r->h+TH+1,sh-BAR)}; o.x=MAX(40-o.w,MIN(o.x,sw-40)); o.y=MAX(0,MIN(o.y,sh-BAR-TH)); place(w,o); if(o.w!=r->w+2||o.h!=r->h+TH+1) ask(w); return; }
  if(r->type==RQ_BUF){ u64 sz; u32*m=map(r,&sz); if(!m) return; SC(11,w->px,w->sz,0,0); w->px=m; w->sz=sz; w->bw=r->w; w->bh=r->h; if(greet) center(w); if(!w->min) damage(cr(w)); }
  if(r->type==RQ_DAMAGE&&!w->min){ struct rect d,in=cr(w); if(r_and((struct rect){in.x+r->x,in.y+r->y,r->w,r->h},in,&d)) damage(d); }
  if(r->type==RQ_TITLE){ strcpy(w->title,r->text); damage((struct rect){w->x,w->y,w->w,TH}); damage(barr()); } }

// ---- Input ----
static struct win*grab; static int gm,gx,gy; static struct rect gr;   // gm: 1=move 2=pass to the contents 4..=edges (4 left 8 right 16 top 32 bottom)
static int btn_at(struct win*w){ if(!w||w->bare||my<w->y+1||my>=w->y+TH||mx>=w->x+w->w-1) return 0; int b=(w->x+w->w-1-2-mx)/BW+1; return b>0&&b<4?b:0; }
static int edge(struct win*w,int x,int y){ if(w->max||w->bare) return 0; int e=0; if(x<w->x+EDGE) e|=4; if(x>=w->x+w->w-EDGE) e|=8; if(y<w->y+3) e|=16; if(y>=w->y+w->h-EDGE) e|=32; if((e&12)&&y>=w->y+w->h-14) e|=32; if((e&32)&&x>=w->x+w->w-14) e|=8; if((e&32)&&x<w->x+14) e|=4; return e; }
static struct win*at(int x,int y){ for(int i=nw-1;i>=0;i--){ struct win*w=W[i]; int m=w->bare?0:2; if(!w->min&&x>=w->x-m&&y>=w->y-m&&x<w->x+w->w+m+!!m&&y<w->y+w->h+m+!!m) return w; } return NULL; }
static void fwd(struct win*w,int type,int code,int mods){ struct rect c=cr(w); send(w,(struct uev){type,mx-c.x,my-c.y,0,0,code,mods}); }
static void scroll(void){ int k=g_anim?pend/4:pend; if(!k) k=pend>0?1:-1; pend-=k; fwd(pw,EV_WHEEL,k,pmods); }
static void wheel(struct win*w,int z,int mods){ if(g_natural) z=-z; if(w->hover==2){ z=z*g_lines; fwd(w,EV_WHEEL,z>0?MAX(1,z/3):MIN(-1,z/3),mods); return; } z*=g_lines; if(pw!=w||(i64)z*pend<0) pend=0; pw=w; pmods=mods; pend=MAX(-200,MIN(200,pend+z)); }
static int item(void){ struct rect r=menur(); if(!menu||mx<r.x||mx>=r.x+r.w||my<r.y+4||my>=r.y+4+NI*IH) return -1; int i=(my-r.y-4)/IH; return items[i].s?i:-1; }
static void press(int code,int mods){
  if(xg&&!menu){ fwd(xg,EV_DOWN,code,mods); grab=xg; gm=2; return; }
  if(menu){ int i=item(); if(i>=0){ choose(i); return; } struct rect r=menur(); if(mx<r.x+r.w&&my>=r.y&&my<r.y+r.h) return; int st=menu==1&&my>=sh-BAR&&mx<ST; setmenu(0); if(st) return; }
  if(my>=sh-BAR){ if(code!=1) return; if(mx<ST){ setmenu(1); return; } int i=(mx-ST-4)/tabw(); if(mx>=ST+4&&i<tabs()){ struct win*w=tab(i); if(w&&w==top()) minimize(w); else if(w) raise_(w); } return; }
  struct win*w=at(mx,my); if(greet&&!w) return; static u64 last; static struct win*lw; u64 t=now_ms();
  if(!w){ int o=isel; isel=-1; for(int i=0;i<3;i++) if(r_and((struct rect){mx,my,1,1},icr(i),NULL)) isel=i; if(o>=0) damage(icr(o)); if(isel>=0) damage(icr(isel)); if(code==2&&isel<0) setmenu(2); if(code==1&&isel>=0){ if(lw==(void*)&dicon[isel]&&t-last<450){ open_(dicon[isel].icon); last=0; } else lw=(void*)&dicon[isel],last=t; } return; }
  if(isel>=0) damage(icr(isel)),isel=-1; if(w->bare){ grab=w; gm=2; fwd(w,EV_DOWN,code,mods); return; } if(w!=top()||w!=W[nw-1]) raise_(w);
  land(w); gx=mx; gy=my; gr=wr(w); if((mods&M_ALT)&&code==1&&!w->max){ grab=w; gm=1; return; } int e=code==1?edge(w,mx,my):0; if(e){ grab=w; gm=e; return; }
  if(my<w->y+TH){ if(code!=1) return; int b=btn_at(w); if(b==1){ fwd(w,EV_CLOSE,0,0); return; } if(b==2){ maximize(w); return; } if(b==3){ minimize(w); return; } if(lw==w&&t-last<400){ maximize(w); last=0; return; } lw=w; last=t; grab=w; gm=1; return; }
  grab=w; gm=2; fwd(w,EV_DOWN,code,mods); }
static void moved(void){
  if(menu){ int h=item(); if(h!=hot){ struct rect r=menur(); int o=hot; hot=h; if(o>=0) damage((struct rect){r.x,r.y+4+o*IH,r.w,IH}); if(h>=0) damage((struct rect){r.x,r.y+4+h*IH,r.w,IH}); } }
  if(!grab){ if(xg&&!menu){ fwd(xg,EV_MOVE,0,0); return; } struct win*w=my<sh-BAR||(nw&&W[nw-1]->bare)?at(mx,my):NULL; if(hov!=w){ if(hov&&hov->hover==2) fwd(hov,EV_LEAVE,0,0); hov=w; } if(w&&w->hover&&!menu) fwd(w,EV_MOVE,0,0); int b=btn_at(w); if(!b) w=NULL; if(w!=hw||b!=hb){ if(hw) damage((struct rect){hw->x+hw->w-140,hw->y,140,TH}); hw=w; hb=b; if(w) damage((struct rect){w->x+w->w-140,w->y,140,TH}); } return; }
  if(gm==1&&grab->max){ if(mx-gx<6&&gx-mx<6&&my-gy<6) return; struct rect o=grab->old; o.x=mx-o.w/2; o.y=MAX(0,my-TH/2); grab->old=o; setmax_(grab,0,place); gr=o; gx=mx; gy=my; return; }   // Dragging a maximized window returns it to its size and takes it along
  int dx=mx-gx,dy=my-gy; struct rect r=gr; if(gm==2){ fwd(grab,EV_MOVE,0,0); return; }
  if(gm==1){ r.x+=dx; r.y=MAX(0,MIN(r.y+dy,sh-BAR-TH)); r.x=MAX(40-r.w,MIN(r.x,sw-40)); } else { if(gm&8) r.w=MAX(180,r.w+dx); if(gm&32) r.h=MAX(90,r.h+dy); if(gm&4){ int n=MAX(180,r.w-dx); r.x+=r.w-n; r.w=n; } if(gm&16){ int n=MAX(90,r.h-dy); r.y+=r.h-n; r.h=n; } }
  struct rect o=wr(grab); if(r.x!=o.x||r.y!=o.y||r.w!=o.w||r.h!=o.h) place(grab,r); }
static void key(int c,int m,int sc){
  struct win*t=top(); if(greet){ if(nw) send(W[nw-1],(struct uev){EV_KEY,sc,0,0,0,c,m}); return; } if(c==K_WIN){ setmenu(menu?0:1); return; }
  if((m&M_WIN)&&c!=K_WIN){ if(menu) setmenu(0); if(c=='e') open_(I_FILES); else if(c=='i') open_(I_SET); else if(c=='r'||c=='x'||c=='\r') open_(I_TERM); else if(c=='d'||c=='m'){ for(int i=0;i<nw;i++) if(!W[i]->min&&!W[i]->bare) minimize(W[i]); } else if(t){ if(c==K_LEFT) setmax(t,2); if(c==K_RIGHT) setmax(t,3); if(c==K_UP) setmax(t,1); if(c==K_DOWN){ if(t->max) setmax(t,0); else minimize(t); } } return; }
  if((c==27&&(m&(M_CTRL|M_SHIFT))==(M_CTRL|M_SHIFT))||(c==K_DEL&&(m&(M_CTRL|M_ALT))==(M_CTRL|M_ALT))){ if(menu) setmenu(0); open_(I_TASKS); return; }
  if(menu){ if(c==27) setmenu(0); else if(c==K_UP||c==K_DOWN){ int h=hot; do h=((c==K_UP?h-1:h+1)+NI+(h<0&&c==K_UP))%NI; while(!items[h].s); hot=h; damage(menur()); } else if(c=='\r'&&hot>=0) choose(hot); return; }
  if(m&M_ALT){ if(c=='\t'){ for(int i=0;i<nw;i++) if(!W[i]->bare){ raise_(W[i]); break; } return; } if(c==K_F4){ if(t) fwd(t,EV_CLOSE,0,0); return; } if(c==K_F1){ setmenu(1); return; } if(c=='\r'){ run1("term"); return; } if(c==K_UP){ if(t) maximize(t); return; } if(c==K_DOWN){ if(t) minimize(t); return; } }
  if(t) send(t,(struct uev){EV_KEY,sc,0,0,0,c,m}); }
static void setsize(int w,int h){ while(ng) endghost(0); for(int i=0;i<nw;i++) land(W[i]); sw=w; sh=h; scrn=MAX(w*48,65536/4); scr=realloc(scr,scrn*4); hills(); nd=0; damage((struct rect){0,0,w,h}); for(int i=0;i<nw;i++){ struct win*x=W[i]; if(greet) center(x); else if(x->max) place(x,snap(x->max)); else if(!x->bare){ x->x=MAX(40-x->w,MIN(x->x,w-40)); x->y=MAX(0,MIN(x->y,h-BAR-TH)); } } }

static void sizes(char*b,int save){ i64 f=open(SC(107,0,0,0,0)?homef(".display"):"/etc/display",save?O_WR|O_CREAT|O_TRUNC|O_CLOEXEC:O_CLOEXEC,0644); if(!save) memset(b,0,16); if(f<0) return; if(save) write(f,b,strlen(b)); else read(f,b,15); close(f); }   // Remember the last size
static void say(const char*s){ i64 f=open("/dev/bootlog",O_WR|O_CLOEXEC,0); if(f<0) return; write(f,s,strlen(s)); close(f); }   // Steps of the start screen. Nothing happens once the start is over
int main(int c,char**v){
  if(c>1&&(!strcmp(v[1],"--stat")||!strcmp(v[1],"--redraw"))){ // For tests: pixels and times copied to the screen so far, number of windows / draw everything again
    i64 f=open(GDIR"/server",O_WR|04000,0); if(f<0){ eprintf("desktop: not running\n"); return 1; } struct req r={v[1][2]=='s'?RQ_STAT:RQ_REDRAW}; if(v[1][2]!='s'){ write(f,&r,sizeof r); return 0; }
    unlink(GDIR"/stat"); write(f,&r,sizeof r); for(int i=0;i<100;i++){ u64 t[2]={0,10000000}; SC(35,t,0,0,0); i64 g=open(GDIR"/stat",0,0); if(g>=0){ char b[128]; i64 k=read(g,b,128); if(k>0){ outn(b,k); return 0; } close(g); } } return 1; }
  greet=c>2&&!strcmp(v[1],"--greet"); disp=open("/dev/display",O_RDWR|O_CLOEXEC,0); int sz[2]; char last[16]; const char*want=c>1&&!greet?v[1]:NULL;   // Size: as given, the current screen, the window, the last one, 800x600, in this order
  if(!want&&ioctl(disp,0x4c01,sz)<0&&write(disp,"auto",4)<0&&((sizes(last,0),!last[0])||write(disp,last,strlen(last))<0)) want="800x600";
  if(want&&write(disp,want,strlen(want))<0){ eprintf("desktop: this display cannot show graphics (%s)\nUse a VGA, cirrus-vga, bochs-display, virtio-gpu or VirtualBox display.\n",want); return 1; } if(ioctl(disp,0x4c01,sz)<0) return 1;
  inf=open("/dev/input",04000|O_CLOEXEC,0); if(inf<0){ eprintf("desktop: already running\n"); return 1; }
  say("step 2 P4 Fonts"); g_init(); ioctl(inf,0x4c10,(void*)(u64)g_speed); say("step 2 P5 Server"); mkdir(GDIR,0700); unlink(GDIR"/server"); SC(133,GDIR"/server",010600,0,0); srv=open(GDIR"/server",O_RDWR|04000|O_CLOEXEC,0); if(srv<0){ eprintf("desktop: %s\n",errstr(srv)); return 1; } sigset(13,(void*)1); mx=sz[0]/2; my=sz[1]/2; say("step 2 P6 Wallpaper"); { char b[32]; snprintf(b,32,"note %dx%d",sz[0],sz[1]); say(b); } setsize(sz[0],sz[1]); say("step 2 P7 Icons"); { struct surf s={scr,24,0,0,{0,0,24,24}}; g_icon(&s,0,0,3,I_FILES); } if(greet){ if(!(gpid=fork())){ char p[64]; char*a[]={v[2],NULL}; SC(112,0,0,0,0); snprintf(p,64,"/bin/%s",v[2]); execve(p,a,environ); exit_now(127); } } else run1("x11"); setdisplay(); user_=SC(107,0,0,0,0)!=0; if(!greet){ char*a[]={"update","--notify",NULL}; run(a); }   // Also look at a USB stick that was already plugged in
  { char b[32]={0}; i64 f=open("/etc/start",0,0); if(f>=0) read(f,b,31); if(!strncmp(b,"desktop",7)&&strstr(b,"hold")) say("wait 3000"); }
  int newsz=0; while(!quit){
    // Draw at most g_fps times a second. Where drawing is slow, rest for half of that time and leave it to the apps
    u64 t0=us(),per=1000000/g_fps,b=t0-due<per?due+per:t0+per,px0=st_px; int on=step(t0),drew=paint(); if(drew){ cost=us()-t0; if(on){ steps++; px0=st_px-px0; if(px0>20000) { int x=(int)MIN((u64)cost*1000/px0,100000); nspp=(nspp*3+MIN(x,nspp*2+40))/4; } } due=MAX(b,t0+(u64)cost*3/2); frames++; } for(int i=0;i<nw;i++) if(W[i]->frame&&!W[i]->min){ W[i]->frame=0; send(W[i],(struct uev){EV_FRAME}); due=MAX(due,b); }   // b: counted from the last planned time, so waking up a little late does not lower the rate
    int rest=60000; if(g_meter){ static int f0; u64 d=t0-since; if(d>=500000){ int k=(int)((u64)(frames-f0)*1000000/d); if(k<3) k=0; since=t0; f0=frames; if(k!=fps){ fps=k; damage((struct rect){sw-CK-FW,sh-BAR,FW,BAR}); f0++; continue; } } rest=fps?500:frames!=f0?500:60000; }
    struct pollfd p[MAXWIN+2]={{inf,1,0},{srv,1,0}}; int n=2; for(int i=0;i<nw;i++) p[n++]=(struct pollfd){W[i]->fd,0,0}; u64 t; SC(201,&t,0,0,0); SC(7,p,n,on?drew?0:2:MIN(rest,(int)(60-t%60)*1000+50),0); t0=us(); if(t0<due&&due-t0<1000000){ u64 z[2]={due/1000000,due%1000000*1000}; SC(230,1,1,z,0); }   // Wait until it is time to draw, then read everything at once. Positions in between are not drawn
    int st; i64 z; while((z=waitpid(-1,&st,1))>0) if(z==gpid) gret=st&127?1:st>>8,quit=1;
    struct iev q[32]; i64 r;
    while((r=read(inf,q,sizeof q))>0) for(int i=0;i<r/(int)sizeof*q;i++){ struct iev*e=&q[i];
      if(e->type==IE_MOVE){ mx=e->x; my=e->y; moved(); } else if(e->type==IE_BTN){ if(e->btn&e->code){ if(!grab) press(e->code,e->mods); } else if(grab&&!(e->btn&7)){ struct win*g=grab; if(gm==2) fwd(g,EV_UP,e->code,e->mods); if(gm==1&&(mx!=gx||my!=gy)){ if(mx<=0) setmax(g,2); else if(mx>=sw-1) setmax(g,3); else if(my<=0) setmax(g,1); } grab=NULL; moved(); } }
      else if(e->type==IE_WHEEL){ struct win*w=xg?xg:at(mx,my); if(w) wheel(w,e->x,e->mods); } else if(e->type==IE_KEY) key(e->code,e->mods,e->x); else if(e->type==IE_UP){ struct win*t=top(); if(t&&t->hover==2) send(t,(struct uev){EV_KEYUP,e->x,0,0,0,0,e->mods}); } else if(e->type==IE_SIZE){ setsize(e->x,e->y); snprintf(last,16,"%dx%d\n",e->x,e->y); newsz=1; } }
    if(newsz){ newsz=0; sizes(last,1); }
    struct req rq[16]; while((r=read(srv,rq,sizeof rq))>0) for(int i=0;i<r/(int)sizeof*rq;i++) request(&rq[i]);
    for(int i=2;i<n;i++) if(p[i].re&8) for(int k=0;k<nw;k++) if(W[k]->fd==p[i].fd){ if(grab==W[k]) grab=NULL; drop(W[k]); break; }
    SC(201,&t,0,0,0); if((int)((t+tz_off(t))/60%1440)!=clockm) damage((struct rect){sw-CK,sh-BAR,CK,BAR}); }
  unlink(GDIR"/server"); return gret; }
