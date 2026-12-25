// tasks: the task manager. What runs, how much of the processor and memory it uses, and a button to end it. Looks once a second and redraws only what changed
#include "gui.h"
enum { MAXT=256, HN=61, HEAD=112, ROWH=28, FOOT=52 };
struct task { int pid,ppid,cpu,icon; u64 ticks,kb; char st,name[32],args[96]; };   // cpu: 0-1000
static struct task L[MAXT],O[MAXT]; static int n,on,sel=-1,top,sort_=1,force; static int H[2][HN]; static u64 tot,idle,used,all,sent; static char note[64];
static int slurpf(const char*f,char*b,int m){ i64 h=open(f,O_CLOEXEC,0); if(h<0) return -1; i64 r=read(h,b,m-1); close(h); b[r>0?r:0]=0; return r; }
static u64 num(const char**p){ while(**p==' ') ++*p; u64 v=0; while(**p>='0'&&**p<='9') v=v*10+*(*p)++-'0'; while(**p&&**p!=' '&&**p!='\n') ++*p; return v; }
static u64 field(const char*b,const char*k){ const char*p=strstr(b,k); if(!p) return 0; p+=strlen(k); return num(&p); }
static const struct { const char*n,*s; int icon; } A[]={{"desktop","Desktop",I_LOGO},{"term","Terminal",I_TERM},{"files","Files",I_FILES},{"settings","Settings",I_SET},{"network","Network",I_NET},{"tasks","Task Manager",I_TASKS},{"updater","Update",I_RESTART},{"init","System",I_LOGO},{"sh","Shell",I_TERM},{"fps","Frame rate",I_APP}};
static int less(struct task*a,struct task*b){ if(sort_==1&&a->cpu!=b->cpu) return a->cpu>b->cpu; if(sort_==2&&a->kb!=b->kb) return a->kb>b->kb; if(sort_==0){ int c=strcasecmp(a->name,b->name); if(c) return c<0; } return a->pid<b->pid; }
static void look(void){
  char b[600],f[40]; memcpy(O,L,sizeof L); on=n; n=0; slurpf("/proc/stat",b,600); const char*p=b+4; u64 u=num(&p); num(&p); u64 s=num(&p),i=num(&p),t=u+s+i,dt=t-tot; int first=!tot; if(!dt) dt=1; int busy=first?0:(int)((dt-MIN(dt,i-idle))*1000/dt); tot=t; idle=i;
  slurpf("/proc/meminfo",b,600); all=field(b,"MemTotal:"); used=all-field(b,"MemAvailable:"); if(!first) memmove(H[0],H[0]+1,sizeof H[0]-sizeof(int)),memmove(H[1],H[1]+1,sizeof H[1]-sizeof(int)); H[0][HN-1]=busy; H[1][HN-1]=all?used*1000/all:0;
  i64 d=open("/proc",O_CLOEXEC,0); static char e[4096]; i64 r; while((r=SC(217,d,e,sizeof e,0))>0) for(i64 o=0;o<r;){ char*x=e+o,*nm=x+19; o+=*(u16*)(x+16); if(nm[0]<'1'||nm[0]>'9'||n==MAXT) continue;
    struct task*k=&L[n]; memset(k,0,sizeof*k); k->pid=atoi(nm); snprintf(f,40,"/proc/%d/stat",k->pid); if(slurpf(f,b,600)<=0) continue; char*q=strchr(b,'('),*z=strrchr(b,')'); if(!q||!z) continue; *z=0; snprintf(k->name,32,"%s",q+1); p=z+2; k->st=*p++; if(k->st=='Z') continue;
    k->ppid=num(&p); for(int j=0;j<9;j++) num(&p); k->ticks=num(&p); k->ticks+=num(&p); for(int j=0;j<8;j++) num(&p); k->kb=num(&p)*4; int have=0; for(int j=0;j<on;j++) if(O[j].pid==k->pid) k->cpu=MIN(1000,(k->ticks-O[j].ticks)*1000/dt),have=1; if(!have) k->cpu=first?0:MIN(1000,k->ticks*1000/dt);
    snprintf(f,40,"/proc/%d/cmdline",k->pid); int m=slurpf(f,k->args,96); for(int j=0;j<m-1;j++) if(!k->args[j]) k->args[j]=' '; k->icon=I_APP; for(int j=0;j<(int)(sizeof A/sizeof*A);j++) if(!strcmp(k->name,A[j].n)) strcpy(k->name,A[j].s),k->icon=A[j].icon; n++; }
  close(d); for(int a=1;a<n;a++){ struct task x=L[a]; int j=a; for(;j&&less(&x,&L[j-1]);j--) L[j]=L[j-1]; L[j]=x; }
  int found=0; for(int j=0;j<n;j++) if(L[j].pid==sel) found=1; if(!found&&sel>=0){ if(sent) snprintf(note,64,"Ended."); sel=-1; sent=0; force=0; } }
