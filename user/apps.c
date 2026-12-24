// デスクトップのアプリ: term (端末) / files (ファイル一覧) / settings (設定)
#include "gui.h"
#include "upd.h"
int network(void);   // traffic.c
#include "../kernel/vt.h"
// ---- term ----
static u32 pal[16]={0,0x5b8fd6,0x5fb98a,0x5fc4c4,0xe07a78,0xb58ad6,0xd6a65c,0xcfdcd9,0x6b7f83,0x8ab8f4,0x86ddb0,0x8ae6e2,0xff9e9a,0xd3aef2,0xf2cc85,0xf4fbf9};
static int back,oc=-1,oback; static u16*sh; static int shn;
static void trender(void){ // 変わったマスだけ描き、変わった行の範囲だけ知らせる
  int y0=rows,y1=-1,x0=cols,x1=-1,cu=back?-1:cy*cols+MIN(cx,cols-1); u16*c=cells-back*cols; if(back!=oback) oback=back;
  for(int y=0,i=0;y<rows;y++) for(int x=0;x<cols;x++,i++) if(c[i]!=sh[i]||(cu!=oc&&(i==cu||i==oc))){ sh[i]=c[i]; u32 f=pal[c[i]>>8&15],b=pal[c[i]>>12&7]; g_char(&G,x*8+4,y*16+4,c[i]&255,i==cu?b:f,i==cu?T.pri:b); y0=MIN(y0,y); y1=y; x0=MIN(x0,x); x1=MAX(x1,x); }
  oc=cu; if(y1>=0) gui_damage(x0*8+4,y0*16+4,(x1-x0+1)*8,(y1-y0+1)*16); }
static void tlayout(int pt){ pal[0]=T.term; int c=MAX(8,(gw-8)/8),r=MAX(2,(gh-8)/16); if(!vt_prepare(c,r)) vt_commit(); back=0; oc=-1; shn=cols*rows; sh=realloc(sh,shn*2); memset(sh,0,shn*2); g_fill(&G,0,0,gw,gh,pal[0]); trender(); if(pt<0) return; struct req q={RQ_BUF}; q.w=gw; q.h=gh; gui_send(&q); u16 w[4]={rows,cols,0,0}; ioctl(pt,0x5414,w); }
static int term(int c,char**v){
  if(gui_open(c>1?v[1]:"Terminal",80*8+8,24*16+8,I_TERM)) return 1; i64 pt=open("/dev/ptmx",O_RDWR|O_CLOEXEC|04000,0); int n; if(pt<0||ioctl(pt,0x80045430,&n)<0) return 1; char p[32]; snprintf(p,32,"/dev/pts/%d",n); tlayout(-1); gui_damage(0,0,gw,gh); { u16 w[4]={rows,cols,0,0}; ioctl(pt,0x5414,w); }
  i64 pid=fork(); if(!pid){ SC(112,0,0,0,0); i64 f=open(p,O_RDWR,0); if(f<0) exit_now(1); dup2(f,0); dup2(f,1); dup2(f,2); if(f>2) close(f); ioctl(0,0x540e,0); if(!getenv("HOME")) chdir("/home"); char*sh_[]={"-sh",NULL}; char**a=c>1?v+1:sh_; char e[256]; if(c<2) strcpy(e,"/bin/sh"); else if(strchr(v[1],'/')) snprintf(e,256,"%s",v[1]); else snprintf(e,256,"/bin/%s",v[1]); i64 r=execve(e,a,environ); eprintf("%s: %s\n",e,errstr(r)); exit_now(127); }
  struct uev e; int done=0;
  for(;;){
    gui_wait(&e,done?-1:pt,-1);
    if(e.type==EV_FD){ static u8 b[8192]; i64 r; int any=0; while(any<65536&&(r=read(pt,b,sizeof b))>0){ any+=r; for(int i=0;i<r;i++) vputc(b[i]); } if(r!=-11&&r<=0){ if(c<2) return 0; done=1; for(const char*s="\r\n[finished - press a key]";*s;s++) vputc(*s); } if(back) back=MIN(back,vt_history()); trender(); }
    if(e.type==EV_SIZE) tlayout(pt); if(e.type==EV_THEME){ pal[0]=T.term; g_fill(&G,0,0,gw,gh,pal[0]); memset(sh,0,shn*2); trender(); gui_damage(0,0,gw,gh); } if(e.type==EV_CLOSE) return 0;
    if(e.type==EV_WHEEL){ int o=back; back=MAX(0,MIN(vt_history(),back-(int)e.code*3)); if(o!=back) trender(); }
    if(e.type==EV_KEY){ if(done) return 0; int k=e.code; if((e.mods&M_SHIFT)&&(k==K_PGUP||k==K_PGDN)){ back=MAX(0,MIN(vt_history(),back+(k==K_PGUP?rows-1:1-rows))); trender(); continue; } if(back){ back=0; trender(); }
      const char*s=NULL; switch(k){ case K_UP: s="\033[A"; break; case K_DOWN: s="\033[B"; break; case K_RIGHT: s="\033[C"; break; case K_LEFT: s="\033[D"; break; case K_HOME: s="\033[H"; break; case K_END: s="\033[F"; break; case K_PGUP: s="\033[5~"; break; case K_PGDN: s="\033[6~"; break; case K_DEL: s="\033[3~"; break; case K_INS: s="\033[2~"; break; }
      if(s) write(pt,s,strlen(s)); else if(k<256){ char b[2]={27,k}; if(e.mods&M_ALT) write(pt,b,2); else write(pt,b+1,1); } } } }

