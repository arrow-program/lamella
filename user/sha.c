// SHA-256. The constants are made from the square and cube roots of primes
#include "upd.h"
static u32 K[64],H0[8]; static u32 rr(u32 x,int n){ return x>>n|x<<(32-n); }
double root(double x,int n){ double g=x>1?x:1; for(int i=0;i<200;i++){ double p=1; for(int k=1;k<n;k++) p*=g; g=((n-1)*g+x/p)/n; } return g; }
static void block(u32*H,const u8*p){ u32 w[64],a[8]; for(int i=0;i<16;i++) w[i]=p[i*4]<<24|p[i*4+1]<<16|p[i*4+2]<<8|p[i*4+3]; for(int i=16;i<64;i++) w[i]=w[i-16]+(rr(w[i-15],7)^rr(w[i-15],18)^w[i-15]>>3)+w[i-7]+(rr(w[i-2],17)^rr(w[i-2],19)^w[i-2]>>10); memcpy(a,H,32); for(int i=0;i<64;i++){ u32 t=a[7]+(rr(a[4],6)^rr(a[4],11)^rr(a[4],25))+((a[4]&a[5])^(~a[4]&a[6]))+K[i]+w[i],u=(rr(a[0],2)^rr(a[0],13)^rr(a[0],22))+((a[0]&a[1])^(a[0]&a[2])^(a[1]&a[2])); for(int j=7;j;j--) a[j]=a[j-1]; a[4]+=t; a[0]=t+u; } for(int i=0;i<8;i++) H[i]+=a[i]; }
void sha_init(struct sha*s){ if(!K[0]) for(int i=0,p=2;i<64;p++){ int ok=1; for(int d=2;d*d<=p;d++) if(p%d==0) ok=0; if(!ok) continue; double c=root(p,3),q=root(p,2); if(i<8) H0[i]=(u32)((q-(u64)q)*4294967296.0); K[i++]=(u32)((c-(u64)c)*4294967296.0); } memcpy(s->h,H0,32); s->n=0; }
void sha_add(struct sha*s,const void*d,u64 n){ const u8*p=d; u32 k=s->n&63; s->n+=n; if(k){ u32 m=MIN(64-k,n); memcpy(s->b+k,p,m); p+=m; n-=m; if(k+m<64) return; block(s->h,s->b); } for(;n>=64;n-=64,p+=64) block(s->h,p); memcpy(s->b,p,n); }
void sha_end(struct sha*s,u8 o[32]){ u64 t=s->n*8; u8 z[72]={0x80}; sha_add(s,z,1+((119-(s->n&63))&63)); for(int i=0;i<8;i++) z[i]=t>>(56-i*8); sha_add(s,z,8); for(int i=0;i<32;i++) o[i]=s->h[i/4]>>(24-i%4*8); }
