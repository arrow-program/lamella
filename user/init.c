// The first process. Runs /etc/rc if it is there, then lets someone in and opens what was chosen (/etc/start: desktop or shell).
// As long as there are no users besides root, nobody has to sign in and everything runs as root in /home
#include "acct.h"
static char*env[]={"PATH=" PATH_,"LANG=C.UTF-8","HOME=/home","TERM=linux","USER=root","PS1=","SHELL=/bin/sh",NULL,NULL};   // The last one: TZ
static void say(const char*s){ i64 f=open("/dev/bootlog",O_WR,0); if(f<0) return; write(f,s,strlen(s)); close(f); }   // Steps of the start screen
static int has(const char*f,const char*w){ char b[256]={0}; i64 h=open(f,0,0); if(h<0) return 0; read(h,b,255); close(h); return strstr(b,w)!=NULL; }
static void nodesk(void){ struct st s; if(has("/etc/start","desktop")&&stat("/bin/desktop",&s)<0){ printf("The desktop is not installed, or it stopped. (To always start in the shell, type: startup shell)\n"); flush(); } }
static int ram(void){ u64 s[14]={0}; SC(99,s,0,0,0); return s[4]>>20; }   // MB
static int esc(void){ return has("/dev/boot","\nesc"); } static void nop(int s){}
static void term(void){ SC(112,0,0,0,0); int pg=getpid(); ioctl(0,0x540e,0); ioctl(0,0x5410,&pg); }
static i64 run(const char*p,char**a){ i64 k=fork(); if(!k){ term(); execve(p,a,env); exit(127); } return k; }
static int wait_(i64 p,int up){ int s; i64 r; while((r=waitpid(-1,&s,0))!=p){ if(r==-4&&up&&esc()) kill(p,9); else if(r<0&&r!=-4) return 0; } return s; }   // up: starting. On Esc (SIGUSR1 arrives) stop waiting and end it
static void clear(const char*p){ struct st s; if(lstat(p,&s)<0) return; if(!ISDIR(s.mode)){ unlink(p); return; } i64 f=open(p,0200000|O_CLOEXEC,0),m; char b[2048]; while(f>=0&&(m=getdents(f,b,2048))>0) for(i64 q=0;q<m;){ struct dent*e=(void*)(b+q); q+=e->len; char x[400]; if(strcmp(e->name,".")&&strcmp(e->name,"..")&&snprintf(x,400,"%s/%s",p,e->name)<400) clear(x); } if(f>=0) close(f); rmdir(p); }

// The screen, the keyboard and the network card belong to whoever sits here
static void seat(u32 u,u32 g){ static const char*const d[]={"display","input","keymap","bootlog","net","netmon","netcon","console","clip"}; i64 f=open("/dev/clip",O_CLOEXEC,0); if(f>=0){ for(int i=0;i<50&&ioctl(f,0x4c21,0)==-11;i++) { u64 t[2]={0,10000000}; SC(35,t,0,0,0); } close(f); } for(int i=0;i<9;i++){ char p[24]; snprintf(p,24,"/dev/%s",d[i]); SC(92,p,u,g,0); } }
static void keys(const char*home){ char p[160],b[4]={0}; snprintf(p,160,"%s/.keymap",home); i64 f=open(p,O_CLOEXEC,0); if(f<0) return; read(f,b,2); close(f); if(strcmp(b,"jp")&&strcmp(b,"us")) return; if((f=open("/dev/keymap",O_WR,0))>=0){ write(f,b,2); close(f); } }   // Your own keyboard layout
static void session(const struct acct*a,int desk){
  clear("/tmp/.gui"); clear("/tmp/.X11-unix"); seat(a->uid,a->gid); i64 p=fork(); if(!p){ term(); char**e=ac_env(a); if(ac_become(a)) exit(1); if(chdir(a->home)<0) chdir("/"); keys(a->home); int st=1; if(desk){ char*v[]={"desktop",NULL}; i64 k=fork(); if(!k){ execve("/bin/desktop",v,e); exit(127); } st=wait_(k,1); if(st){ printf("The desktop could not start. This is a shell.\n"); flush(); } } if(st){ char*v[]={"-sh",NULL}; term(); execve("/bin/sh",v,e); } exit(0); }
  wait_(p,0); if(a->uid&&!fork()){ if(!ac_become(a)){ kill(-1,15); u64 t[2]={0,300000000}; SC(35,t,0,0,0); kill(-1,9); } exit(0); }   // Nothing of this user keeps running
  u64 t[2]={0,400000000}; SC(35,t,0,0,0); seat(0,0); i64 f=open("/etc/keymap",O_CLOEXEC,0); char b[4]={0}; if(f>=0){ read(f,b,2); close(f); if((f=open("/dev/keymap",O_WR,0))>=0){ write(f,b,2); close(f); } } }
