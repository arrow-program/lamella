// Random numbers: ChaCha20. The seed comes from the random instruction of the CPU (if any) and small variations in the timing of interrupts. The key is remade after every use, so earlier values cannot be worked out later
#include "k.h"
static u32 key[8]; static u64 pool[4]; static int pi;
static u32 rl(u32 x,int n){ return x<<n|x>>(32-n); }
void rand_mix(u64 v){ pi=(pi+1)&3; pool[pi]=(pool[pi]<<7|pool[pi]>>57)^v^rdtsc()*0x9e3779b97f4a7c15ULL; }
static void block_(const u32*key,u32*o,u32 ctr,u64 num){ u32 s[16]={0x61707865,0x3320646e,0x79622d32,0x6b206574},x[16]; memcpy(s+4,key,32); s[12]=ctr; s[13]=num; s[14]=num>>32; s[15]=0; memcpy(x,s,64);
#define QR(a,b,c,d) x[a]+=x[b]; x[d]=rl(x[d]^x[a],16); x[c]+=x[d]; x[b]=rl(x[b]^x[c],12); x[a]+=x[b]; x[d]=rl(x[d]^x[a],8); x[c]+=x[d]; x[b]=rl(x[b]^x[c],7);
  for(int i=0;i<10;i++){ QR(0,4,8,12) QR(1,5,9,13) QR(2,6,10,14) QR(3,7,11,15) QR(0,5,10,15) QR(1,6,11,12) QR(2,7,8,13) QR(3,4,9,14) } for(int i=0;i<16;i++) o[i]=x[i]+s[i]; }
static void block(u32*o,u32 ctr){ block_(key,o,ctr,0); }
void chacha(const u32*k,u64 num,void*p,u64 n){ u64*q=p,b[8]; for(u32 c=0;n>=64;c++,n-=64,q+=8){ block_(k,(u32*)b,c,num); for(int i=0;i<8;i++) q[i]^=b[i]; } }   // Encrypts, and the second time decrypts. num must be different every time
static int hw(u64*v){ static int has=-1; if(has<0){ u32 a=1,b,c=0,d; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d)); has=c>>30&1; } if(!has) return 0; u8 ok; for(int i=0;i<10;i++){ __asm__ volatile("rdrand %0; setc %1":"=r"(*v),"=qm"(ok)::"cc"); if(ok) return 1; } return 0; }
void krand(void*p,u64 n){
  u8*o=p; u32 b[16]; u64 h; for(int i=0;i<4;i++){ if(hw(&h)) rand_mix(h); rand_mix(now_ns()); } for(int i=0;i<4;i++) key[i*2]^=(u32)pool[i],key[i*2+1]^=pool[i]>>32;
  block(b,0); memcpy(key,b,32); for(u32 c=1;n;c++){ block(b,c); u64 m=MIN(n,64); memcpy(o,b,m); o+=m; n-=m; } block(b,0); memcpy(key,b,32); memset(b,0,64); }
