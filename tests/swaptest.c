// Runs inside the guest (tests/swap.py): uses more memory than there is and looks whether everything is still right.  swaptest MB kind [threads]   kind: t like text, r random, m both, z the same byte
#include "../user/ulib.h"
static int bad; static void ok(const char*n,int g){ bad+=!g; printf("%s %s\n",g?"ok  ":"NG  ",n); flush(); }
static u8*A; static u32 *ver; static u64 N; static int kind; static volatile int left,wrong; static u64 ops;
static u64 mix(u64 x){ x^=x>>31; x*=0x9e3779b97f4a7c15ULL; x^=x>>29; x*=0xbf58476d1ce4e5b9ULL; return x^x>>32; }
static u64 val(u64 pg,u32 v,int i){ u64 s=mix(pg<<20^v); int k=kind=='m'?(pg&1?'r':'t'):kind; return k=='r'?mix(s+i):k=='z'?0x0101010101010101ULL*(s&255):i&3?(s^(u64)(i>>4)*0x100)&0xffff00ff00ffULL:mix(s+(i>>4))&0xffffffff; }
static void put(u64 pg,u32 v){ u64*q=(u64*)(A+pg*4096); ver[pg]=v; for(int i=0;i<512;i++) q[i]=val(pg,v,i); }
static int right(u64 pg){ u64*q=(u64*)(A+pg*4096); u32 v=ver[pg]; for(int i=0;i<512;i++) if(q[i]!=val(pg,v,i)) return 0; return 1; }
static int all_right(void){ for(u64 k=0;k<N;k++) if(!right(k)){ printf("     page %lu of %lu\n",k,N); return 0; } return 1; }
static i64 sys(i64 n,i64 a,i64 b,i64 c,i64 d,i64 e){ return sys6(n,a,b,c,d,e,0); }
static u64 mem(const char*w){ char b[2000]; int f=open("/proc/meminfo",0,0),n=read(f,b,1999); close(f); b[n>0?n:0]=0; char*p=strstr(b,w); if(!p) return 0; while(*p&&(*p<'0'||*p>'9')) p++; return atoi(p); }
static u64 away(void){ return mem("SwapTotal")-mem("SwapFree"); }
static void thread(void(*f)(i64),i64 arg){ u64*s=(u64*)(sys(9,0,65536,3,0x22,-1)+65536-64); s[0]=(u64)f; s[1]=arg; register i64 r10 __asm__("r10")=0,r8 __asm__("r8")=0; i64 r;
  __asm__ volatile("syscall; test %%rax,%%rax; jnz 1f; pop %%rax; pop %%rcx; sub $40,%%rsp; call *%%rax; mov $60,%%eax; xor %%edi,%%edi; syscall; 1:":"=a"(r):"a"(56),"D"(0x10f00),"S"(s),"d"(0),"r"(r10),"r"(r8):"rcx","r11","memory"); if(r<0) wrong++; }
static int T; static void worker(i64 k){ u64 x=mix(k+1); for(u64 i=0;i<ops;i++){ x=mix(x+i); u64 pg=x%(N/T)*T+k; if(!right(pg)) wrong++; if(x>>40&1) put(pg,ver[pg]+1); } if(!__atomic_sub_fetch(&left,1,__ATOMIC_SEQ_CST)) sys(202,(i64)&left,1,1000,0,0); }
// Memory full, and free only in single pages here and there: whatever needs a larger piece must still work
static int pieces(void){
  u64 z=mem("MemTotal")/4*11/10; u8*p=(u8*)sys(9,0,z*4096,3,0x22,-1); if((i64)p<0) return 1; for(u64 k=0;k<z;k++) *(u64*)(p+k*4096)=mix(k),*(u64*)(p+k*4096+2048)=mix(k+z); for(u64 k=0;k<z;k+=2) sys(28,(i64)(p+k*4096),4096,4,0,0);
  for(u64 k=1;k<z;k+=2) if(*(u64*)(p+k*4096)!=mix(k)) return 2;
  int f[40][2],bad_=0; for(int k=0;k<40;k++){ if(k&1?sys(53,1,1,0,(i64)f[k],0):pipe(f[k])) bad_|=4; } for(int k=0;k<40&&!bad_;k++){ u8 a[3000],b[3000]; for(int i=0;i<3000;i++) a[i]=i*7+k; if(write(f[k][1],a,3000)!=3000||read(f[k][0],b,3000)!=3000||memcmp(a,b,3000)) bad_|=8; }
  for(int r=0;r<20;r++){ i64 c=fork(); if(!c){ char*av[]={"true",0}; sys(59,(i64)"/bin/true",(i64)av,0,0,0); exit_now(9); } int st=1; if(c<0||waitpid(c,&st,0)<0||st) bad_|=16; } for(int k=0;k<40;k++) close(f[k][0]),close(f[k][1]);
  for(u64 k=1;k<z;k+=2) if(*(u64*)(p+k*4096)!=mix(k)||*(u64*)(p+k*4096+2048)!=mix(k+z)) return bad_|32; sys(11,(i64)p,z*4096,0,0,0); return bad_; }