static void launch(char**a,const char*dir){ if(fork()==0){ if(fork()) exit_now(0); SC(112,0,0,0,0); if(dir) chdir(dir); char p[64]; snprintf(p,64,"/bin/%s",a[0]); execve(p,a,environ); exit_now(127); } int st; waitpid(-1,&st,0); }
static void present(struct uev*e){ if(e->type==EV_SIZE){ struct req q={RQ_BUF}; q.w=gw; q.h=gh; gui_send(&q); } else gui_damage(0,0,gw,gh); }
// ---- files ----
struct ent { char*n; int dir; u32 mode; i64 size,mt; };
static struct ent*E; static int en,sel,scroll; static char dir[1024],msg[128];
static int ecmp(const struct ent*a,const struct ent*b){ return a->dir!=b->dir?b->dir-a->dir:strcasecmp(a->n,b->n); }
static void load(void){
  for(int i=0;i<en;i++) free(E[i].n); en=0; sel=-1; scroll=0; msg[0]=0; i64 f=open(dir,0,0); if(f<0){ snprintf(msg,128,"%s",errstr(f)); return; } static char b[8192]; i64 r; int cap=0;
  while((r=getdents(f,b,sizeof b))>0) for(i64 o=0;o<r;){ struct dent*d=(void*)(b+o); o+=d->len; if(d->name[0]=='.') continue; char p[1400]; snprintf(p,1400,"%s/%s",dir,d->name); struct st s; if(stat(p,&s)<0) continue; if(en==cap) E=realloc(E,(cap=cap?cap*2:64)*sizeof*E); E[en++]=(struct ent){strdup(d->name),ISDIR(s.mode),s.mode,s.size,s.mtime}; } close(f);
  for(int i=1;i<en;i++){ struct ent t=E[i]; int j=i; while(j&&ecmp(&t,&E[j-1])<0) E[j]=E[j-1],j--; E[j]=t; } }
static void up(void){ char*s=strrchr(dir,'/'); if(!s||!dir[1]) return; char was[256]; snprintf(was,256,"%s",s+1); if(s==dir) s++; *s=0; load(); for(int i=0;i<en;i++) if(!strcmp(E[i].n,was)) sel=i; }
static void opensel(void){
  if(sel<0||sel>=en) return; struct ent*x=&E[sel]; char p[1400]; snprintf(p,1400,"%s/%s",dir[1]?dir:"",x->n); if(x->dir){ snprintf(dir,1024,"%s",p); load(); return; }
  char h[4]={0}; i64 f=open(p,0,0); if(f>=0){ read(f,h,4); close(f); } int l=strlen(x->n); if((h[0]=='M'&&h[1]=='Z')||(h[0]==127&&h[1]=='E')){ char*a[]={"term",p,NULL}; launch(a,dir); snprintf(msg,128,"Running %s",x->n); } else if(l>3&&!strcmp(x->n+l-3,".sh")){ char*a[]={"term","sh",p,NULL}; launch(a,dir); } else { char*a[]={"term","edit",p,NULL}; launch(a,dir); snprintf(msg,128,"Editing %s",x->n); } }
