// sudo, su, passwd: the only programs that run as root for someone else (setuid). Kept apart from kbox and small, because every line here must be right
#include "acct.h"
static struct acct me; static u32 uid;
static int no(const char*w,const char*s){ eprintf("%s: %s\n",w,s); return 1; }
static void wait1(void){ u64 t[2]={1,0}; SC(35,t,0,0,0); }
static int tty(void){ i64 f=open("/dev/tty",O_RDWR|O_CLOEXEC,0); return f<0?-1:(int)f; }
static int up(void){ u64 t[2]={0}; SC(228,1,t,0,0); return t[0]; }
static void stamp(char*b){ snprintf(b,64,SYSTMP"/sudo-%u-%d",uid,(int)SC(124,0,0,0,0)); }   // For this user in this terminal, 5 minutes
static int fresh(void){ char p[64],b[16]={0}; stamp(p); i64 f=open(p,O_CLOEXEC,0); if(f<0) return 0; read(f,b,15); close(f); int a=up()-(int)atoi(b); return a>=0&&a<300; }
static void renew(void){ char p[64],b[16]; stamp(p); unlink(p); i64 f=open(p,O_WR|O_CREAT|O_CLOEXEC,0600); if(f<0) return; int n=snprintf(b,16,"%d",up()); write(f,b,n); close(f); }
// The password of name. in: 1=read it from the standard input without asking
static int auth(const char*w,const char*name,int in,int quiet){
  if(ac_open(name)) return 0; if(quiet) return no(w,"a password is needed"); char b[160],q[80]; int f=in?0:tty(); if(f<0) return no(w,"there is no terminal to ask for the password"); snprintf(q,80,"Password for %s: ",name);
  for(int k=0;k<(in?1:3);k++){ int n=in?ac_line(0,b,160):ac_prompt(f,q,b,160,0),ok=n>=0&&ac_check(name,b); memset(b,0,sizeof b); if(n<0) return no(w,"stopped"); if(ok){ if(!in) close(f); return 0; } wait1(); eprintf("%s: wrong password\n",w); } return 1; }
static int launch(const char*w,const struct acct*to,char**v,char**env){
  if(ac_become(to)) return no(w,"cannot change the user"); i64 r=-2; if(strchr(v[0],'/')) r=execve(v[0],v,env); else for(const char*p=PATH_;*p;){ char b[512]; int n=0; while(*p&&*p!=':'&&n<200) b[n++]=*p++; if(*p) p++; snprintf(b+n,300,"/%s",v[0]); i64 e=execve(b,v,env); if(e!=-2) r=e; if(e!=-2&&e!=-13) break; } eprintf("%s: %s: %s\n",w,v[0],r==-2?"not found":errstr(r)); return r==-2?127:126; }
static int sudo(int c,char**v){
  int i=1,sh=0,in=0,quiet=0; struct acct to; ac_find(NULL,0,&to); const char*who=NULL; for(;i<c&&v[i][0]=='-';i++){ if(!strcmp(v[i],"--")){ i++; break; } if(!strcmp(v[i],"-i")||!strcmp(v[i],"-s")) sh=1; else if(!strcmp(v[i],"-S")) in=1; else if(!strcmp(v[i],"-n")) quiet=1; else if(!strcmp(v[i],"-k")){ char p[64]; stamp(p); unlink(p); if(c==2) return 0; } else if(!strcmp(v[i],"-u")&&i+1<c) who=v[++i]; else if(strcmp(v[i],"-E")&&strcmp(v[i],"-H")) return no("sudo","usage: sudo [-u USER] [-i] [-n] [-S] [-k] COMMAND..."); }
  if(who&&ac_find(who,0,&to)) return no("sudo","there is no such user"); if(uid&&!ac_in(me.name,"sudo")){ eprintf("sudo: %s is not an administrator\n",me.name); return 1; }
  char*set[32]; int ns=0; while(i<c&&!sh&&strchr(v[i],'=')&&strchr(v[i],'=')>v[i]&&!strchr(v[i],'/')) { if(ns<16) set[ns++]=v[i]; i++; } if(i>=c&&!sh) return no("sudo","usage: sudo COMMAND..."); if(uid&&!fresh()&&auth("sudo",me.name,in,quiet)) return 1; if(uid&&!in) renew();
  static char*shell[3]; if(sh&&i>=c){ shell[0]=to.shell; v=shell; i=0; }
  char**e=ac_env(&to),*env[64],sv[4][160]; int n=0; if(!uid&&!to.uid) for(char**q=environ;*q&&n<40;q++) env[n++]=*q; else { while(*e) env[n++]=*e++; static const char*const keep[]={"DISPLAY","COLORTERM"}; for(int k=0;k<2;k++){ char*q=getenv(keep[k]); if(q&&strlen(q)<100){ snprintf(sv[k],160,"%s=%s",keep[k],q); env[n++]=sv[k]; } } if(uid){ snprintf(sv[2],160,"SUDO_USER=%s",me.name); snprintf(sv[3],160,"LAMELLA_HOME=%s",me.home); env[n++]=sv[2]; env[n++]=sv[3]; } }   // Nothing else of the caller is taken over (LD_PRELOAD and so on)
  for(int k=0;k<ns;k++) env[n++]=set[k]; env[n]=NULL; return launch("sudo",&to,v+i,env); }