static void mb(char*b,int m,u64 kb){ if(kb<1000) snprintf(b,m,"%d KB",(int)kb); else snprintf(b,m,"%d.%d MB",(int)(kb/1024),(int)(kb%1024*10/1024)); }
static void card(int i,int x,int w){
  char b[48],c[24],d[24]; u32 fill=g_blend(T.field,T.acc,90); g_round(&G,x,12,w,HEAD-24,R_WIN,T.card); g_text(&G,x+14,20,i?"Memory":"Processor",-1,T.dim); if(i){ mb(c,24,used); mb(d,24,all); snprintf(b,48,"%s of %s",c,d); } else snprintf(b,48,"%d%%",(H[0][HN-1]+5)/10); g_text(&G,x+w-14-g_textw(b,-1),20,b,-1,T.text);
  int y=44,h=HEAD-24-44+4,X=x+14,W=w-28,last=-1; g_fill(&G,X,y,W,h,T.field); for(int k=0;k<W;k++){ int q=k*(HN-1)*16/W,j=q/16,f=q%16,v=(H[i][j]*(16-f)+H[i][MIN(j+1,HN-1)]*f)/16,z=y+h-2-v*(h-3)/1000; g_fill(&G,X+k,z,1,y+h-z,fill); int o=last<0?z:last; g_fill(&G,X+k,MIN(o,z),1,(o>z?o-z:z-o)+2,T.pri); last=z; } }
static int rows(void){ return MAX(1,(gh-HEAD-ROWH-FOOT)/ROWH); }
static int colx(int c){ return c==2?gw-26:c==1?gw-126:c==3?gw-206:16; }   // Right end of the columns with numbers
static void right(int x,int y,const char*s,u32 c){ g_text(&G,x-g_textw(s,-1),y,s,-1,c); }
static u32 hash; static u32 mixh(u32 h,const char*s){ while(*s) h=(h^(u8)*s++)*16777619; return h*31+7; }
static int list(int force_){   // 1 if something was drawn
  char b[24]; int m=rows(); top=MAX(0,MIN(top,n-m)); u32 h=2166136261u; h=(h^sel^top<<8^sort_<<20^n<<24)*16777619; for(int i=top;i<n&&i<top+m;i++){ h=mixh(h,L[i].name); h=(h^L[i].pid)*16777619; h=(h^(L[i].cpu+5)/10^(u32)(L[i].kb*10/1024)<<8)*16777619; } if(h==hash&&!force_) return 0; hash=h;
  g_fill(&G,0,HEAD,gw,gh-HEAD-FOOT,T.field); g_fill(&G,0,HEAD,gw,ROWH,T.panel); static const char*const t[]={"Name","CPU","Memory","ID"}; for(int i=0;i<4;i++){ u32 c=i==sort_?T.pri:T.dim; if(i) right(colx(i),HEAD+5,t[i],c); else g_text(&G,16,HEAD+5,t[i],-1,c); }
  for(int i=top;i<n&&i<top+m;i++){ struct task*k=&L[i]; int y=HEAD+ROWH+(i-top)*ROWH,s=k->pid==sel; if(s) g_round(&G,6,y+1,gw-12,ROWH-2,R_BTN,T.acc); u32 c=s?T.on:T.text,d=s?T.on:T.dim; g_ink=s?T.on:0; g_icon(&G,16,y+6,1,k->icon); g_ink=0; g_text(&G,42,y+5,k->name,-1,c); int x=42+g_textw(k->name,-1)+14,w=colx(3)-50-x; if(w>30) g_text(&G,x,y+5,k->args,g_fit(k->args,-1,w,NULL),d);
    snprintf(b,24,"%d",k->pid); right(colx(3),y+5,b,d); snprintf(b,24,"%d%%",(k->cpu+5)/10); right(colx(1),y+5,b,k->cpu>=5?c:d); mb(b,24,k->kb); right(colx(2),y+5,b,c); }
  if(n>m){ int H_=m*ROWH,k=MAX(20,H_*m/n); g_round(&G,gw-6,HEAD+ROWH+(H_-k)*top/(n-m),4,k,2,T.btn_line); } return 1; }