static void sizestr(char*b,i64 n){ if(n<10240) snprintf(b,16,"%d B",(int)n); else if(n<10485760) snprintf(b,16,"%d KB",(int)(n>>10)); else snprintf(b,16,"%d MB",(int)(n>>20)); }
static char past[16][1024]; static int np;
static void go(const char*d){ if(!strcmp(d,dir)) return; if(np==16) memmove(past[0],past[1],15*1024),np--; strcpy(past[np++],dir); snprintf(dir,1024,"%s",d); load(); }
static void name(void){ const char*s=strrchr(dir,'/'); gui_title(s&&s[1]?s+1:"Lamella"); }
static void day(char*b,i64 t){ i64 z=(t+32400)/86400+719468,era=z/146097,doe=z%146097,yoe=(doe-doe/1460+doe/36524-doe/146096)/365,doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153; int d=doy-(153*mp+2)/5+1,m=mp<10?mp+3:mp-9,k=(t+32400)/60%1440; snprintf(b,20,"%d/%02d/%02d %02d:%02d",(int)(yoe+era*400+(m<=2)),m,d,k/60,k%60); }
static const char*kind(struct ent*x){ const char*d=strrchr(x->n,'.'); if(x->dir) return "Folder"; if(d&&!strcasecmp(d,".exe")) return "Windows app"; if(d&&!strcasecmp(d,".txt")) return "Text"; if(d&&!strcasecmp(d,".sh")) return "Script"; return x->mode&0111?"Application":"File"; }
static int files(int c,char**v){
  enum { TOP=66, RH=22, FOOT=24, NAV=128, BARH=42 }; static const struct { const char*n,*p; } nav[]={{"Home","/home"},{"Lamella","/"},{"Commands","/bin"},{"Linux","/linux"},{"Windows","/windows"},{"Temporary","/tmp"}};
  snprintf(dir,1024,"%s",c>1?v[1]:"/home"); if(gui_open("Files",660,400,I_FILES)) return 1; load(); name(); struct uev e={0}; static u64 lt; static int li=-1;
  for(;;){
    int vis=MAX(1,(gh-TOP-FOOT)/RH),old=sel; char was[1024]; strcpy(was,dir); const char*to=NULL; int lw=gw-NAV;
    if(e.type==EV_CLOSE) return 0; if(e.type==EV_WHEEL) scroll+=(int)e.code*3;
    if(e.type==EV_DOWN&&e.code==1&&e.x<NAV&&e.y>=BARH&&e.y<BARH+8+6*28){ int i=(e.y-BARH-8)/28; if(i>=0&&i<6) to=nav[i].p; }
    if(e.type==EV_DOWN&&e.code==1&&e.x>=NAV&&e.y>=TOP&&e.y<gh-FOOT){ int i=(e.y-TOP)/RH+scroll; if(i<en){ sel=i; u64 t=now_ms(); if(li==i&&t-lt<450){ opensel(); li=-1; } else li=i,lt=t; } else sel=-1; }
    if(e.type==EV_KEY){ int k=e.code; if(k==K_UP) sel=MAX(0,sel-1); if(k==K_DOWN) sel=MIN(en-1,sel+1); if(k==K_PGUP) sel=MAX(0,sel-vis); if(k==K_PGDN) sel=MIN(en-1,sel+vis); if(k==K_HOME) sel=0; if(k==K_END) sel=en-1; if(k=='\r') opensel(); if(k==127||k==8||(k==K_UP&&(e.mods&M_ALT))) up(); if(k==0x13f) load(); if(k>32&&k<127) for(int j=1;j<=en;j++){ int i=(sel+j+en)%en; if((E[i].n[0]|32)==(k|32)){ sel=i; break; } } }
    if(sel!=old&&sel>=0){ if(sel<scroll) scroll=sel; if(sel>=scroll+vis) scroll=sel-vis+1; }
    g_fill(&G,0,0,gw,gh,T.field); g_fill(&G,0,0,gw,BARH-1,T.panel); g_fill(&G,0,BARH,NAV,gh-BARH-FOOT,T.panel); if(ui_button(&e,8,7,32,28,"<",0)&&np){ snprintf(dir,1024,"%s",past[--np]); load(); strcpy(was,dir); name(); } if(ui_button(&e,44,7,32,28,"^",0)) up(); if(ui_button(&e,gw-78,7,70,28,"Refresh",0)) load();
    if(to) go(to); if(strcmp(was,dir)){ if(!to&&(!np||strcmp(past[np-1],was))){ if(np==16) memmove(past[0],past[1],15*1024),np--; strcpy(past[np++],was); } name(); }
    int aw=gw-84-82; const char*dp=dir; while(g_textw(dp,-1)>aw-40&&*dp){ do dp++; while((*dp&0xc0)==0x80); } if(aw>40){ g_round(&G,82,7,aw,28,R_BTN,T.line); g_round(&G,83,8,aw-2,26,R_BTN-1,T.field); g_icon(&G,88,13,1,I_FILES); g_text(&G,112,13,dp,-1,T.text); } g_fill(&G,0,BARH-1,gw,1,T.line);
    for(int i=0;i<6;i++){ int y=BARH+8+i*28; int a=!strcmp(nav[i].p,dir); if(a) g_round(&G,5,y,NAV-11,26,R_BTN,T.acc); g_icon(&G,12,y+5,1,i==1?I_CONSOLE:I_FILES); g_text(&G,34,y+4,nav[i].n,-1,a?T.on:T.text); } g_fill(&G,NAV-1,BARH,1,gh-BARH-FOOT,T.line);
    int cs=lw>=300,ct=lw>=400,cd=lw>=520,xs=gw-84,xt=xs-(cs?100:0),xd=xt-(ct?148:0),end=cd?xd:ct?xt:cs?xs:gw-12; g_text(&G,NAV+34,BARH+4,"Name",-1,T.dim); if(cd) g_text(&G,xd,BARH+4,"Modified",-1,T.dim); if(ct) g_text(&G,xt,BARH+4,"Type",-1,T.dim); if(cs) g_text(&G,xs+68-g_textw("Size",-1),BARH+4,"Size",-1,T.dim); g_fill(&G,NAV,TOP-1,lw,1,T.line); scroll=MAX(0,MIN(scroll,en-vis));
    for(int i=scroll;i<en&&i<scroll+vis;i++){ struct ent*x=&E[i]; int y=TOP+(i-scroll)*RH; u32 c1=i==sel?T.on:T.text,c2=i==sel?T.on:T.dim; if(i==sel) g_round(&G,NAV+3,y,lw-15,RH,R_BTN,T.acc); if(x->dir) g_icon(&G,NAV+10,y+3,1,I_FILES); else g_icon(&G,NAV+10,y+3,1,x->mode&0111?I_APP:I_DOC);
      char b[24]; g_text(&G,NAV+34,y+3,x->n,g_fit(x->n,-1,MAX(0,end-NAV-42),NULL),c1); if(cd) day(b,x->mt),g_text(&G,xd,y+3,b,-1,c2); if(ct) g_text(&G,xt,y+3,kind(x),-1,c2); if(cs&&!x->dir) sizestr(b,x->size),g_text(&G,xs+68-g_textw(b,-1),y+3,b,-1,c2); }
    if(!en) g_text(&G,NAV+34,TOP+16,msg[0]?msg:"This folder is empty.",-1,T.dim);
    if(en>vis){ int h=gh-TOP-FOOT,b=MAX(16,h*vis/en); g_round(&G,gw-9,TOP+(h-b)*scroll/(en-vis),6,b,3,T.btn_line); }
    g_fill(&G,0,gh-FOOT,gw,FOOT,T.panel); g_fill(&G,0,gh-FOOT,gw,1,T.line); char t[160]; if(msg[0]) snprintf(t,160,"%s",msg); else snprintf(t,160,sel>=0?"%d items   1 selected":"%d items",en); g_text(&G,10,gh-20,t,-1,T.dim); present(&e);
    do gui_wait(&e,-1,-1); while(e.type==EV_MOVE||e.type==EV_FOCUS); } }
