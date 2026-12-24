// 最初のプロセス。/etc/rc があれば実行し、対話シェルを立て直し続ける
#include "ulib.h"
int main(int c,char**v){
  static char*env[]={"PATH=/bin:/linux","HOME=/home","TERM=linux","USER=root","PS1=","SHELL=/bin/sh",NULL};
  chdir("/home"); i64 p; int st;
  if((p=fork())==0){ char*a[]={"sh","/etc/rc",NULL}; execve("/bin/sh",a,env); exit(127); } SC(61,p,&st,0,0);
  if(fork()==0){ char*a[]={"update","--watch",NULL}; execve("/bin/update",a,env); exit(127); }   // 試し起動の確定と、USB メモリの見張り
  for(;;){
    if((p=fork())==0){ SC(112,0,0,0,0); int pg=getpid(); ioctl(0,0x540e,0); ioctl(0,0x5410,&pg); char*a[]={"-sh",NULL}; execve("/bin/sh",a,env); exit(127); }
    while(waitpid(-1,&st,0)!=p); printf("[shell ended, restarting]\n"); flush();
  }
}
