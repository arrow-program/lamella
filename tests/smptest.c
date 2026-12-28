// Runs inside the guest (tests/smp.py): threads on several cores that share memory, and the registers of AVX
#include "../user/ulib.h"
#define N 4
static int bad; static void ok(const char*n,int g){ bad+=!g; printf("%s %s\n",g?"ok  ":"NG  ",n); flush(); }
static volatile int go,left,wrong,count; static u8*volatile page[N]; static volatile u32 cores;
static i64 sys(i64 n,i64 a,i64 b,i64 c,i64 d,i64 e,i64 f){ return sys6(n,a,b,c,d,e,f); }
static void fwait(volatile int*p,int v){ sys(202,(i64)p,0,v,0,0,0); }
static void fwake(volatile int*p){ sys(202,(i64)p,1,1000,0,0,0); }
static void thread(void(*f)(i64),i64 arg){   // A thread with its own stack, without libc
  u64*s=(u64*)(sys(9,0,65536,3,0x22,-1,0)+65536-64); s[0]=(u64)f; s[1]=arg; register i64 r10 __asm__("r10")=0,r8 __asm__("r8")=0; i64 r;
  __asm__ volatile("syscall; test %%rax,%%rax; jnz 1f; pop %%rax; pop %%rcx; sub $40,%%rsp; call *%%rax; mov $60,%%eax; xor %%edi,%%edi; syscall; 1:":"=a"(r):"a"(56),"D"(0x10f00),"S"(s),"d"(0),"r"(r10),"r"(r8):"rcx","r11","memory"); if(r<0) wrong++; }
static void done(void){ if(!__atomic_sub_fetch(&left,1,__ATOMIC_SEQ_CST)) fwake(&left); }
static void all(void(*f)(i64),int n){ left=n; go=0; for(int i=0;i<n;i++) thread(f,i); go=1; fwake(&go); int v; while((v=left)) fwait(&left,v); }
static void hello(i64 k){ while(!go) fwait(&go,0); u32 c=0; for(u64 e=now_ms()+500;now_ms()<e;){ SC(309,&c,0,0,0); __atomic_or_fetch(&cores,1u<<c,__ATOMIC_SEQ_CST); for(volatile int j=0;j<2000;j++); } (void)k; done(); }
static void adder(i64 k){ for(int i=0;i<200000;i++) __atomic_add_fetch(&count,1,__ATOMIC_SEQ_CST); (void)k; done(); }
// Memory comes and goes while other threads use theirs. A core that still remembers an old address would write into a page that now belongs to somebody else
static void churn(i64 k){
  for(int i=0;i<4000;i++){ u64 n=4096*(1+(i&3)); u8*p=(u8*)sys(9,0,n,3,0x22,-1,0); for(u64 o=0;o<n;o+=512){ if(*(u64*)(p+o)) wrong++; *(u64*)(p+o)=(u64)k<<32|i; } for(u64 o=0;o<n;o+=512) if(*(u64*)(p+o)!=((u64)k<<32|i)) wrong++; sys(11,(i64)p,n,0,0,0,0); } done(); }
