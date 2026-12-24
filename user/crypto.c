// Cryptography: SHA-512, HMAC / HKDF (SHA-256), ChaCha20-Poly1305, X25519, checking Ed25519 signatures. Tests are in tests/crypto.py
#include "net.h"
typedef unsigned __int128 u128;
static u64 l8(const u8*p){ u64 v=0; for(int i=7;i>=0;i--) v=v<<8|p[i]; return v; } static u32 l4(const u8*p){ return p[0]|p[1]<<8|p[2]<<16|(u32)p[3]<<24; } static void s4(u8*p,u32 v){ for(int i=0;i<4;i++) p[i]=v>>i*8; } static void s8(u8*p,u64 v){ s4(p,v); s4(p+4,v>>32); }
int ct_diff(const void*a,const void*b,u64 n){ const u8*x=a,*y=b; u8 d=0; while(n--) d|=*x++^*y++; return d; }   // Comparison that does not reveal the contents by the time it takes

// ---- SHA-512 (only for short input) ----
static const u64 K5[80]={
  0x428a2f98d728ae22,0x7137449123ef65cd,0xb5c0fbcfec4d3b2f,0xe9b5dba58189dbbc,
  0x3956c25bf348b538,0x59f111f1b605d019,0x923f82a4af194f9b,0xab1c5ed5da6d8118,
  0xd807aa98a3030242,0x12835b0145706fbe,0x243185be4ee4b28c,0x550c7dc3d5ffb4e2,
  0x72be5d74f27b896f,0x80deb1fe3b1696b1,0x9bdc06a725c71235,0xc19bf174cf692694,
  0xe49b69c19ef14ad2,0xefbe4786384f25e3,0x0fc19dc68b8cd5b5,0x240ca1cc77ac9c65,
  0x2de92c6f592b0275,0x4a7484aa6ea6e483,0x5cb0a9dcbd41fbd4,0x76f988da831153b5,
  0x983e5152ee66dfab,0xa831c66d2db43210,0xb00327c898fb213f,0xbf597fc7beef0ee4,
  0xc6e00bf33da88fc2,0xd5a79147930aa725,0x06ca6351e003826f,0x142929670a0e6e70,
  0x27b70a8546d22ffc,0x2e1b21385c26c926,0x4d2c6dfc5ac42aed,0x53380d139d95b3df,
  0x650a73548baf63de,0x766a0abb3c77b2a8,0x81c2c92e47edaee6,0x92722c851482353b,
  0xa2bfe8a14cf10364,0xa81a664bbc423001,0xc24b8b70d0f89791,0xc76c51a30654be30,
  0xd192e819d6ef5218,0xd69906245565a910,0xf40e35855771202a,0x106aa07032bbd1b8,
  0x19a4c116b8d2d0c8,0x1e376c085141ab53,0x2748774cdf8eeb99,0x34b0bcb5e19b48a8,
  0x391c0cb3c5c95a63,0x4ed8aa4ae3418acb,0x5b9cca4f7763e373,0x682e6ff3d6b2b8a3,
  0x748f82ee5defb2fc,0x78a5636f43172f60,0x84c87814a1f0ab72,0x8cc702081a6439ec,
  0x90befffa23631e28,0xa4506cebde82bde9,0xbef9a3f7b2c67915,0xc67178f2e372532b,
  0xca273eceea26619c,0xd186b8c721c0c207,0xeada7dd6cde0eb1e,0xf57d4f7fee6ed178,
  0x06f067aa72176fba,0x0a637dc5a2c898a6,0x113f9804bef90dae,0x1b710b35131c471b,
  0x28db77f523047d84,0x32caab7b40c72493,0x3c9ebe0a15c9bebc,0x431d67c49c100d4c,
  0x4cc5d4becb3e42b6,0x597f299cfc657e2a,0x5fcb6fab3ad6faec,0x6c44198c4a475817}, H5[8]={
  0x6a09e667f3bcc908,0xbb67ae8584caa73b,0x3c6ef372fe94f82b,0xa54ff53a5f1d36f1,
  0x510e527fade682d1,0x9b05688c2b3e6c1f,0x1f83d9abfb41bd6b,0x5be0cd19137e2179};