int main(int n,char**v){
  if(n>1&&!strcmp(v[1],"pieces")){ int r=pieces(); ok("pipes, sockets and programs while memory is in pieces",!r); printf("     %x\n%d failures\n",r,bad); return bad; }
  if(n>1&&!strcmp(v[1],"eat")){ ok("too much at once is refused",sys(9,0,1LL<<40,3,0x22,-1)==-12); ok("but may be set aside",sys(9,0,1LL<<36,0,0x4022,-1)>0); for(u64 k=0;;){ u64*q=(u64*)sys(9,0,16<<20,3,0x22,-1); if((i64)q<0) return 1; for(int i=0;i<(16<<17);i++) q[i]=mix(k++); } }
  if(n<3) return 2; N=atoi(v[1])*256ULL; kind=v[2][0]; T=n>3?atoi(v[3]):1; u64 a0=away(),t0=now_ms(); A=(u8*)sys(9,0,N*4096,3,0x22,-1); ver=(u32*)sys(9,0,N*4,3,0x22,-1); if((i64)A<0||(i64)ver<0){ ok("get the memory",0); return 1; }
  for(u64 k=0;k<N;k++) put(k,1); u64 t1=now_ms(); u64 w=away(); printf("     %s MB written in %lu ms, %lu KB away, of that %lu KB pressed into %lu KB\n",v[1],t1-t0,w,mem("Zswapped:"),mem("Zswap:")); flush(); ok("something was put away",w>a0);
  ok("everything is right",all_right()); u64 t2=now_ms(); printf("     read again in %lu ms\n",t2-t1); flush();
  ops=N/T; left=T; for(int k=0;k<T;k++) thread(worker,k); int l; while((l=left)) sys(202,(i64)&left,0,l,0,0); ok("changing pages here and there, from every thread",!wrong&&all_right());
  // A child has the same pages, and changes to one side are not seen on the other
  i64 c=fork(); if(!c){ for(u64 k=0;k<N;k+=7) if(!right(k)) exit_now(1); for(u64 k=0;k<N/8;k++) put(k,1000); for(u64 k=0;k<N/8;k++) if(!right(k)) exit_now(2); exit_now(0); } for(u64 k=N/8;k<N/4;k++) put(k,2000); int st=0; waitpid(c,&st,0); ok("a child sees the same and changes its own",c>0&&!st); if(st) printf("     status %x\n",st); ok("and not the ones of the parent",all_right());
  sys(10,(i64)A,N*4096,1,0,0); u64 k; for(k=0;k<N;k+=3) if(!right(k)) break; ok("read only",k>=N); sys(10,(i64)A,N*4096,0,0,0); sys(10,(i64)A,N*4096,3,0,0); for(k=0;k<N;k+=5) put(k,ver[k]+1); ok("no rights and back",all_right());
  sys(28,(i64)A,N/2*4096,4,0,0); for(k=0;k<N/2;k++) if(*(u64*)(A+k*4096)||*(u64*)(A+k*4096+4088)) break; ok("given back pages are empty",k==N/2); for(;k<N;k++) if(!right(k)) break; ok("the others are not",k==N);
  { int f=open("/tmp/sw",O_WR|O_CREAT|O_TRUNC,0600); u64 z=MIN(N/2,2048)*4096; i64 r=sys(1,f,(i64)(A+N/2*4096),z,0,0); close(f); f=open("/tmp/sw",0,0); sys(28,(i64)(A+N/2*4096),z,4,0,0); i64 g=0,q; while((q=read(f,A+N/2*4096+g,z-g))>0) g+=q; close(f); sys(87,(i64)"/tmp/sw",0,0,0,0); for(k=N/2;k<N/2+z/4096;k++) if(!right(k)) break; if(k!=N/2+z/4096||r!=(i64)z||g!=(i64)z) printf("     wrote %ld read %ld of %lu, right up to %lu\n",r,g,z,k-N/2); (void)0; ok("written to a file and read back",r==(i64)z&&g==(i64)z&&k==N/2+z/4096); }
  { u64 z=MIN(N/4,1024); u8*p=(u8*)sys(25,(i64)(A+(N-z)*4096),z*4096,z*2*4096,1,0); for(k=0;k<z;k++){ u64*q=(u64*)(p+k*4096); int i=0; for(;i<512;i++) if(q[i]!=val(N-z+k,ver[N-z+k],i)) break; if(i<512) break; } ok("moved to a larger place",(i64)p>0&&k==z); sys(11,(i64)p,z*2*4096,0,0,0); }
  sys(11,(i64)A,N*4096,0,0,0); sys(11,(i64)ver,N*4,0,0,0); w=away(); ok("nothing is left behind",w<a0+1500); printf("     %lu KB away at the end, all in %lu ms\n%d failures\n",w,now_ms()-t0,bad); return bad!=0; }
