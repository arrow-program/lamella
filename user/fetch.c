// fetch: the logo and a short summary of this computer
#include "ulib.h"
static int get(const char*f,char*b,int n){ i64 k=open(f,0,0),r=0; int l=0; if(k>=0){ while(l<n-1&&(r=read(k,b+l,n-1-l))>0) l+=r; close(k); } b[l]=0; return l; }
// The value after a word at the beginning of a line, up to the end of the line
static char*field(char*s,const char*k,char*o,int n){ *o=0; for(u64 l=strlen(k);s;){ if(!strncmp(s,k,l)){ s+=l; while(*s==' '||*s==':'||*s=='\t') s++; int i=0; while(*s&&*s!='\n'&&i<n-1) o[i++]=*s++; o[i]=0; return o; } s=strchr(s,'\n'); if(s) s++; } return o; }
// Which layer of the logo is at this place (0=none). The coordinates are those of assets/logo.png (1024x1024). Same shape as kernel/splash.c
static int layer(int x,int y){ int f=x>512; if(f) x=1024-x,y=1024-y; if(x>492) return 0; int a=507-x; if(a<0) a=0; for(int k=0;k<3;k++){ int d=y-352-160*k; if(a+2*(d<0?-d:d)<=320&&(!k||10000*d>=480000-5612*a)) return k+1; } return 0; }
#define N 22   // Dots on a side. Two dots on top of each other make one character
static int dot(int i,int j){ int c[4]={0}; for(int s=0;s<16;s++) c[layer(512+(8*i+s%4*2+1-4*N)*685/(8*N),512+(8*j+s/4*2+1-4*N)*685/(8*N))]++; if(c[0]>8) return 0; int m=1; for(int k=2;k<4;k++) if(c[k]>c[m]) m=k; return m; }
static void art(int y){ static const char*const col[]={"","96","94","34"}; int was=0; for(int x=0;x<N;x++){ int a=y<N/2?dot(x,2*y):0,b=y<N/2?dot(x,2*y+1):0,c=a?a:b; if(c&&c!=was) printf("\033[%sm",col[was=c]); printf(a&&b?"\u2588":a?"\u2580":b?"\u2584":" "); } printf("\033[0m   "); }
static char L[16][160]; static int nl;
static void line(const char*k,const char*v){ if(*v&&nl<16) snprintf(L[nl++],160,"\033[1;96m%-9s\033[0m %s",k,v); }
static void size(char*o,u64 used,u64 all){ if(all>=10240) snprintf(o,80,"%llu.%llu of %llu.%llu GB",used/1024,used%1024*10/1024,all/1024,all%1024*10/1024); else snprintf(o,80,"%llu of %llu MB",used,all); }
static void cpu(char*o){   // The name the processor gives itself
  u32 r[13]={0},a=0x80000000,b,c,d; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"=c"(c),"=d"(d)); if(a<0x80000004){ strcpy(o,"x86-64"); return; } for(u32 i=0;i<3;i++){ a=0x80000002+i; __asm__ volatile("cpuid":"+a"(a),"=b"(r[i*4+1]),"=c"(r[i*4+2]),"=d"(r[i*4+3])); r[i*4]=a; }
  int n=0; for(const char*s=(char*)r;*s;s++) if(*s!=' '||(n&&o[n-1]!=' ')) o[n++]=*s; while(n&&o[n-1]==' ') n--; o[n]=0; }
static int packages(void){ static char b[8192]; i64 f=open("/var/lib/dpkg/info",0200000,0),m; int n=0; if(f<0) return 0; while((m=getdents(f,b,sizeof b))>0) for(i64 q=0;q<m;){ struct dent*e=(void*)(b+q); q+=e->len; u64 l=strlen(e->name); n+=l>5&&!strcmp(e->name+l-5,".list"); } close(f); return n; }
int fetch_main(int c,char**v){
  if(c>1){ printf("usage: fetch    show the logo and a summary of this computer\n"); return strcmp(v[1],"--help")?1:0; }
  static char b[8192]; char x[128],y[160],u[6][65]; SC(63,u,0,0,0); snprintf(L[nl++],160,"\033[1;96mroot\033[0m@\033[1;96m%s\033[0m",u[1]); int w=5+strlen(u[1]); memset(L[nl],'-',w); L[nl++][w]=0;
  get("/dev/boot",b,sizeof b); char st[32]; field(b,"state",st,32); char*q=strchr(field(b,"this",x,64),' '); snprintf(y,160,"Lamella %s %s%s",q?q+1:"",u[4],!strcmp(st,"live")?" (from the CD)":""); line("System",y); snprintf(y,160,"Lamella (Linux %.*s compatible)",(int)(strchr(u[2],'-')?strchr(u[2],'-')-u[2]:strlen(u[2])),u[2]); line("Kernel",y);
  u64 s=now_ms()/1000; if(s>=86400) snprintf(y,160,"%llu d %llu h %llu min",s/86400,s/3600%24,s/60%60); else if(s>=3600) snprintf(y,160,"%llu h %llu min",s/3600,s/60%60); else snprintf(y,160,"%llu min %llu s",s/60,s%60); line("Uptime",y);
  int p=packages(); if(p){ snprintf(y,160,"%d (apt)",p); line("Packages",y); } line("Shell","sh");
  get("/dev/display",b,sizeof b); q=strchr(b,' '); if(q){ *q++=0; int text=!strcmp(b,"vga-text"); char*e=strchr(q,text?'\n':' '); if(e) *e=0; snprintf(y,160,"%s (%s)",q,b); line("Display",y); }
  cpu(y); line("CPU",y); get("/proc/meminfo",b,sizeof b); u64 all=atoi(field(b,"MemTotal",x,64)),fr=atoi(field(b,"MemFree",x,64)),ca=atoi(field(b,"Cached",x,64)); size(y,(all-fr-ca+512)/1024,(all+512)/1024); line("Memory",y);
  u64 d[15]; if(strcmp(st,"live")&&SC(137,"/",d,0,0)>=0){ size(y,(d[2]-d[3])/256,d[2]/256); line("Disk",y); }
  get("/dev/net",b,sizeof b); field(b,"ip",x,64); char cd[32]; field(b,"card",cd,32); if(strcmp(x,"0.0.0.0")&&*x){ snprintf(y,160,"%s (%s)",x,cd); line("Network",y); }
  if(nl<14){ L[nl++][0]=0; int o=0; for(int i=0;i<8;i++) o+=snprintf(L[nl]+o,160-o,"\033[3%dm\u2588\u2588",i); snprintf(L[nl]+o,160-o,"\033[0m"); nl++; }
  int top=nl>N/2?(nl-N/2)/2:0; printf("\n"); for(int i=0;i<MAX(nl,N/2);i++){ printf(" "); art(i<top?N:i-top); printf("%s\n",i<nl?L[i]:""); } printf("\n"); return 0; }