static u64 rr(u64 x,int n){ return x>>n|x<<(64-n); }
void sha512(const u8*a,u64 an,const u8*b,u64 bn,const u8*c,u64 cn,u8 o[64]){   // a, b and c joined together
  u64 h[8],n=an+bn+cn,k=0; memcpy(h,H5,64); for(u64 end=(n+17+127)/128*128;k<end;){ u64 w[80]; for(int i=0;i<16;i++){ u64 v=0; for(int j=0;j<8;j++,k++) v=v<<8|(k<an?a[k]:k<an+bn?b[k-an]:k<n?c[k-an-bn]:k==n?0x80:k>=end-8?(u8)(n*8>>(end-1-k)*8):0); w[i]=v; }
    for(int i=16;i<80;i++) w[i]=w[i-16]+(rr(w[i-15],1)^rr(w[i-15],8)^w[i-15]>>7)+w[i-7]+(rr(w[i-2],19)^rr(w[i-2],61)^w[i-2]>>6); u64 s[8]; memcpy(s,h,64); for(int i=0;i<80;i++){ u64 t=s[7]+(rr(s[4],14)^rr(s[4],18)^rr(s[4],41))+((s[4]&s[5])^(~s[4]&s[6]))+K5[i]+w[i],u=(rr(s[0],28)^rr(s[0],34)^rr(s[0],39))+((s[0]&s[1])^(s[0]&s[2])^(s[1]&s[2])); for(int j=7;j;j--) s[j]=s[j-1]; s[4]+=t; s[0]=t+u; } for(int i=0;i<8;i++) h[i]+=s[i]; }
  for(int i=0;i<64;i++) o[i]=h[i/8]>>(56-i%8*8); }

// ---- HMAC-SHA256 / HKDF ----
void hmac(const u8*k,u64 kn,const u8*a,u64 an,const u8*b,u64 bn,u8 o[32]){ u8 p[64]={0}; struct sha s; if(kn>64){ sha_init(&s); sha_add(&s,k,kn); sha_end(&s,p); } else memcpy(p,k,kn); for(int i=0;i<64;i++) p[i]^=0x36; sha_init(&s); sha_add(&s,p,64); sha_add(&s,a,an); sha_add(&s,b,bn); u8 t[32]; sha_end(&s,t); for(int i=0;i<64;i++) p[i]^=0x36^0x5c; sha_init(&s); sha_add(&s,p,64); sha_add(&s,t,32); sha_end(&s,o); }
void hkdf_label(const u8 sec[32],const char*label,const u8*ctx,u64 cn,u8*o,u64 n){ u8 i[128]; int l=strlen(label),k=0; i[k++]=n>>8; i[k++]=n; i[k++]=6+l; memcpy(i+k,"tls13 ",6); memcpy(i+k+6,label,l); k+=6+l; i[k++]=cn; memcpy(i+k,ctx,cn); k+=cn; i[k++]=1; u8 t[32]; hmac(sec,32,i,k,NULL,0,t); memcpy(o,t,n); }   // n up to 32

// ---- ChaCha20-Poly1305 ----
static u32 rl(u32 x,int n){ return x<<n|x>>(32-n); }
static void chacha(const u8 key[32],const u8 nonce[12],u32 ctr,u8*p,u64 n){   // Writes over p
  u32 s[16]={0x61707865,0x3320646e,0x79622d32,0x6b206574}; for(int i=0;i<8;i++) s[4+i]=l4(key+i*4); for(int i=0;i<3;i++) s[13+i]=l4(nonce+i*4);
#define QR(a,b,c,d) x[a]+=x[b]; x[d]=rl(x[d]^x[a],16); x[c]+=x[d]; x[b]=rl(x[b]^x[c],12); x[a]+=x[b]; x[d]=rl(x[d]^x[a],8); x[c]+=x[d]; x[b]=rl(x[b]^x[c],7);
  for(;n;ctr++){ u32 x[16]; s[12]=ctr; memcpy(x,s,64); for(int i=0;i<10;i++){ QR(0,4,8,12) QR(1,5,9,13) QR(2,6,10,14) QR(3,7,11,15) QR(0,5,10,15) QR(1,6,11,12) QR(2,7,8,13) QR(3,4,9,14) } u8 k[64]; for(int i=0;i<16;i++) s4(k+i*4,x[i]+s[i]); u64 m=MIN(n,64); for(u64 i=0;i<m;i++) p[i]^=k[i]; p+=m; n-=m; } }
