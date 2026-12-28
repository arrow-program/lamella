// Settings (Simple / Advanced) and the update window. The progress of an update is handled in one place, only the looks differ
#include "gui.h"
#include "upd.h"
#include "acct.h"
void launch(char**a,const char*dir); void present(struct uev*);   // apps.c

// ---- State of the update ----
enum { U_NONE, U_NEW, U_SAME, U_DONE, U_FAIL };
static struct { struct upd u; struct cur k; int st,sg,online; char err_[64]; const char*err; } S;
static struct rect bar; static u32 barbg; static int upct;   // Where the progress is drawn
static void uprog(int p,const char*w){ if(p==upct) return; upct=p; char b[40]; snprintf(b,40,"%s  %d%%",w,p); g_fill(&G,bar.x,bar.y,bar.w,bar.h,barbg); g_text(&G,bar.x,bar.y+4,b,-1,T.text); g_round(&G,bar.x,bar.y+30,bar.w,12,6,T.field); if(p>3) g_round(&G,bar.x,bar.y+30,bar.w*p/100,12,6,T.acc); gui_damage(bar.x,bar.y,bar.w,bar.h); }
static void judge(int found){ S.st=!found?U_NONE:S.u.h.build>S.k.build?U_NEW:U_SAME; if(S.st==U_NEW&&(S.sg=upd_signed(&S.u.h))<0){ upd_close(&S.u); S.st=U_FAIL; S.err="The signature of this update is wrong."; } }
static void drop(void){ if(S.st==U_NEW||S.st==U_SAME) upd_close(&S.u); }
static void up_usb(void){ drop(); upd_cur(&S.k); S.online=0; S.err=NULL; judge(!upd_find(&S.u,NULL)); }
static void up_net(void){ drop(); struct upd n; int has=!upd_find(&S.u,NULL); S.err=upd_net_find(&n); S.online=1; if(!S.err&&(!has||n.h.build>S.u.h.build)){ if(has) upd_close(&S.u); S.u=n; has=1; } judge(has); }
static void up_install(void){ upct=-1; const char*e=S.u.net?upd_net_load(&S.u,uprog):NULL; if(!e) e=upd_install(&S.u,uprog); upd_close(&S.u); S.err=e; S.st=e?U_FAIL:U_DONE; upd_cur(&S.k); }
static void up_back(void){ drop(); S.err=upd_switch(); S.st=S.err?U_FAIL:U_DONE; }
static const char*up_title(char*b,int n){
  if(S.st==U_NEW){ snprintf(b,n,"Lamella %s is ready to install",S.u.h.ver); return b; } if(S.st==U_SAME) return "This system is up to date."; if(S.st==U_DONE) return "Installed. Restart to use the new version."; if(S.st==U_FAIL) return "The update failed. Nothing was changed.";
  return !strcmp(S.k.state,"fellback")?"The last update did not start, so Lamella went back.":S.online?"No update was found.":"No update on a USB memory."; }
// Changes to the system: as root at once, otherwise "ask" gets the password of an administrator. 0=done
static int as_root(char*const*a){ i64 k=fork(); char p[64]; int st=1; snprintf(p,64,"/bin/%s",a[0]); if(!k){ i64 n=open("/dev/null",O_RDWR,0); dup2(n,0); dup2(n,1); dup2(n,2); if(!SC(107,0,0,0,0)) execve(p,a,environ); else { char*b[24]={"ask"}; for(int i=0;i<22&&a[i];i++) b[i+1]=a[i]; execve("/bin/ask",b,environ); } exit_now(127); } while(waitpid(k,&st,0)==-4); return st; }
static int isroot(void){ return !SC(107,0,0,0,0); }
static void restart(void){ char*q[]={"reboot",NULL}; launch(q,NULL); }
static void lines(int x,int y,int w,int max,const char*s,u32 c){ while(*s&&max--){ int n=g_fit(s,-1,w,NULL),k=n; if(s[n]) while(k&&s[k]!=' ') k--; if(!k) k=n?n:1; g_text(&G,x,y,s,k,c); s+=k; while(*s==' ') s++; y+=20; } }

// ---- Update window ----
static int already(void){   // If one is already open, do not open a second
  char b[16]; i64 f=open(GDIR"/updater",0,0); if(f>=0){ i64 n=read(f,b,15); b[n>0?n:0]=0; close(f); int p=atoi(b); if(p>1&&SC(62,p,0,0,0)>=0) return 1; }
  f=open(GDIR"/updater",O_WR|O_CREAT|O_TRUNC,0600); if(f>=0){ snprintf(b,16,"%d",getpid()); write(f,b,strlen(b)); close(f); } return 0; }
