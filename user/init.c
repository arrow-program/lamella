// The first process. Runs /etc/rc if it is there and opens what was chosen (/etc/start: desktop or shell). Starts the shell again whenever it ends
#include "ulib.h"
static char*env[]={"PATH=/usr/local/bin:/usr/bin:/bin:/usr/sbin:/linux","LANG=C.UTF-8","HOME=/home","TERM=linux","USER=root","PS1=","SHELL=/bin/sh",NULL};
static void say(const char*s){ i64 f=open("/dev/bootlog",O_WR,0); if(f<0) return; write(f,s,strlen(s)); close(f); }   // Steps of the start screen
static int has(const char*f,const char*w){ char b[256]={0}; i64 h=open(f,0,0); if(h<0) return 0; read(h,b,255); close(h); return strstr(b,w)!=NULL; }
static i64 run(const char*p,char**a){ i64 k=fork(); if(!k){ SC(112,0,0,0,0); int pg=getpid(); ioctl(0,0x540e,0); ioctl(0,0x5410,&pg); execve(p,a,env); exit(127); } return k; }
static int esc(void){ return has("/dev/boot","\nesc"); } static void nop(int s){}
static int wait_(i64 p,int up){ int s; i64 r; while((r=waitpid(-1,&s,0))!=p){ if(r==-4&&up&&esc()) kill(p,9); else if(r<0&&r!=-4) return 0; } return s; }   // up: starting. On Esc (SIGUSR1 arrives) stop waiting and end it
int main(int c,char**v){
  chdir("/home"); sigset(10,nop); int desk=has("/etc/start","desktop")&&!esc(),st; i64 p;
  say("step 0 P0 Programs"); say("step 1 P1 /etc/rc"); if((p=fork())==0){ char*a[]={"sh","/etc/rc",NULL}; execve("/bin/sh",a,env); exit(127); } wait_(p,1);
  say("step 1 P2 Update watcher"); say("note in background"); if(fork()==0){ char*a[]={"update","--watch",NULL}; execve("/bin/update",a,env); exit(127); }   // Confirms a version being tried, and watches for USB sticks
  if(desk){ say("step 1 P3 Desktop"); char*a[]={"desktop",NULL}; if((st=wait_(run("/bin/desktop",a),1))) printf("The desktop stopped. You can use this shell. (To always start here, type: startup shell)\n"); flush(); }
  else { say("step 1 P3 Shell"); if(has("/etc/start","hold")&&!esc()) say("wait 3000"); }
  for(;;){ char*a[]={"-sh",NULL}; wait_(run("/bin/sh",a),0); printf("[shell ended, restarting]\n"); flush(); }
}