// One thread takes the right to write away, the others write: every write has to arrive or stop with a signal, never go to the wrong place
static u8*volatile sh; static volatile int stop; static void reader(i64 k){ u64 l=0; while(!stop){ u64 v=*(volatile u64*)sh; if(v<l) wrong++; l=v; } (void)k; done(); }
static void remap(i64 k){ for(u64 i=1;i<3000;i++){ *(volatile u64*)sh=i; sys(10,(i64)sh,4096,1,0,0,0); sys(10,(i64)sh,4096,3,0,0,0); if(!(i%100)){ i64 c=fork(); if(!c) exit_now(*(volatile u64*)sh==i?0:1); int st=0; if(waitpid(c,&st,0)<0||st) wrong++; } } stop=1; (void)k; done(); }
static void both(i64 k){ if(k) reader(k); else remap(k); }
static volatile int turn; static void pingpong(i64 k){ for(int i=0;i<5000;i++){ while(turn!=k) fwait(&turn,!k); turn=!k; fwake(&turn); } done(); }
// ---- AVX: the upper halves of the registers stay as they are, across switches, signals and fork ----
static int avx(void){ u32 a=1,b,c=0,d; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d)); if(!(c>>27&1)) return 0; u32 l; __asm__ volatile("xgetbv":"=a"(l),"=d"(d):"c"(0)); return (l&6)==6; }
static int ycheck(u64 v,int rounds){ u64 in[4]={v,v+1,v+2,v+3},out[4]; for(int i=0;i<rounds;i++){ __asm__ volatile("vmovdqu %1,%%ymm7; mov $20000,%%ecx; 1: dec %%ecx; jnz 1b; vmovdqu %%ymm7,%0; vzeroupper":"=m"(out):"m"(in):"ecx","xmm7"); if(memcmp(in,out,32)) return 0; } return 1; }
static void ythread(i64 k){ if(!ycheck(0x1111111111111111ULL*(k+1),3000)) wrong++; done(); }
static volatile int sig; static void on(int s){ (void)s; sig++; __asm__ volatile("vpxor %%ymm7,%%ymm7,%%ymm7; vpcmpeqd %%xmm7,%%xmm7,%%xmm7; vzeroupper":::"xmm7"); }
static int ysignal(void){ sigset(10,on); u64 in[4]={5,6,7,8},out[4]; i64 r; int me=getpid(); __asm__ volatile("vmovdqu %2,%%ymm7; mov $62,%%eax; syscall; vmovdqu %%ymm7,%1; vzeroupper":"=a"(r),"=m"(out):"m"(in),"D"(me),"S"(10):"rcx","r11","xmm7","memory"); return sig==1&&!r&&!memcmp(in,out,32); }
static int shared(void){   // shmget and so on
  int id=SC(29,0,8192,01600,0); if(id<0) return 0; u8*p=(u8*)SC(30,id,0,0,0); if((i64)p<0&&(i64)p>-4096) return 0; p[5000]=7; i64 c=fork(); if(!c){ u8*q=(u8*)SC(30,id,0,0,0); if(q[5000]!=7) exit_now(1); q[1]=9; exit_now(SC(67,q,0,0,0)?2:0); }
  int st=0; waitpid(c,&st,0); int g=!st&&p[1]==9&&!SC(31,id,0,0,0)&&p[1]==9; return g&&!SC(67,p,0,0,0)&&SC(30,id,0,0,0)<0&&SC(29,77,4096,0,0)==-2; }