int updater(void){
  if(already()) return 0; if(gui_open("Update",420,250,I_RESTART)) return 1; struct uev e={0}; char b[120]; up_usb(); bar=(struct rect){20,120,380,60};
  for(;;){
    if(e.type==EV_CLOSE) return 0; int y=gh-46,go=0; barbg=T.panel; bar.w=gw-40; g_fill(&G,0,0,gw,gh,T.panel); g_icon(&G,20,20,2,I_LOGO); snprintf(b,120,"This system: Lamella %s",S.k.ver); g_text(&G,66,18,b,-1,T.dim); g_text(&G,66,38,up_title(b,120),-1,S.st==U_FAIL?T.danger:T.text);
    if(S.st==U_NEW){ snprintf(b,120,"From %s, %s",S.u.from,S.sg?"signed":"NOT signed"); g_text(&G,66,58,b,-1,S.sg?T.dim:T.danger); }
    lines(20,86,gw-40,5,S.st==U_NONE?S.online&&S.err?S.err:"Look on the internet, or put lamella.upd on a USB memory (FAT32 or exFAT) and plug it in.":S.st==U_NEW?S.u.h.note:S.st==U_DONE?"If it does not start, Lamella goes back to this version by itself.":S.st==U_FAIL&&S.err?S.err:"",T.dim);
    if(S.st==U_NEW&&ui_button(&e,20,y,122,30,"Install",1)) go=1; if(S.st==U_DONE&&ui_button(&e,20,y,122,30,"Restart now",1)) restart();
    if((S.st==U_NONE||S.st==U_SAME||S.st==U_FAIL)&&ui_button(&e,20,y,122,30,"Check online",S.st==U_NONE)) go=2;
    if(S.k.obuild&&S.st!=U_DONE){ snprintf(b,120,"Go back to %s",S.k.over); if(ui_button(&e,152,y,142,30,b,0)){ up_back(); e.type=EV_NONE; continue; } }
    if(ui_button(&e,gw-112,y,92,30,S.st==U_DONE?"Later":"Close",0)) return 0; if(go==2){ g_fill(&G,0,0,gw,y,T.panel); g_icon(&G,20,20,2,I_LOGO); g_text(&G,66,38,"Looking on the internet...",-1,T.text); } if(go==1) g_fill(&G,0,84,gw,y-84,T.panel); present(&e);
    if(go){ if(go==2) up_net(); else up_install(); e.type=EV_NONE; continue; }
    do gui_wait(&e,-1,-1); while(e.type==EV_MOVE); } }

// ---- Settings: pages on the left, contents on the right. The order of drawing the widgets is also the order of Tab ----
static int put(const char*f,const char*s){ i64 k=open(f,O_RDWR,0),r=-1; if(k>=0){ r=write(k,s,strlen(s)); close(k); } return r<0?-1:0; }
static void keymap(const char*s){ put("/dev/keymap",s); i64 f=open(isroot()?"/etc/keymap":homef(".keymap"),O_WR|O_CREAT|O_TRUNC,0644); if(f>=0){ write(f,s,2); write(f,"\n",1); close(f); } }   // Remembered: /etc/rc reads it at the start
static void get(const char*f,char*b,int n){ b[0]=0; i64 k=open(f,0,0); if(k<0) return; i64 r=read(k,b,n-1); b[r>0?r:0]=0; close(k); }
static const char*word(const char*b,const char*key,char*o,int n){ o[0]=0; const char*p=strstr(b,key); if(!p) return o; p+=strlen(key); while(*p==' ') p++; int i=0; while(*p&&*p!='\n'&&i<n-1) o[i++]=*p++; o[i]=0; return o; }
enum { SIDE=184, X0=SIDE+16 };
static struct uev*E; static int fi,nfoc,foc=-1,kb,act,cy,adv,was,sure,again; static char err[64];   // fi: number of the widget being drawn  foc: number of the selected one  kb: used with the keyboard
static int inside(int x,int y,int w,int h){ return E->x>=x&&E->x<x+w&&E->y>=y&&E->y<y+h; }
static int focus(int x,int y,int w,int h,int r,u32 under){   // Draws a frame if selected. 1=pressed with a key
  int me=fi++; if(E->type==EV_DOWN&&inside(x,y,w,h)) foc=me,kb=0; if(!kb||foc!=me) return 0; g_round(&G,x-4,y-4,w+8,h+8,r+4,T.text); g_round(&G,x-2,y-2,w+4,h+4,r+2,under); return act; }
static int button(int x,int y,int w,const char*l,int on){ int k=focus(x,y,w,32,R_BTN,T.card); return ui_button(E,x,y,w,32,l,on)||k; }
static int toggle(int x,int y,int on,u32 under){   // The position of the knob and the text show it too, not only the color
  int k=focus(x,y,88,26,13,under); g_text(&G,x+4,y+4,on?"On":"Off",-1,T.text); g_round(&G,x+40,y+1,46,24,12,on?T.pri:T.btn_line); if(!on) g_round(&G,x+42,y+3,42,20,10,T.field); g_round(&G,on?x+66:x+45,y+5,16,16,8,on?T.on:T.btn_line); return k||(E->type==EV_UP&&inside(x,y,88,26)); }