// Asks for name and password in the text screen. Exit code: 10 + place in the list of users, 9 = root
static int login(void){
  term(); struct acct l[AC_MAX]; int n=ac_list(l,AC_MAX); char u[64],w[160]; printf("\n"); for(;;){ char nm[33]; flush(); if(ac_prompt(0,"Name: ",u,33,1)<=0) continue; snprintf(nm,33,"%s",u); int ok=1; if(!ac_open(nm)){ ok=ac_prompt(0,"Password: ",w,160,0)>=0&&ac_check(nm,w); memset(w,0,160); } if(ok){ if(!strcmp(nm,"root")) return 9; for(int i=0;i<n;i++) if(!strcmp(l[i].name,nm)) return 10+i; } u64 t[2]={1,0}; SC(35,t,0,0,0); printf("The name or the password is wrong.\n"); } }
// What the installer was told: lines "user NAME HASH auto|ask", "host NAME", "TZ RULE", "keymap jp|us", "start desktop|shell", "color N"
static void lang_in(const char*c){   // A language that the installer left on the disk (inst_lang in inst.c)
  char p[64]; struct st s; u8 b[512]; snprintf(p,64,"/lamella/lang/%s.txt",c); if(!strcmp(c,"en")||stat(p,&s)>=0||stat("/lamella/lang",&s)<0) return; i64 d=open("/dev/hda",O_CLOEXEC,0); if(d<0) return; u32 n[2]; if(pread(d,b,512,96*512)==512&&!memcmp(b,"LAMLNG1",8)&&!strncmp((char*)b+8,c,8)){ memcpy(n,b+16,8); u64 at=97*512; for(int k=0;k<2;k++){ if(!n[k]||n[k]>1u<<20) continue; char*t=malloc(n[k]); if(pread(d,t,n[k],at)==(i64)n[k]){ snprintf(p,64,"/lamella/lang/%s.%s",c,k?"ttf":"txt"); i64 f=open(p,O_WR|O_CREAT|O_TRUNC|O_CLOEXEC,0644); if(f>=0){ write(f,t,n[k]); close(f); } } free(t); at+=(n[k]+511)&~511u; } } close(d); }
static void setup(void){
  i64 f=open("/etc/setup",O_CLOEXEC,0); if(f<0) return; char b[512]={0}; read(f,b,511); close(f); for(char*p=b;*p;){ char*e=strchr(p,'\n'); if(e) *e=0; char*a=strchr(p,' '); if(a){ *a++=0; char*h=strchr(a,' '); if(h) *h++=0;
    if(!strcmp(p,"user")&&h){ char*au=strchr(h,' '); if(au) *au++=0; const char*w=ac_add(a,"",!strcmp(h,"-")?"":h,1); if(w&&ac_find(a,0,NULL)) printf("The user %s could not be made: %s\n",a,w); else if(au&&!strcmp(au,"auto")) ac_setauto(a); }
    else if(!strcmp(p,"host")) host_set(a); else if(!strcmp(p,"color")){ struct acct u; char q[160]; if(ac_list(&u,1)) snprintf(q,160,"%s/.desktop",u.home); else strcpy(q,"/home/.desktop"); if((f=open(q,O_WR|O_CREAT|O_TRUNC,0644))>=0){ write(f,"color ",6); write(f,a,1); write(f,"\n",1); close(f); if(q[6]!='.') SC(92,q,u.uid,u.gid,0); } }
    else if(!strcmp(p,"keymap")||!strcmp(p,"start")||!strcmp(p,"TZ")||!strcmp(p,"lang")){ char q[24]; snprintf(q,24,"/etc/%s",p); if((f=open(q,O_WR|O_CREAT|O_TRUNC,0644))>=0){ write(f,a,strlen(a)); write(f,"\n",1); close(f); } if(!strcmp(p,"lang")) lang_in(a); } } if(!e) break; p=e+1; } unlink("/etc/setup"); SC(306,0,0,0,0); }