// ---- settings ----
static void put(const char*f,const char*s){ i64 k=open(f,O_RDWR,0); if(k>=0){ write(k,s,strlen(s)); close(k); } }
static int settings(void){
  static const char*sz[]={"800x600","1024x768","1280x720","1280x800","1600x900","1920x1080"},*tm[]={"Dots","Smooth","ClearType"},*cl[]={"Blue","Teal"},*hd[]={"Display","Appearance","Keyboard","System"}; static const int Y[]={12,148,282,378},H[]={124,122,84,90};
  if(gui_open("Settings",440,480,I_SET)) return 1; struct uev e={0}; char err[64]="",b[80];
  for(;;){
    if(e.type==EV_CLOSE) return 0; int d[2]={0}; i64 f=open("/dev/display",O_RDWR,0); ioctl(f,0x4c01,d); char now[24]; snprintf(now,24,"%dx%d",d[0],d[1]); char km[4]={0}; i64 k=open("/dev/keymap",0,0); if(k>=0) read(k,km,2),close(k); int jp=km[0]!='u',tx=g_mode,co=g_theme;
    g_fill(&G,0,0,gw,gh,T.panel); for(int i=0;i<4;i++) g_round(&G,12,Y[i],gw-24,H[i],R_WIN,T.card),g_text(&G,26,Y[i]+10,hd[i],-1,T.text);
    for(int i=0;i<6;i++) if(ui_button(&e,26+i%3*130,Y[0]+38+i/3*38,122,30,sz[i],!strcmp(sz[i],now))){ i64 r=write(f,sz[i],strlen(sz[i])); if(r<0) snprintf(err,64,"%s is not available here",sz[i]); else err[0]=0,snprintf(now,24,"%s",sz[i]); } close(f);
    const char*t=err[0]?err:now; g_text(&G,gw-28-g_textw(t,-1),Y[0]+10,t,-1,err[0]?T.danger:T.dim);
    for(int i=0;i<(g_smooth()?3:1);i++) if(ui_button(&e,26+i*130,Y[1]+38,122,30,tm[i],g_mode==i)) tx=i;
    for(int i=0;i<2;i++) if(ui_button(&e,26+i*130,Y[1]+76,122,30,cl[i],g_theme==i)) co=i;
    if(tx!=g_mode||co!=g_theme){ snprintf(b,80,"text %d\ncolor %d\n",tx,co); i64 o=open("/home/.desktop",O_WR|O_CREAT|O_TRUNC,0644); write(o,b,strlen(b)); close(o); struct req q={RQ_THEME}; gui_send(&q); }
    if(ui_button(&e,26,Y[2]+38,122,30,"Japanese",jp)) put("/dev/keymap","jp"),e.type=EV_NONE,jp=2; if(ui_button(&e,156,Y[2]+38,122,30,"US",!jp)) put("/dev/keymap","us"),jp=3; if(jp>1){ e.type=EV_NONE; continue; }   // 変えたら読み直して描く
    u64 s[14]={0}; SC(99,s,0,0,0); struct cur cu; upd_cur(&cu); snprintf(b,80,"Lamella %s   up %d min",cu.ver,(int)(s[0]/60)); g_text(&G,26,Y[3]+34,b,-1,T.dim); snprintf(b,80,"Memory  %d MB used of %d MB",(int)((s[4]-s[5])>>20),(int)(s[4]>>20)); g_text(&G,26,Y[3]+56,b,-1,T.dim); if(ui_button(&e,gw-148,Y[3]+48,122,30,"Update...",0)){ char*q[]={"updater",NULL}; launch(q,NULL); } present(&e);
    do gui_wait(&e,-1,-1); while(e.type==EV_MOVE); } }