// Selection box. A press opens the list, and the chosen number is returned at the next drawing (-1 if none). The list is drawn last, on top of the other widgets
static struct { int on,id,x,y,w,n,cur,hot,got; const char*const*it; } P={.got=-1}; enum { PH=28 };
static void chev(int x,int y,u32 c){ for(int i=0;i<5;i++){ g_fill(&G,x+i,y+i,2,1,c); g_fill(&G,x+9-i,y+i,2,1,c); g_fill(&G,x+i,y+i+1,2,1,c); g_fill(&G,x+9-i,y+i+1,2,1,c); } }
static int choice(int id,int x,int y,int w,const char*now,const char*const*it,int n,int cur){
  int k=focus(x,y,w,32,R_BTN,T.card); g_round(&G,x,y,w,32,R_BTN,P.on&&P.id==id?T.pri:T.btn_line); g_round(&G,x+1,y+1,w-2,30,R_BTN-1,T.field); g_text(&G,x+12,y+7,now,g_fit(now,-1,w-44,NULL),T.text); chev(x+w-24,y+13,T.text);
  if(P.got>=0&&P.id==id){ int g=P.got; P.got=-1; return g; } if(k||(E->type==EV_DOWN&&E->code==1&&inside(x,y,w,32))){ int h=n*PH+8; P.on=1; P.id=id; P.x=x; P.y=y+36+h<=gh-4?y+36:MAX(4,gh-4-h); P.w=w; P.n=n; P.cur=cur; P.hot=cur; P.it=it; E->type=EV_NONE; } return -1; }
// While it is open, every event belongs to the list. 1=draw again
static int choosing(struct uev*e){
  int i=e->x>=P.x&&e->x<P.x+P.w&&e->y>=P.y+4&&e->y<P.y+4+P.n*PH?(e->y-P.y-4)/PH:-1,k=e->code,h=P.hot; if(e->type==EV_MOVE){ if(i<0||i==h) return 0; P.hot=i; return 1; } if(e->type==EV_UP||e->type==EV_WHEEL) return 0;
  if(e->type==EV_DOWN){ P.on=0; P.got=i; } else if(e->type==EV_KEY){ if(k==K_UP) P.hot=h<=0?P.n-1:h-1; else if(k==K_DOWN) P.hot=(h+1)%P.n; else { P.on=0; if(k=='\r'||k==' ') P.got=h; } } else if(e->type==EV_SIZE||e->type==EV_CLOSE) P.on=0; if(e->type==EV_DOWN||e->type==EV_KEY) e->type=EV_NONE; return 1; }
static void list(void){
  int h=P.n*PH+8; g_round(&G,P.x,P.y,P.w,h,R_WIN,T.btn_line); g_round(&G,P.x+1,P.y+1,P.w-2,h-2,R_WIN-1,T.field);
  for(int i=0;i<P.n;i++){ int y=P.y+4+i*PH; if(i==P.hot) g_round(&G,P.x+4,y,P.w-8,PH,R_BTN,T.acc); u32 c=i==P.hot?T.on:T.text; if(i==P.cur) g_round(&G,P.x+12,y+10,8,8,4,i==P.hot?T.on:T.pri); g_text(&G,P.x+28,y+5,P.it[i],-1,c); } }
static int row(int h,const char*t,const char*d,u32 c){ int y=cy; g_round(&G,X0,y,gw-X0-16,h,R_WIN,T.card); g_text(&G,X0+16,y+11,t,-1,T.text); if(d) g_text(&G,X0+16,y+31,d,g_fit(d,-1,gw-X0-48,NULL),c); cy+=h+8; return y; }
static void value(int y,const char*k,const char*v){ g_text(&G,X0+16,y,k,-1,T.dim); g_text(&G,X0+150,y,v,g_fit(v,-1,gw-X0-182,NULL),T.text); }
static void save(int tx,int co,int big){ char b[256]; char an[16]=""; if(g_anim!=2) snprintf(an,16,"anim %d\n",g_anim); char ms[48]="",*q_=ms; if(g_natural) q_+=snprintf(q_,16,"natural 1\n"); if(g_lines!=3) q_+=snprintf(q_,16,"lines %d\n",g_lines); if(g_speed!=100) snprintf(q_,16,"speed %d\n",g_speed); char fp[16]=""; if(g_fps!=240) snprintf(fp,16,"fps %d\n",g_fps); snprintf(b,256,"text %d\ncolor %d\n%s%s%s%s%s%s%s",tx,co,fp,an,ms,g_meter?"meter 1\n":"",big?"pointer 1\n":"",was?"was 1\n":"",adv?"settings advanced\n":""); i64 o=open(homef(".desktop"),O_WR|O_CREAT|O_TRUNC,0644); if(o<0) return; write(o,b,strlen(b)); close(o); struct req q={RQ_THEME}; gui_send(&q); }
#define RX(w) (gw-32-(w))