// ---- Areas of memory: split, joined again, emptied, and counted ----
static char tx[20000]; static int text(const char*p){ int f=open(p,0,0),n=0,k; while((k=read(f,tx+n,19999-n))>0) n+=k; close(f); tx[n]=0; return n; }
static int areas(void){ int n=text("/proc/self/maps"),k=0; for(int i=0;i<n;i++) k+=tx[i]=='\n'; return k; }
static int pages(void){ text("/proc/self/statm"); char*p=tx; while(*p&&*p!=' ') p++; return atoi(p+1); }
static int dies(u8*p){ i64 c=fork(); if(!c){ *(volatile u8*)p=1; exit_now(0); } int st=0; waitpid(c,&st,0); return (st&127)==11; }
static void memory(void){
  enum { K=64 }; int r0=pages(); u8*m=(u8*)sys(9,0,K*4096,3,0x22,-1,0); int a0=areas(),g=1; for(int i=0;i<K;i++) *(u64*)(m+i*4096)=i+1; int r1=pages(); ok("used pages are counted",r1>=r0+K&&r1<r0+K+16);
  for(int i=8;i<40;i+=2) sys(28,(i64)(m+i*4096),4096,4,0,0,0); for(int i=0;i<K;i++) g&=*(u64*)(m+i*4096)==(i>=8&&i<40&&!(i&1)?0:(u64)i+1); ok("emptied pages are zero, the others stay",g); ok("emptying does not split the area",areas()==a0);
  for(int i=0;i<K;i+=2) sys(10,(i64)(m+i*4096),4096,1,0,0,0); int a1=areas(); ok("read only pages cannot be written",dies(m)&&!dies(m+4096)); for(int i=0;i<K;i+=2) sys(10,(i64)(m+i*4096),4096,3,0,0,0); ok("equal neighbours are joined again",a1>a0+K/2&&areas()==a0);
  g=1; for(int i=0;i<K;i++) *(u64*)(m+i*4096)=i+100; i64 c=fork(); if(!c){ for(int i=0;i<K;i++) if(*(u64*)(m+i*4096)!=(u64)i+100) exit_now(1); sys(35,(i64)(i64[2]){0,200000000},0,0,0,0,0); for(int i=0;i<K;i++) if(*(u64*)(m+i*4096)!=(u64)i+100) exit_now(2); exit_now(0); }
  sys(10,(i64)m,K*4096,1,0,0,0); sys(10,(i64)m,K*4096,3,0,0,0); for(int i=0;i<K;i++) *(u64*)(m+i*4096)=7; int st=0; waitpid(c,&st,0); ok("changed rights do not break the copy of a child",!st);
  sys(10,(i64)m,4096,0,0,0,0); ok("no rights at all",dies(m)); sys(11,(i64)m,K*4096,0,0,0,0); ok("given back pages are no longer counted",pages()<=r0+2);
  int f=open("/bin/kbox",0,0); i64 z=lseek(f,0,2); u8*p=(u8*)sys(9,0,z,3,2,f,0),b[4096]; g=1; p[5*4096+9]^=1; for(i64 o=0;o<z;o+=4096){ int n=pread(f,b,4096,o); for(int i=0;i<4096;i++) g&=p[o+i]==(i<n?b[i]^(o+i==5*4096+9):0); } ok("a file in memory is right to the last byte",g); sys(11,(i64)p,z,0,0,0,0); close(f); }
// ---- Waiting with poll and epoll: only those are woken who look at the thing, but those always ----
struct pfd { int fd; short ev,re; }; struct eev { u32 ev; u64 data; } __attribute__((packed)); static void usleep_(int ms){ i64 t[2]={0,ms*1000000LL}; SC(35,t,0,0,0); } static volatile int ready; static int pfds[40][2],evs[40],eps[40],ux_[2];
static i64 pollin(int fd,int ev,int ms){ struct pfd p={fd,ev,0}; return SC(7,&p,1,ms,0)==1; }
static void sleeper(i64 k){   // k<30: poll on a pipe, else an epoll inside an epoll on an eventfd
  __atomic_add_fetch(&ready,1,__ATOMIC_SEQ_CST); char c; u64 v; if(k<30){ if(!pollin(pfds[k][0],1,8000)||read(pfds[k][0],&c,1)!=1||c!=(char)k) wrong++; } else { struct eev e; if(SC(232,eps[k],&e,1,8000)!=1||SC(0,evs[k],&v,8,0)!=8||v!=(u64)k) wrong++; } done(); }