static int su(int c,char**v){
  int i=1,full=0; const char*who="root",*cmd=NULL; for(;i<c;i++) if(!strcmp(v[i],"-")||!strcmp(v[i],"-l")) full=1; else if(!strcmp(v[i],"-c")&&i+1<c) cmd=v[++i]; else if(v[i][0]!='-') who=v[i]; else return no("su","usage: su [-] [USER] [-c COMMAND]");
  struct acct to; if(ac_find(who,0,&to)) return no("su","there is no such user"); if(uid&&auth("su",who,0,0)) return 1; if(full) chdir(to.home); char*a[]={full&&!cmd?"-sh":to.shell,cmd?"-c":NULL,(char*)cmd,NULL}; char**e=ac_env(&to); if(ac_become(&to)) return no("su","cannot change the user"); execve(to.shell,a,e); return no("su","cannot start the shell"); }
static int passwd(int c,char**v){
  int del=0,in=0; const char*who=me.name; for(int i=1;i<c;i++) if(!strcmp(v[i],"-d")) del=1; else if(!strcmp(v[i],"-S")) in=1; else if(v[i][0]!='-') who=v[i]; else return no("passwd","usage: passwd [-d] [USER]    (-d: no password)"); if(uid&&strcmp(who,me.name)) return no("passwd","only root can change the password of someone else"); if(ac_find(who,0,NULL)) return no("passwd","there is no such user");
  char a[160]="",b[160]="",h[128]; if(in&&uid&&ac_open(who)) ac_line(0,a,160); else if(uid&&auth("passwd",who,in,0)) return 1; a[0]=0; int f=in?-1:tty(); if(!del){ if(f<0){ if(ac_line(0,a,129)<0) return 1; } else { if(ac_prompt(f,"New password: ",a,129,0)<0||ac_prompt(f,"Again: ",b,129,0)<0) return no("passwd","stopped"); if(strcmp(a,b)) return no("passwd","the two are not the same. Nothing was changed"); } if(!*a) return no("passwd","nothing was typed. (-d takes the password away)"); }
  ac_hash(a,h); memset(a,0,sizeof a); memset(b,0,sizeof b); const char*e=ac_pass(who,h); if(e) return no("passwd",e); printf("%s\n",del?"There is no password now.":"The password was changed."); return 0; }
int main(int c,char**v){
  for(;;){ i64 f=open("/dev/null",O_RDWR,0); if(f<0) return 1; if(f>2){ close(f); break; } }   // Someone may have started this with 0-2 closed
  uid=SC(102,0,0,0,0); if(SC(107,0,0,0,0)) return no("sudo","this program lost its setuid mark"); if(ac_find(NULL,uid,&me)) return no("sudo","who are you?"); const char*n=c&&v[0]?strrchr(v[0],'/'):NULL; n=n?n+1:c&&v[0]?v[0]:""; return !strcmp(n,"su")?su(c,v):!strcmp(n,"passwd")?passwd(c,v):sudo(c,v); }