static int p_display(void){
  static const char*const sz[]={"Fit the window","800x600","1024x768","1280x720","1280x800","1600x900","1920x1080","2560x1440"}; int d[2]={0},re=0,w; i64 f=open("/dev/display",O_RDWR,0); ioctl(f,0x4c01,d); char now[24],b[80]; snprintf(now,24,"%dx%d",d[0],d[1]); int hs[2],fit=ioctl(f,0x4c03,hs)>=0,s0=!fit,cur=-1;
  int y=row(58,"Screen size",err[0]?err:fit?"Follows the window.":"What fits your screen.",err[0]?T.danger:T.dim); for(int i=1;i<8;i++) if(!strcmp(sz[i],now)) cur=i; if(fit&&hs[0]==d[0]&&hs[1]==d[1]) cur=0;
  int g=choice(1,RX(168),y+13,168,now,sz+s0,8-s0,cur-s0); if(g>=0){ g+=s0; const char*t=g?sz[g]:"auto"; i64 r=write(f,t,strlen(t)); if(r<0) snprintf(err,64,"%s is not available here.",sz[g]); else err[0]=0; re=1; } close(f);
  static const int fr[]={60,120,144,240,1000}; get("/dev/display",b,80); y=row(104,"Frames per second",!strncmp(b,"vbox ",5)?"This display shows only 50. Choose VMSVGA for more.":"The most drawn in a second. Idle draws nothing.",T.dim); w=(gw-X0-72)/6;
  for(int i=0;i<5;i++){ snprintf(b,16,i<4?"%d":"Max",fr[i]); if(button(X0+16+i*(w+4),y+58,w,b,g_fps==fr[i])){ g_fps=fr[i]; save(g_mode,g_theme,g_big); re=1; } } if(button(X0+16+5*(w+4),y+58,w,"Test",0)){ char*q[]={"fps",NULL}; launch(q,NULL); }
  if(adv){ y=row(58,"Show the number","On the bar, next to the date.",T.dim); if(toggle(RX(88),y+16,g_meter,T.card)){ g_meter=!g_meter; save(g_mode,g_theme,g_big); re=1; } get("/dev/display",b,80); char*p=strchr(b,'\n'); if(p) *p=0; row(58,"Display driver",b,T.dim); } return re; }
static int p_look(void){
  static const char*cl[]={"Blue","Teal"},*tm[]={"Dots","Smooth","ClearType"}; int y=row(58,"Color",g_theme==2?"High contrast is on.":"Windows and desktop.",T.dim); for(int i=0;i<2;i++) if(button(RX(204)+i*104,y+13,96,cl[i],g_theme==i)){ was=i; save(g_mode,i,g_big); }
  if(adv){ y=row(100,"Text","How letters are drawn. ClearType is sharpest on LCD screens.",T.dim); for(int i=0;i<(g_smooth()?3:1);i++) if(button(X0+16+i*112,y+56,104,tm[i],g_mode==i)) save(i,g_theme,g_big); }
  static const char*const an[]={"Off","Fast","Normal","Slow"}; y=row(58,"Animations","How windows and menus open and move.",T.dim); int g=choice(2,RX(168),y+13,168,an[g_anim],an,4,g_anim),re=0; if(g>=0&&g!=g_anim) g_anim=g,save(g_mode,g_theme,g_big),re=1; return re; }
static int p_access(void){
  int y=row(58,"High contrast","Black background with bright text and lines.",T.dim); if(toggle(RX(88),y+16,g_theme==2,T.card)){ if(g_theme!=2) was=g_theme; save(g_mode,g_theme==2?was:2,g_big); }
  y=row(58,"Large pointer","Makes the mouse pointer twice as big.",T.dim); if(toggle(RX(88),y+16,g_big,T.card)) save(g_mode,g_theme,!g_big);
  int re=0; y=row(58,"Reduce motion","Windows and menus appear at once.",T.dim); if(toggle(RX(88),y+16,!g_anim,T.card)) g_anim=g_anim?0:2,save(g_mode,g_theme,g_big),re=1;
  y=row(114,"Use Settings without a mouse",NULL,0); value(y+37,"Tab, arrow keys","Move. Right goes into the page."); value(y+59,"Enter or Space","Choose the item in the frame"); value(y+81,"Alt+F4","Close the window"); return re; }
static int p_keys(void){
  char k[8]; get("/dev/keymap",k,8); int jp=k[0]!='u',y=row(58,"Keyboard layout","Which signs the keys type.",T.dim),re=0; if(button(RX(212),y+13,104,"Japanese",jp)) keymap("jp"),re=1; if(button(RX(100),y+13,100,"US",!jp)) keymap("us"),re=1;
  static const char*const sp[]={"Slow","Normal","Fast","Very fast"}; static const u16 ln[]={1,3,6,10},ps[]={50,100,160,250}; int a=1,b=1,g; for(int i=0;i<4;i++){ if(ln[i]==g_lines) a=i; if(ps[i]==g_speed) b=i; }
  y=row(58,"Natural scrolling","The page follows your fingers.",T.dim); if(toggle(RX(88),y+16,g_natural,T.card)) g_natural=!g_natural,save(g_mode,g_theme,g_big),re=1;
  y=row(58,"Scroll speed","For the wheel and two fingers.",T.dim); if((g=choice(3,RX(148),y+13,148,sp[a],sp,4,a))>=0) g_lines=ln[g],save(g_mode,g_theme,g_big),re=1;
  y=row(58,"Pointer speed","For a mouse or a touchpad.",T.dim); if((g=choice(4,RX(148),y+13,148,sp[b],sp,4,b))>=0) g_speed=ps[g],save(g_mode,g_theme,g_big),re=1; return re; }