struct poly { u64 r[3],h[3],s1,s2; u8 pad[16]; };   // Computed in parts of 44 + 44 + 42 bits
#define M44 0xfffffffffffULL
#define M42 0x3ffffffffffULL
static void pblock(struct poly*p,const u8*b,u64 hi){ u64 a=l8(b),c=l8(b+8); u64 h0=p->h[0]+(a&M44),h1=p->h[1]+((a>>44|c<<20)&M44),h2=p->h[2]+((c>>24)&M42)+(hi<<40); u64*r=p->r;
  u128 d0=(u128)h0*r[0]+(u128)h1*p->s2+(u128)h2*p->s1,d1=(u128)h0*r[1]+(u128)h1*r[0]+(u128)h2*p->s2,d2=(u128)h0*r[2]+(u128)h1*r[1]+(u128)h2*r[0]; h0=(u64)d0&M44; d1+=d0>>44; h1=(u64)d1&M44; d2+=d1>>44; h2=(u64)d2&M42; h0+=(u64)(d2>>42)*5; h1+=h0>>44; p->h[0]=h0&M44; p->h[1]=h1; p->h[2]=h2; }
static void padd(struct poly*p,const u8*b,u64 n){ for(;n>=16;n-=16,b+=16) pblock(p,b,1); if(n){ u8 t[16]={0}; memcpy(t,b,n); pblock(p,t,1); } }   // The end is filled with 0 (rule of the AEAD)
static void tag(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,const u8*c,u64 cn,u8 o[16]){
  u8 k[32]={0}; chacha(key,nonce,0,k,32); struct poly p={0}; u64 a=l8(k)&0x0ffffffc0fffffffULL,b=l8(k+8)&0x0ffffffc0ffffffcULL; p.r[0]=a&M44; p.r[1]=(a>>44|b<<20)&M44; p.r[2]=b>>24; p.s1=p.r[1]*20; p.s2=p.r[2]*20;
  padd(&p,aad,an); padd(&p,c,cn); u8 l[16]; s8(l,an); s8(l+8,cn); padd(&p,l,16); u64 h0=p.h[0],h1=p.h[1],h2=p.h[2],x; for(int i=0;i<2;i++){ h1+=h0>>44; h0&=M44; h2+=h1>>44; h1&=M44; x=h2>>42; h2&=M42; h0+=x*5; } h1+=h0>>44; h0&=M44; h2+=h1>>44; h1&=M44;
  u64 g0=h0+5,g1=h1+(g0>>44),g2; g0&=M44; g2=h2+(g1>>44)-(1ULL<<42); g1&=M44; u64 m=(g2>>63)-1; h0=(h0&~m)|(g0&m); h1=(h1&~m)|(g1&m); h2=(h2&~m)|(g2&m&M42);
  u64 lo=h0|h1<<44,hi=h1>>20|h2<<24; u128 t=(u128)lo+l8(k+16); s8(o,(u64)t); s8(o+8,hi+l8(k+24)+(u64)(t>>64)); }
void aead_seal(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,u8*p,u64 n){ chacha(key,nonce,1,p,n); tag(key,nonce,aad,an,p,n,p+n); }
int aead_open(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,u8*p,u64 n){ u8 t[16]; if(n<16) return -1; tag(key,nonce,aad,an,p,n-16,t); if(ct_diff(t,p+n-16,16)) return -1; chacha(key,nonce,1,p,n-16); return 0; }