static void talk(i64 k){ char c; u64 v=1; if(k==0){ usleep_(50); if(SC(1,ux_[1],"x",1,0)!=1) wrong++; } else if(k==1){ if(!pollin(ux_[0],1,3000)||read(ux_[0],&c,1)!=1) wrong++; } else if(k==2){ usleep_(50); SC(1,evs[0],&v,8,0); } else { struct pfd p[2]={{pfds[0][0],1,0},{evs[0],1,0}}; if(SC(7,p,2,3000,0)!=1||!p[1].re) wrong++; } done(); }
static void drain(i64 k){ static char b[40000]; if(k){ usleep_(50); while(read(ux_[1],b,sizeof b)<30000); } else { u64 t=now_ms(); if(!pollin(ux_[0],4,3000)||now_ms()-t>2000) wrong++; } done(); }
static void hop(i64 k){ char c; for(int i=0;i<8000;i++){ if(k){ if(read(pfds[0][0],&c,1)!=1||SC(1,pfds[1][1],&c,1,0)!=1) wrong++; } else if(SC(1,pfds[0][1],"y",1,0)!=1||!pollin(pfds[1][0],1,3000)||read(pfds[1][0],&c,1)!=1) wrong++; } if(!k) stop=1; done(); }
static volatile int crowd; static int quit; static void idler(i64 k){ struct pfd p={quit,1,0}; (void)k; __atomic_add_fetch(&crowd,1,__ATOMIC_SEQ_CST); SC(7,&p,1,-1,0); __atomic_sub_fetch(&crowd,1,__ATOMIC_SEQ_CST); }
static void polling(void){
  wrong=ready=0; for(int k=0;k<40;k++){ SC(22,pfds[k],0,0,0); evs[k]=SC(290,0,0,0,0); if(k>=30){ int in=SC(291,0,0,0,0); eps[k]=SC(291,0,0,0,0); struct eev e={1,k}; SC(233,in,1,evs[k],&e); SC(233,eps[k],1,in,&e); } }
  left=41; for(int k=0;k<40;k++) thread(sleeper,k); while(ready<40) usleep_(5); usleep_(30); for(int k=39;k>=0;k--){ char c=k; u64 v=k; if(k<30) SC(1,pfds[k][1],&c,1,0); else SC(1,evs[k],&v,8,0); } u64 t=now_ms(); done(); int v; while((v=left)) fwait(&left,v); ok("40 sleepers, each woken by its own",!wrong&&now_ms()-t<3000);
  wrong=0; SC(53,1,1,0,ux_); all(talk,2); { u64 z; (void)z; } ok("poll on a socket",!wrong); wrong=0; left=2; thread(talk,2); thread(talk,3); while((v=left)) fwait(&left,v); ok("poll on two things, the second happens",!wrong);
  static char f[4096]; SC(72,ux_[0],4,04002,0); while(SC(1,ux_[0],f,4096,0)>0); wrong=0; all(drain,2); ok("poll until there is room again",!wrong);
  int q[2]; SC(22,q,0,0,0); quit=q[0]; wrong=0; u64 a=now_ms(); all(hop,2); a=now_ms()-a; crowd=0; for(int k=0;k<150;k++) thread(idler,k); while(crowd<150) usleep_(5); usleep_(50); u64 b=now_ms(); all(hop,2); b=now_ms()-b; SC(1,q[1],"q",1,0); for(int i=0;i<600&&crowd;i++) usleep_(5); ok("everybody who waits for the same is woken",!crowd); ok("passing a byte to and fro",!wrong);
  printf("     8000 times there and back: %lu ms, with 150 others waiting: %lu ms\n",a,b); }
static int bits(u32 v){ int n=0; for(;v;v&=v-1) n++; return n; }
int main(int n,char**v){
  int want=n>1?atoi(v[1]):1; all(hello,8); ok("threads",!wrong); ok("they ran on every core",bits(cores)==want); if(bits(cores)!=want) printf("     cores seen %x\n",cores);
  all(adder,N); ok("adding together",count==N*200000); all(churn,N); ok("memory that comes and goes",!wrong); wrong=0; sh=(u8*)sys(9,0,4096,3,0x22,-1,0); all(both,N); ok("rights that change while others read, and fork",!wrong); wrong=0; all(pingpong,2); ok("waking each other",1); ok("shared memory by number",shared());
  memory(); polling();
  if(avx()){ all(ythread,N*2); ok("AVX registers across switches",!wrong); ok("AVX registers across a signal",ysignal()); } else printf("     no AVX here\n");
  printf("%d failures\n",bad); return bad!=0; }