static int p_net(void){
  char b[400],w[40],t[80],v[40]; get("/dev/net",b,400); int none=!strcmp(word(b,"card ",v,40),"none"),on,re=0; on=!strcmp(word(b,"state ",w,40),"ready"); word(b,"ip ",v,40); snprintf(t,80,none?"No network card was found.":on?"Connected. This computer is %s.":!strcmp(w,"off")?"Turned off.":"Connecting...",v); int y=row(58,"Connection",t,T.dim);
  if(!none&&button(RX(104),y+13,104,on?"Turn off":"Connect",!on)){ put("/dev/net",on?"off":"dhcp"); again=10; re=1; }
  y=row(58,"Traffic","See who this computer is talking to.",T.dim); if(button(RX(104),y+13,104,"Open",0)){ char*q[]={"network",NULL}; launch(q,NULL); }
  if(adv&&!none){ static const char*n[]={"Card","Hardware address","Gateway","Name server"},*k[]={"card ","mac ","gateway ","dns "}; y=row(126,"Details",NULL,0); for(int i=0;i<4;i++) value(y+35+i*21,n[i],word(b,k[i],v,40)); } return re; }
// The record of the last start. A click on a big step opens it and shows what was done inside. The slowest single step is marked, and is open at first
static int record(char*m,int us,const char*title){
  static struct { int d; i64 a,l; char*n; } s[80]; static u32 open; static int top,known; int n=0,slow=-1,lines=0; char t[24];
  for(char*p=strchr(m,'\n');p&&p[1]&&n<80;){ char*q=++p; s[n].d=atoi(q); if(!(q=strchr(q,' '))) break; s[n].a=atoi(++q); if(!(q=strchr(q,' '))) break; s[n].l=atoi(++q); if(!(q=strchr(q,' '))||!q[1]||!q[2]) break; s[n].n=q+3; p=strchr(q,'\n'); if(p) *p=0; if((q=strchr(q,'\t'))) *q=0; n++; }
  #define LATE(i) (us&&s[i].a+s[i].l>us+1000)   // Still going on when the start was complete, so nobody waited for it
  for(int i=0;i<n;i++) if(s[i].a>=0&&!LATE(i)&&(i+1==n||s[i+1].d<=s[i].d)&&(slow<0||s[i].l>s[slow].l)) slow=i;
  for(int i=0,g=-1;i<n;i++){ if(!s[i].d) g++; if(!known&&i==slow&&g>=0) open|=1u<<(g&31); } known=1; for(int i=0,g=-1;i<n;i++){ if(!s[i].d) g++; lines+=!s[i].d||(g>=0&&open>>(g&31)&1); }
  int y=row(MAX(gh-cy-12,80),title,NULL,0)+35,room=(gh-20-y)/21,L=X0+16,B=X0+262,W=MAX(gw-32-B,40),at=0; if(E->type==EV_WHEEL&&E->x>=X0) top+=E->code; top=MAX(0,MIN(top,lines-room));
  for(int i=0,g=-1;i<n;i++){ int big=!s[i].d,kids=i+1<n&&s[i+1].d>s[i].d; if(big) g++; int is=g>=0&&open>>(g&31)&1; if(!big&&!is) continue; int v=y+(at++-top)*21; if(v<y||v>=y+room*21) continue;
    if(big&&kids){ int k=focus(X0+8,v+3,gw-X0-32,15,4,T.card); if(k||(E->type==EV_DOWN&&E->code==1&&inside(X0+8,v,gw-X0-32,21))){ open^=1u<<(g&31); return 1; }
      for(int j=0;j<5;j++) if(is) g_fill(&G,L+j,v+6+j,10-2*j,1,T.text); else g_fill(&G,L+2+j,v+4+j,1,10-2*j,T.text); }
    u32 c=i==slow?T.pri:big?T.text:T.dim; int x=L+16+s[i].d*14; g_text(&G,x,v,s[i].n,g_fit(s[i].n,-1,X0+204-x,NULL),c); snprintf(t,24,"%d.%03d",(int)(s[i].l/1000000),(int)(s[i].l/1000%1000)); g_text(&G,X0+254-g_textw(t,-1),v,t,-1,i==slow?T.pri:T.text);
    if(LATE(i)&&!big) g_text(&G,B+4,v,"in background",g_fit("in background",-1,W,NULL),T.dim); else if(s[i].a>=0&&us){ int q=MIN(s[i].a,us)*(W-6)/us; g_round(&G,B+q,v+5,MAX((int)(MIN(s[i].l,us-MIN(s[i].a,us))*(W-6)/us),6),8,3,i==slow?T.pri:T.acc); } }
  return 0; }
static int p_start(void){
  char b[32],t[80],w[24]; static char m[16384]; get("/etc/start",b,32); int d=!strncmp(b,"desktop",7),h=!!strstr(b,"hold"),d0=d,h0=h,y=row(58,"Open first","What you see when Lamella starts.",T.dim); if(button(RX(204),y+13,96,"Desktop",d)) d=1; if(button(RX(100),y+13,100,"Shell",!d0)) d=0;
  y=row(58,"Keep the start screen","Stay for 3 seconds, so you can read it.",T.dim); if(toggle(RX(88),y+16,h,T.card)) h=!h;
  if(d!=d0){ char*q[]={"startup",d?"desktop":"shell",NULL}; as_root(q); } if(h!=h0){ char*q[]={"startup","hold",h?"on":"off",NULL}; as_root(q); }
  get("/dev/bootlog",m,sizeof m); int us=atoi(word(m,"ready ",w,24)); snprintf(t,80,"Last start: %d.%02d seconds",us/1000000,us/10000%100);
  if(!adv) row(58,t,"Esc on the start screen opens the shell.",T.dim); else if(record(m,us,t)) return 1;
  return d!=d0||h!=h0; }