// ---- updater ----
static int upct; static void uprog(int p,const char*w){ if(p==upct) return; upct=p; char b[40]; int x=20,y=150,W=gw-40; snprintf(b,40,"%s  %d%%",w,p); g_fill(&G,0,y-30,gw,60,T.panel); g_text(&G,x,y-26,b,-1,T.text); g_round(&G,x,y,W,12,6,T.field); if(p>3) g_round(&G,x,y,W*p/100,12,6,T.acc); gui_damage(0,y-30,gw,60); }
static void lines(int x,int y,int w,const char*s,u32 c){ while(*s){ int n=g_fit(s,-1,w,NULL),k=n; if(s[n]) while(k&&s[k]!=' ') k--; if(!k) k=n?n:1; g_text(&G,x,y,s,k,c); s+=k; while(*s==' ') s++; y+=20; } }
static int newer(struct upd*u,struct cur*k){ return u->h.build>k->build?1:2; }
static int updater(void){
  if(gui_open("Update",420,250,I_RESTART)) return 1; struct uev e={0}; struct upd u; struct cur k; upd_cur(&k); int st=upd_find(&u,NULL)?0:newer(&u,&k),online=0,sg=0; const char*err=NULL; char b[120];   // st: 0=無い 1=新しい版あり 2=同じか古い 3=入れた 4=失敗
  for(;;){
    if(st==1&&(sg=upd_signed(&u.h))<0){ upd_close(&u); st=4; err="The signature of this update is wrong."; }
    if(e.type==EV_CLOSE) return 0; int y=gh-46,go=0; g_fill(&G,0,0,gw,gh,T.panel); g_icon(&G,20,20,2,I_LOGO); snprintf(b,120,"This system: Lamella %s",k.ver); g_text(&G,66,18,b,-1,T.dim);
    const char*t=b; if(st==0) t=!strcmp(k.state,"fellback")?"The last update did not start, so Lamella went back.":online?"No update was found.":"No update on a USB memory."; if(st==1) snprintf(b,120,"Lamella %s is ready to install",u.h.ver); if(st==2) t="This system is up to date."; if(st==3) t="Installed. Restart to use the new version."; if(st==4) t="The update failed. Nothing was changed."; g_text(&G,66,38,t,-1,st==4?T.danger:T.text);
    if(st==1){ snprintf(b,120,"From %s, %s",u.from,sg?"signed":"NOT signed"); g_text(&G,66,58,b,-1,sg?T.dim:T.danger); }
    lines(20,86,gw-40,st==0?online&&err?err:"Look on the internet, or put lamella.upd on a USB memory (FAT32 or exFAT) and plug it in.":st==1?u.h.note:st==3?"If it does not start, Lamella goes back to this version by itself.":st==4&&err?err:"",T.dim);
    if(st==1&&ui_button(&e,20,y,122,30,"Install",1)) go=1; if(st==3&&ui_button(&e,20,y,122,30,"Restart now",1)){ char*q[]={"reboot",NULL}; launch(q,NULL); }
    if((st==0||st==2||st==4)&&ui_button(&e,20,y,122,30,"Check online",st==0)) go=2;
    if(k.obuild&&st!=3){ snprintf(b,120,"Go back to %s",k.over); if(ui_button(&e,152,y,142,30,b,0)){ err=upd_switch(); st=err?4:3; e.type=EV_NONE; continue; } }
    if(ui_button(&e,gw-112,y,92,30,st==3?"Later":"Close",0)) return 0; if(go==2){ g_fill(&G,0,34,gw,y-34,T.panel); g_icon(&G,20,20,2,I_LOGO); g_text(&G,66,18,"",-1,T.dim); g_text(&G,66,38,"Looking on the internet...",-1,T.text); } present(&e);
    if(go==2){ if(st==2) upd_close(&u); struct upd n; int has=!upd_find(&u,NULL); err=upd_net_find(&n); online=1; if(!err&&(!has||n.h.build>u.h.build)){ if(has) upd_close(&u); u=n; has=1; } st=has?newer(&u,&k):0; e.type=EV_NONE; continue; }
    if(go){ upct=-1; err=u.net?upd_net_load(&u,uprog):NULL; if(!err) err=upd_install(&u,uprog); st=err?4:3; upd_cur(&k); e.type=EV_NONE; continue; }
    do gui_wait(&e,-1,-1); while(e.type==EV_MOVE); } }
int main(int c,char**v){ const char*n=strrchr(v[0],'/'); n=n?n+1:v[0]; if(!strcmp(n,"term")) return term(c,v); if(!strcmp(n,"files")) return files(c,v); if(!strcmp(n,"settings")) return settings(); if(!strcmp(n,"updater")) return updater(); if(!strcmp(n,"network")) return network(); eprintf("usage: term | files | settings | network\n"); return 1; }