int main(int c,char**v){
  chdir("/home"); sigset(10,nop); setup(); { static char z[100]="TZ=JST-9"; char b[80]={0}; i64 f=open("/etc/TZ",O_CLOEXEC,0); if(f>=0){ if(read(f,b,79)>0) snprintf(z,100,"TZ=%s",b); close(f); } char*q=strchr(z,'\n'); if(q) *q=0; env[7]=z; memset(b,0,80); if((f=open("/etc/hostname",O_CLOEXEC,0))>=0){ read(f,b,64); close(f); int l=0; while(b[l]>' ') l++; if(l) SC(170,b,l,0,0); } } int st,first=1,live=has("/dev/boot","state live"); i64 p; struct st s;
  say("step 0 P0 Programs"); say("step 1 P1 /etc/rc"); if((p=fork())==0){ char*a[]={"sh","/etc/rc",NULL}; execve("/bin/sh",a,env); exit(127); } wait_(p,1);
  say("step 1 P2 Update watcher"); say("note in background"); if(fork()==0){ char*a[]={"update","--watch",NULL}; execve("/bin/update",a,env); exit(127); }   // Confirms a version being tried, and watches for USB sticks
  int gone=0; for(;;first=0){
    int desk=has("/etc/start","desktop")&&!(first&&esc())&&stat("/bin/desktop",&s)>=0; struct acct l[AC_MAX],a; int n=ac_list(l,AC_MAX);
    if(!n){   // Only root
      if(first&&live&&!esc()&&ram()>=44&&stat("/bin/setup",&s)>=0){ say("step 1 P3 Installer"); char*w[]={"desktop","--greet","setup",NULL}; st=wait_(run("/bin/desktop",w),1); seat(0,0); if(st==11<<8) desk=1; if(st==13<<8){ char*t[]={"install",NULL}; wait_(run("/bin/install",t),0); } else if(st!=11<<8&&st!=12<<8) printf("To install, type: install\n"); flush(); }   // Started from the CD. 11: try it without installing  13: install in the text screen. With little memory or no graphics, only the text screen
      if(desk&&!gone){ say("step 1 P3 Desktop"); char*w[]={"desktop",NULL}; if((st=wait_(run("/bin/desktop",w),1))) printf("The desktop stopped. You can use this shell. (To always start here, type: startup shell)\n"); flush(); gone=1; }
      else if(first){ say("step 1 P3 Shell"); if(has("/etc/start","hold")&&!esc()) say("wait 3000"); }
      if(first) nodesk(); char*w[]={"-sh",NULL}; wait_(run("/bin/sh",w),0); if(!ac_list(l,1)){ printf("[shell ended, restarting]\n"); flush(); } continue; }
    if(first&&!esc()&&ac_auto(a.name)&&!ac_find(a.name,0,&a)){ say(desk?"step 1 P3 Desktop":"step 1 P3 Shell"); session(&a,desk); continue; }
    st=-1; if(desk){ clear("/tmp/.gui"); if(first) say("step 1 P3 Sign in"); char*w[]={"desktop","--greet","login",NULL}; st=wait_(run("/bin/desktop",w),1)>>8; }
    if(st<9||st>=10+n){ if(first) say("step 1 P3 Sign in"),nodesk(); i64 k=fork(); if(!k) exit(login()); st=wait_(k,0)>>8; desk=0; }
    n=ac_list(l,AC_MAX); if(st==9&&!ac_find("root",0,&a)) session(&a,desk); else if(st>=10&&st<10+n) session(&l[st-10],desk); }
}