static int disk_(char*s){ char*q[]={"sh","-c",s,NULL}; return as_root(q); }
static int p_store(void){
  char b[300],w[24],t[120]; int re=0; get("/dev/disk",b,300); u64 tot=atoi(word(b,"total ",w,24)),fr=atoi(word(b,"free ",w,24)); int n=atoi(word(b,"changed ",w,24)),pk=atoi(word(b,"packages ",w,24)),kept=atoi(word(b,"kept ",w,24)); word(b,"state ",w,24); int ok=!strcmp(w,"ok"),safe=!strcmp(w,"safe");
  int y=row(98,"Disk",ok?"Your files are saved by themselves.":safe?"Safe start. Nothing is saved until you restart.":!strcmp(w,"live")?"Running from the CD. Nothing is saved.":"Files are NOT saved. Type disk in a terminal.",ok?T.dim:T.danger); if(tot){ int W=gw-X0-48,u=W*(tot-fr)/tot; snprintf(t,120,"%d MB free of %d MB",(int)(fr>>10),(int)(tot>>10)); g_text(&G,X0+16,y+70,t,-1,T.text); g_round(&G,X0+16,y+56,W,10,5,T.field); if(u>0) g_round(&G,X0+16,y+56,MAX(u,10),10,5,fr*10<tot?T.danger:T.acc); }
  if(!adv) return 0; if(kept){ snprintf(t,120,"%d MB is kept for the older version on this disk.",kept>>10); row(58,"Set aside",t,T.dim); }
  snprintf(t,120,"You changed: %d. Type disk changes to see them.",n); y=row(n||pk||safe?100:58,"System files",sure==3?"Restarting...":sure&&pk?"The packages you added with apt are removed too.":safe?"Your changes are not used in this safe start.":n?t:pk?"You added packages with apt. Type apt list to see them.":"You have not changed any.",T.dim);
  if((n||pk||safe)&&(ok||safe)&&sure!=3){ if(button(X0+16,y+56,176,sure?"Yes, undo and restart":"Undo my changes...",sure)){ if(!sure) sure=1; else if(!disk_("echo reset > /dev/disk")) sure=3,restart(); re=1; } else if(button(X0+200,y+56,120,sure==1?"Keep them":"Safe start",0)){ if(sure==1) sure=0; else if(!disk_("echo safe > /dev/disk")) sure=3,restart(); re=1; } } return re; }
static int p_update(void){
  if(!isroot()){ int y=row(58,"Update","An administrator can look for a new version.",T.dim); if(button(RX(104),y+13,104,"Open",1)){ char*q[]={"ask","updater",NULL}; launch(q,NULL); } snprintf(S.err_,64,"Lamella %s",S.k.ver); row(58,"This system",S.err_,T.dim); return 0; }
  char b[160],t[120]; int live=!strcmp(S.k.state,"live"),go=0; u32 c=T.dim; b[0]=0; if(S.st==U_NEW){ snprintf(b,160,"From %s, %s",S.u.from,S.sg?"signed":"NOT signed"); if(!S.sg) c=T.danger; } else snprintf(b,160,"%s",S.err?S.err:S.st==U_DONE?"If it does not start, Lamella goes back by itself.":"Lamella looks on the internet only when you ask."); if(live) snprintf(b,160,"This system runs from the CD. Type install in a terminal.");
  int y=row(S.st==U_NEW?180:104,live?"Update":up_title(t,120),b,c); bar=(struct rect){X0+16,y+10,gw-X0-48,48}; barbg=T.card; int by=y+60; if(live) return 0; if(S.st==U_NEW) lines(X0+16,y+54,gw-X0-48,3,S.u.h.note,T.text),by=y+134;
  if(S.st==U_NEW){ if(button(X0+16,by,120,"Install",1)) go=1; } else if(S.st==U_DONE){ if(button(X0+16,by,120,"Restart now",1)) restart(); } else if(button(X0+16,by,120,"Check online",1)) go=2;
  if(adv&&S.st!=U_DONE){ y=row(58,"USB memory","Look for lamella.upd on a USB memory.",T.dim); if(button(RX(104),y+13,104,"Look",0)) go=3; if(S.k.obuild){ snprintf(b,160,"Lamella %s is also on this disk.%s",S.k.over,S.k.oldfs?" It has its own older /home.":""); y=row(58,"Other version",b,T.dim); if(button(RX(104),y+13,104,"Go back",0)) go=4; } }
  if(!go) return 0; g_round(&G,X0,y=bar.y-10,gw-X0-16,S.st==U_NEW?180:104,R_WIN,T.card); if(go!=1) g_text(&G,X0+16,y+11,go==4?"Going back...":go==2?"Looking on the internet...":"Looking on the USB memory...",-1,T.text); present(E);
  if(go==1) up_install(); else if(go==2) up_net(); else if(go==3) up_usb(); else up_back(); return 1; }