// ---- Numbers modulo 2^255-19. 51 bits x 5 ----
typedef u64 fe[5];
#define M51 0x7ffffffffffffULL
static void carry(fe o){ for(int k=0;k<2;k++){ u64 c=0; for(int i=0;i<5;i++){ o[i]+=c; c=o[i]>>51; o[i]&=M51; } o[0]+=c*19; } }
static void fadd(fe o,const fe a,const fe b){ for(int i=0;i<5;i++) o[i]=a[i]+b[i]; carry(o); }
static void fsub(fe o,const fe a,const fe b){ for(int i=0;i<5;i++) o[i]=a[i]+(i?0x1ffffffffffffcULL:0x1fffffffffffb4ULL)-b[i]; carry(o); }
static void fmul(fe o,const fe a,const fe b){ u128 t[5]; for(int i=0;i<5;i++){ t[i]=0; for(int j=0;j<5;j++) t[i]+=(u128)a[j]*(j>i?b[i-j+5]*19:b[i-j]); } u128 c=0; for(int i=0;i<5;i++){ t[i]+=c; o[i]=(u64)t[i]&M51; c=t[i]>>51; } o[0]+=(u64)c*19; o[1]+=o[0]>>51; o[0]&=M51; }
static void fset(fe o,u64 v){ memset(o,0,40); o[0]=v; }
static void fget(fe o,const u8 b[32]){ o[0]=l8(b)&M51; o[1]=l8(b+6)>>3&M51; o[2]=l8(b+12)>>6&M51; o[3]=l8(b+19)>>1&M51; o[4]=l8(b+24)>>12&M51; }
static void fput(u8 b[32],const fe a){ fe t; memcpy(t,a,40); carry(t); u64 q=(t[0]+19)>>51; for(int i=1;i<5;i++) q=(t[i]+q)>>51; t[0]+=19*q; u64 c=0; for(int i=0;i<5;i++){ t[i]+=c; c=t[i]>>51; t[i]&=M51; } s8(b,t[0]|t[1]<<51); s8(b+8,t[1]>>13|t[2]<<38); s8(b+16,t[2]>>26|t[3]<<25); s8(b+24,t[3]>>39|t[4]<<12); }
static void fpow(fe o,const fe a,int lo,int top){ fe r,x; fset(r,1); memcpy(x,a,40); for(int i=top;i>=0;i--){ fmul(r,r,r); if(i>7||(lo>>i&1)) fmul(r,r,x); } memcpy(o,r,40); }   // All upper bits of the exponent are 1, the low 8 bits are lo
static void finv(fe o,const fe a){ fpow(o,a,0xeb,254); }   // p-2
static int feq(const fe a,const fe b){ u8 x[32],y[32]; fput(x,a); fput(y,b); return !ct_diff(x,y,32); }

void x25519(u8 o[32],const u8 k[32],const u8 u[32]){
  u8 e[32]; memcpy(e,k,32); e[0]&=248; e[31]=(e[31]&127)|64; fe x1,x2,z2,x3,z3,a,b,c,d,t,s; fget(x1,u); fset(x2,1); fset(z2,0); memcpy(x3,x1,40); fset(z3,1); u64 sw=0;
#define SWAP(p,q) for(int i=0;i<5;i++){ u64 v=(0-sw)&(p[i]^q[i]); p[i]^=v; q[i]^=v; }
  for(int i=254;i>=0;i--){ u64 bit=e[i/8]>>(i%8)&1; sw^=bit; SWAP(x2,x3) SWAP(z2,z3) sw=bit; fadd(a,x2,z2); fsub(b,x2,z2); fadd(c,x3,z3); fsub(d,x3,z3); fmul(d,d,a); fmul(c,c,b); fmul(a,a,a); fmul(b,b,b); fadd(t,d,c); fmul(x3,t,t); fsub(t,d,c); fmul(t,t,t); fmul(z3,t,x1); fmul(x2,a,b); fsub(s,a,b); fset(t,121665); fmul(t,t,s); fadd(t,t,a); fmul(z2,s,t); }
  SWAP(x2,x3) SWAP(z2,z3) finv(z2,z2); fmul(x2,x2,z2); fput(o,x2); }

