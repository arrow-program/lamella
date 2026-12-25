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
static int bits(u32 v){ int n=0; for(;v;v&=v-1) n++; return n; }
int main(int n,char**v){
  int want=n>1?atoi(v[1]):1; all(hello,8); ok("threads",!wrong); ok("they ran on every core",bits(cores)==want); if(bits(cores)!=want) printf("     cores seen %x\n",cores);
  all(adder,N); ok("adding together",count==N*200000); all(churn,N); ok("memory that comes and goes",!wrong); wrong=0; sh=(u8*)sys(9,0,4096,3,0x22,-1,0); all(both,N); ok("rights that change while others read, and fork",!wrong); wrong=0; all(pingpong,2); ok("waking each other",1); ok("shared memory by number",shared());
  if(avx()){ all(ythread,N*2); ok("AVX registers across switches",!wrong); ok("AVX registers across a signal",ysignal()); } else printf("     no AVX here\n");
  printf("%d failures\n",bad); return bad!=0; }