static int uses(const char*n){ for(int i=0;n[i];i++) if(n[i]<'!') return 0; return 1; }
static int p_users(void){
  static char pick[33],gone[33]; struct acct l[AC_MAX],me; int n=ac_list(l,AC_MAX),re=0,y; char au[33],b[120]; int has=ac_auto(au); ac_find(NULL,SC(102,0,0,0,0),&me);
  if(!n){ y=row(80,"Only root","Nobody has to sign in, and every program may change everything.",T.dim); g_text(&G,X0+16,y+51,"Add yourself to get a sign in with a password.",-1,T.dim); if(button(X0,cy,140,"Add a user",1)){ char*q[]={"newuser",NULL}; as_root(q); re=1; } return re; }
  int s=0; for(int i=0;i<n;i++) if(!strcmp(l[i].name,pick)) s=i; if(!pick[0]) for(int i=0;i<n;i++) if(l[i].uid==me.uid) s=i; int show=MIN(n,adv?4:3),top=MAX(0,MIN(s,n-show)); g_round(&G,X0,cy,gw-X0-16,show*42+12,R_WIN,T.card);
  for(int i=top;i<top+show;i++){ int yy=cy+6+(i-top)*42; if(focus(X0+6,yy,gw-X0-28,40,R_BTN,T.card)||(E->type==EV_DOWN&&E->code==1&&inside(X0+6,yy,gw-X0-28,40))){ if(i!=s) re=1; s=i; } if(i==s) g_round(&G,X0+6,yy,gw-X0-28,40,R_BTN,T.btn); g_round(&G,X0+16,yy+8,24,24,12,T.acc); char c[2]={l[i].name[0]-32,0}; g_text(&G,X0+28-g_textw(c,-1)/2,yy+11,c,-1,T.on); g_text(&G,X0+52,yy+11,l[i].name,-1,T.text); snprintf(b,120,"%s%s",ac_in(l[i].name,"sudo")?"Administrator":"User",l[i].uid==me.uid?", you":""); g_text(&G,gw-34-g_textw(b,-1),yy+11,b,-1,T.dim); } cy+=show*42+20; strcpy(pick,l[s].name);
  if(!uses(pick)) return 0; int adm=ac_in(pick,"sudo"),a=has&&!strcmp(au,pick),mine=l[s].uid==me.uid; y=row(58,"Administrator","May change the system, with the password.",T.dim); if(toggle(RX(88),y+16,adm,T.card)){ char*q[]={"usermod",adm?"--no-admin":"--admin",pick,NULL}; as_root(q); re=1; }
  y=row(58,"Sign in by itself","When the computer starts.",T.dim); if(toggle(RX(88),y+16,a,T.card)){ char*q[]={"usermod",a?"--no-auto":"--auto",pick,NULL}; as_root(q); re=1; }
  if(button(X0,cy,130,"Add a user",0)){ char*q[]={"newuser",NULL}; as_root(q); re=1; } if(mine&&button(X0+138,cy,164,"Change password",0)){ char*q[]={"newpass",NULL}; launch(q,NULL); } if(!mine){ int w=!strcmp(gone,pick); if(button(X0+138,cy,164,w?"Yes, remove":"Remove...",w)){ if(w){ char*q[]={"userdel",pick,NULL}; as_root(q); gone[0]=pick[0]=0; } else strcpy(gone,pick); re=1; } } return re; }
static int p_about(void){
  char t[80],m[600],w[24]; u64 s[14]={0}; SC(99,s,0,0,0); get("/proc/meminfo",m,600); int k=atoi(word(m,"\nCached:",w,24)),up=s[0]/60; g_round(&G,X0,cy,gw-X0-16,76,R_WIN,T.card); g_icon(&G,X0+16,cy+22,2,I_LOGO); snprintf(t,80,"Lamella %s",S.k.ver); g_title(&G,X0+62,cy+12,t,T.text); g_text(&G,X0+62,cy+44,"A small system written from scratch.",-1,T.dim); cy+=84;
  { char u[390]; SC(63,u,0,0,0); snprintf(t,80,"Its name is %s.",u+65); int z=row(58,"Name and time zone",t,T.dim); if(button(RX(104),z+13,104,"Change",0)){ char*q[]={"region",NULL}; as_root(q); return 1; } }
  int y=row(adv?146:80,"This computer",NULL,0); snprintf(t,80,"%d MB used of %d MB",(int)(((s[4]-s[5])>>10)-k)/1024,(int)(s[4]>>20)); value(y+35,"Memory",t); snprintf(t,80,up<60?"%d minutes":"%d hours %d minutes",up<60?up:up/60,up%60); value(y+56,"Running for",t);
  if(adv){ snprintf(t,80,"%u",S.k.build); value(y+77,"Build",t); value(y+98,"Start state",S.k.state); snprintf(t,80,"%d KB, given back when needed",k); value(y+119,"Files in memory",t); } return 0; }