static struct task*chosen(void){ for(int i=0;i<n;i++) if(L[i].pid==sel) return &L[i]; return NULL; }
static int needed(struct task*k){ return k->pid==1||!strcmp(k->name,"Desktop"); }   // Lamella or the screen would go away with it
static void end(void){ struct task*k=chosen(); if(!k||needed(k)) return; i64 r=kill(sel,force?9:15); if(r<0) snprintf(note,64,"This could not be ended."); else note[0]=0,sent=now_ms(); }
static int foot(struct uev*e){
  char b[100]; int y=gh-FOOT; struct task*k=chosen(); g_fill(&G,0,y,gw,FOOT,T.panel); int act=k&&!needed(k),hit=0; if(!k) snprintf(b,100,note[0]?"%s":"%d running",note[0]?(u64)note:(u64)n); else if(!act) snprintf(b,100,"Lamella needs this one."); else snprintf(b,100,note[0]?"%s":force?"%s does not answer.":sent?"Asked %s to end...":"%s",note[0]?note:k->name);
  g_text(&G,16,y+17,b,g_fit(b,-1,gw-180,NULL),T.dim); if(act) hit=ui_button(e,gw-142,y+10,126,32,force?"End now":"End task",1); else { g_round(&G,gw-142,y+10,126,32,R_BTN,T.card); g_text(&G,gw-79-g_textw("End task",-1)/2,y+17,"End task",-1,T.dim); } return hit; }
int tasks(void){
  if(gui_open("Task Manager",560,440,I_TASKS)) return 1; struct uev e={0}; u64 next=0; int full=1;
  for(;;){
    u64 t=now_ms(); int fresh=0; if(t>=next){ look(); next=t+1000; fresh=1; if(sent&&t-sent>2500&&!force) force=1; }
    if(e.type==EV_CLOSE) return 0; if(e.type==EV_SIZE||e.type==EV_THEME) full=e.type==EV_SIZE?2:1; int o=sel,i=-1; for(int j=0;j<n;j++) if(L[j].pid==sel) i=j;
    if(e.type==EV_WHEEL) top+=(int)e.code; if(e.type==EV_KEY){ int k=e.code,m=rows(); if(k==K_UP) i=MAX(0,i-1); else if(k==K_DOWN) i=MIN(n-1,i+1); else if(k==K_PGDN) i=MIN(n-1,i+m); else if(k==K_PGUP) i=MAX(0,i-m); else if(k==K_HOME) i=0; else if(k==K_END) i=n-1; else if(k==K_DEL) end(); if(i>=0&&k!=K_DEL){ sel=L[i].pid; top=MIN(i,MAX(top,i-m+1)); } }
    if(e.type==EV_DOWN&&e.code==1&&e.y>=HEAD&&e.y<gh-FOOT){ if(e.y<HEAD+ROWH){ sort_=e.x>gw-108?2:e.x>gw-190?1:e.x>gw-260?3:0; for(int a=1;a<n;a++){ struct task x=L[a]; int j=a; for(;j&&less(&x,&L[j-1]);j--) L[j]=L[j-1]; L[j]=x; } } else { int j=top+(e.y-HEAD-ROWH)/ROWH; sel=j<n?L[j].pid:-1; } }
    if(sel!=o) sent=0,force=0,note[0]=0;
    if(full) g_fill(&G,0,0,gw,HEAD,T.panel); if(full||fresh){ int w=(gw-44)/2; card(0,16,w); card(1,28+w,w); } int l=list(full); if(foot(&e)){ end(); next=t+300; e.type=EV_NONE; continue; }
    if(full==2){ struct req q={RQ_BUF}; q.w=gw; q.h=gh; gui_send(&q); } else if(full) gui_damage(0,0,gw,gh); else { if(fresh) gui_damage(0,0,gw,HEAD); if(l) gui_damage(0,HEAD,gw,gh-HEAD-FOOT); if(l||e.type!=EV_TIME) gui_damage(0,gh-FOOT,gw,FOOT); } full=0;
    t=now_ms(); do gui_wait(&e,-1,next>t?(int)(next-t):0); while(e.type==EV_MOVE); } }