// ---- Checking Ed25519 signatures (only public values, so timing does not matter) ----
struct pt { fe x,y,z,t; }; static fe D2,RM1; static struct pt BP; static int edok;
static void pa(struct pt*o,const struct pt*p,const struct pt*q){ fe a,b,c,d,e,f,g,h,t; fsub(a,p->y,p->x); fsub(t,q->y,q->x); fmul(a,a,t); fadd(b,p->y,p->x); fadd(t,q->y,q->x); fmul(b,b,t); fmul(c,p->t,q->t); fmul(c,c,D2); fmul(d,p->z,q->z); fadd(d,d,d); fsub(e,b,a); fsub(f,d,c); fadd(g,d,c); fadd(h,b,a); fmul(o->x,e,f); fmul(o->y,g,h); fmul(o->t,e,h); fmul(o->z,f,g); }
static void pmul(struct pt*o,const struct pt*p,const u8 k[32]){ struct pt r; memset(&r,0,sizeof r); r.y[0]=r.z[0]=1; for(int i=255;i>=0;i--){ pa(&r,&r,&r); if(k[i/8]>>(i%8)&1) pa(&r,&r,p); } *o=r; }
static int unpack(struct pt*o,const u8 b[32]){ fe y2,u,v,t,x,one; fset(one,1); fget(o->y,b); u8 c[32]; fput(c,o->y); c[31]|=b[31]&128; if(memcmp(c,b,32)) return -1; fset(o->z,1); fmul(y2,o->y,o->y); fsub(u,y2,one); fe d; fset(d,0); fset(t,2); finv(t,t); fmul(d,D2,t); fmul(v,d,y2); fadd(v,v,one);
  fmul(t,v,v); fmul(t,t,v); fmul(x,t,u); fmul(t,t,t); fmul(t,t,v); fmul(t,t,u); fpow(t,t,0xfd,251); fmul(x,x,t); fmul(t,x,x); fmul(t,t,v); if(!feq(t,u)){ fe z; fset(z,0); fsub(z,z,u); if(!feq(t,z)) return -1; fmul(x,x,RM1); } u8 e[32]; fput(e,x); int zero=1; for(int i=0;i<32;i++) zero&=!e[i]; if(zero&&(b[31]&128)) return -1;
  if((e[0]&1)!=b[31]>>7){ fset(t,0); fsub(x,t,x); } memcpy(o->x,x,40); fmul(o->t,o->x,o->y); return 0; }
static const u64 L[4]={0x5812631a5cf5d3edULL,0x14def9dea2f79cd6ULL,0,0x1000000000000000ULL};
static int geL(const u64*a){ for(int i=3;i>=0;i--) if(a[i]!=L[i]) return a[i]>L[i]; return 1; }
int ed25519_ok(const u8 sig[64],const u8*m,u64 n,const u8 pub[32]){   // 1=right
  if(!edok){ fe t; fset(t,121666); finv(t,t); fset(D2,121665); fmul(D2,D2,t); fset(t,0); fsub(D2,t,D2); fadd(D2,D2,D2); fset(t,2); fpow(RM1,t,0xfb,252); u8 b[32]; memset(b,0x66,32); b[0]=0x58; if(unpack(&BP,b)) return 0; edok=1; }
  u64 s[4]; for(int i=0;i<4;i++) s[i]=l8(sig+32+i*8); if(geL(s)) return 0; struct pt a,x,y; if(unpack(&a,pub)) return 0; fe z; fset(z,0); fsub(a.x,z,a.x); fsub(a.t,z,a.t);
  u8 h[64],k[32]; sha512(sig,32,pub,32,m,n,h); u64 r[4]={0}; for(int i=511;i>=0;i--){ for(int j=3;j>=0;j--) r[j]=r[j]<<1|(j?r[j-1]>>63:(u64)(h[i/8]>>(i%8)&1)); if(geL(r)){ u64 br=0; for(int j=0;j<4;j++){ u128 v=(u128)r[j]-L[j]-br; r[j]=(u64)v; br=(u64)(v>>64)&1; } } } for(int i=0;i<4;i++) s8(k+i*8,r[i]);
  pmul(&x,&BP,sig+32); pmul(&y,&a,k); pa(&x,&x,&y); finv(z,x.z); fmul(x.x,x.x,z); fmul(x.y,x.y,z); u8 o[32],e[32]; fput(o,x.y); fput(e,x.x); o[31]|=(e[0]&1)<<7; return !memcmp(o,sig,32); }