// Pictures of the pages. Shared ones come from g_icon, and only the missing ones are drawn here
static void glyph_(int x,int y,int k){
  if(k>=0){ g_icon(&G,x,y,1,k); return; } u32 a=T.i2,b=T.i1;
  if(k==-1){ g_round(&G,x,y+1,16,11,2,a); g_fill(&G,x+2,y+3,12,7,b); g_fill(&G,x+7,y+12,2,2,a); g_fill(&G,x+4,y+14,8,1,a); }
  if(k==-2){ g_round(&G,x,y,16,16,8,a); g_fill(&G,x+7,y+3,2,2,T.on); g_fill(&G,x+4,y+6,8,1,T.on); g_fill(&G,x+7,y+6,2,4,T.on); g_fill(&G,x+6,y+10,1,3,T.on); g_fill(&G,x+9,y+10,1,3,T.on); }
  if(k==-4){ g_round(&G,x+4,y,8,8,4,a); g_round(&G,x,y+9,16,7,4,a); g_fill(&G,x,y+13,16,3,a); }
  if(k==-3){ g_round(&G,x,y+3,16,11,2,a); for(int i=0;i<8;i++) g_fill(&G,x+2+i%4*3+(i>3),y+5+i/4*3,2,2,T.on); g_fill(&G,x+5,y+11,6,1,T.on); } }
static const struct { const char*n; int icon; int(*f)(void); } PG[]={{"Display",-1,p_display},{"Appearance",I_SET,p_look},{"Accessibility",-2,p_access},{"Keyboard, mouse",-3,p_keys},{"Startup",I_POWER,p_start},{"Network",I_NET,p_net},{"Storage",I_FILES,p_store},{"Update",I_RESTART,p_update},{"Users",-4,p_users},{"About",I_LOGO,p_about}}; enum { NPG=sizeof PG/sizeof*PG };
static int starts(const char*a,const char*b){ for(;*b;a++,b++) if((*a|32)!=(*b|32)) return 0; return 1; }   // Does a start with b
int settings(int c,char**v){
  int pg=0; for(int i=0;c>1&&i<NPG;i++) if(starts(PG[i].n,v[1])||(!strcasecmp(v[1],"mouse")&&PG[i].f==p_keys)) pg=i; if(gui_open("Settings",660,500,I_SET)) return 1; struct uev e={0}; E=&e; char b[256]; get(homef(".desktop"),b,256); adv=!!strstr(b,"settings advanced"); was=!!strstr(b,"was 1")||g_theme==1; upd_cur(&S.k); int looked=0;
  for(;;){
    // Right arrow goes into the page, left arrow back to the list
    if(P.on&&!choosing(&e)){ gui_wait(&e,-1,-1); continue; } if(e.type==EV_CLOSE) return 0; act=0; if(e.type==EV_KEY){ int k=e.code,d=k==9?(e.mods&M_SHIFT?-1:1):k==K_DOWN||k==K_RIGHT?1:k==K_UP||k==K_LEFT?-1:0; if(d&&nfoc){ foc=k==K_RIGHT&&foc<=NPG&&foc>=0&&nfoc>NPG+1?NPG+1:k==K_LEFT&&foc==NPG+1?pg:foc<0?(d>0?pg:nfoc-1):(foc+d+nfoc)%nfoc; kb=1; } if((k=='\r'||k==' ')&&kb) act=1; }
    fi=0; int np=pg,na=adv; g_fill(&G,0,0,gw,gh,T.panel); g_fill(&G,0,0,SIDE,gh,T.card);
    for(int i=0;i<NPG;i++){ int y=12+i*40; int k=focus(8,y,SIDE-16,36,R_BTN,T.card); if(k||(e.type==EV_DOWN&&e.code==1&&inside(8,y,SIDE-16,36))) np=i; if(i==pg){ g_round(&G,8,y,SIDE-16,36,R_BTN,T.btn); g_round(&G,8,y+9,4,18,2,T.pri); } glyph_(22,y+10,PG[i].icon); g_text(&G,48,y+9,PG[i].n,-1,T.text); }
    g_fill(&G,16,gh-52,SIDE-32,1,T.line); g_text(&G,16,gh-34,"Advanced",-1,T.text); if(toggle(SIDE-92,gh-38,adv,T.card)) na=!adv;
    if(np!=pg||na!=adv){ if(na!=adv){ adv=na; save(g_mode,g_theme,g_big); } if(np!=pg) foc=np; pg=np; sure=0; err[0]=0; e.type=EV_NONE; continue; }
    g_title(&G,X0,14,PG[pg].n,T.text); cy=54; int r=PG[pg].f(); nfoc=fi; if(r){ e.type=EV_NONE; continue; } if(P.on) list(); present(&e); { static int hov; if(hov!=P.on){ struct req q={RQ_HOVER}; q.x=hov=P.on; gui_send(&q); } } if(!looked&&pg==7){ looked=1; up_usb(); e.type=EV_NONE; continue; }
    int ms=again?400:-1; if(again) again--; do gui_wait(&e,-1,ms); while(e.type==EV_MOVE&&!P.on); } }
