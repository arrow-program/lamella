// The connecting side of TLS 1.3. Uses only one set: X25519 + ChaCha20-Poly1305 + SHA-256.
// Note: the certificate is not checked (we do not know if the other side is the real one). Update files are checked by the signature of their contents, so nothing fake gets in this way
#include "net.h"
#define RMAX (16384+256)
static int sendall(int f,const u8*p,u64 n){ while(n){ i64 r=sys6(44,f,(i64)p,n,0x4000,0,0); if(r<=0) return -1; p+=r; n-=r; } return 0; }
static int readall(int f,u8*p,u64 n){ for(u64 k=0;k<n;){ i64 r=read(f,p+k,n-k); if(r<=0) return k||r<0?-1:1; k+=r; } return 0; }   // 1=exactly at the end
static void setkey(struct tkey*k,const u8 sec[32]){ memcpy(k->sec,sec,32); hkdf_label(sec,"key",NULL,0,k->key,32); hkdf_label(sec,"iv",NULL,0,k->iv,12); k->seq=0; }
static void nonce(struct tkey*k,u8 o[12]){ memcpy(o,k->iv,12); for(int i=0;i<8;i++) o[11-i]^=k->seq>>i*8; k->seq++; }
static void hash_now(const struct sha*s,u8 o[32]){ struct sha t=*s; sha_end(&t,o); }
static int put_rec(struct tls*t,int type,const u8*p,u32 n){   // n up to 16384
  static u8 b[5+RMAX]; if(!t->on){ b[0]=type; b[1]=3; b[2]=type==22&&p[0]==1?1:3; b[3]=n>>8; b[4]=n; memcpy(b+5,p,n); return sendall(t->fd,b,5+n); } u32 z=n+17; b[0]=23; b[1]=b[2]=3; b[3]=z>>8; b[4]=z; memcpy(b+5,p,n); b[5+n]=type; u8 iv[12]; nonce(&t->tx,iv); aead_seal(t->tx.key,iv,b,5,b+5,n+1); return sendall(t->fd,b,5+z); }
// Reads one record. Returns its type (22=handshake 23=data 21=alert), 0=the other side closed, -1=error
static int get_rec(struct tls*t){
  for(;;){ u8 h[5]; int e=readall(t->fd,h,5); if(e) return e==1?0:-1; u32 n=h[3]<<8|h[4]; if(h[1]!=3||n>RMAX||!n||readall(t->fd,t->rec,n)) return -1; t->at=0; t->len=n; if(h[0]==20&&n==1) continue;   // Decoration for old devices
    if(!t->on) return h[0]; if(h[0]!=23||n<17) return -1; u8 iv[12]; nonce(&t->rx,iv); if(aead_open(t->rx.key,iv,h,5,t->rec,n)) return -1; n-=16; while(n&&!t->rec[n-1]) n--; if(!n||n>16385) return -1; t->len=n-1; return t->rec[n-1]; } }
#define HMAX 65536
static int hs_msg(struct tls*t,struct sha*tr,u32*len){   // Puts one handshake message at the start of t->hs
  for(;;){ if(t->hn>=4){ u32 n=4+(t->hs[1]<<16|t->hs[2]<<8|t->hs[3]); if(n>HMAX) return -1; if(t->hn>=n){ *len=n; return t->hs[0]; } } int k=get_rec(t); if(k!=22||!t->len||t->hn+t->len>HMAX) return -1; memcpy(t->hs+t->hn,t->rec,t->len); t->hn+=t->len; t->len=0; } }
static void hs_eat(struct tls*t,struct sha*tr,u32 n){ if(tr) sha_add(tr,t->hs,n); t->hn-=n; memmove(t->hs,t->hs+n,t->hn); }
static u8*w2(u8*p,u32 v){ p[0]=v>>8; p[1]=v; return p+2; }
static const char*handshake(struct tls*t,const char*host){
  u8 priv[32],pub[32],nine[32]={9},ran[64]; if(SC(318,priv,32,0,0)!=32||SC(318,ran,64,0,0)!=64) return "no random numbers"; x25519(pub,priv,nine); int hl=strlen(host); if(hl>255) return "the host name is too long";
  u8 m[700],*p=m+4; p=w2(p,0x303); memcpy(p,ran,32); p+=32; *p++=32; memcpy(p,ran+32,32); p+=32; p=w2(p,2); p=w2(p,0x1303); *p++=1; *p++=0; u8*ex=p; p+=2;
  p=w2(p,0); p=w2(p,hl+5); p=w2(p,hl+3); *p++=0; p=w2(p,hl); memcpy(p,host,hl); p+=hl; p=w2(p,43); p=w2(p,3); *p++=2; p=w2(p,0x304); p=w2(p,10); p=w2(p,4); p=w2(p,2); p=w2(p,29); static const u16 sg[]={0x403,0x503,0x804,0x805,0x806,0x401,0x501,0x807}; p=w2(p,13); p=w2(p,18); p=w2(p,16); for(int i=0;i<8;i++) p=w2(p,sg[i]);
  p=w2(p,16); p=w2(p,11); p=w2(p,9); *p++=8; memcpy(p,"http/1.1",8); p+=8; p=w2(p,51); p=w2(p,38); p=w2(p,36); p=w2(p,29); p=w2(p,32); memcpy(p,pub,32); p+=32; w2(ex,p-ex-2); u32 n=p-m; m[0]=1; m[1]=0; w2(m+2,n-4);
  struct sha tr; sha_init(&tr); sha_add(&tr,m,n); if(put_rec(t,22,m,n)) return "the connection was lost"; u32 l; if(hs_msg(t,&tr,&l)!=2) return "the server does not speak TLS 1.3";
  u8*h=t->hs,*e=h+l; const u8*key=NULL; int v13=0; if(l<4+2+32+1) return "bad answer"; u32 sl=h[38]; if(sl!=32||l<39+sl+5||memcmp(h+39,ran+32,32)) return "bad answer"; u8*q=h+39+sl; if((q[0]<<8|q[1])!=0x1303||q[2]) return "the server chose an unknown cipher"; q+=3; if(q+2+(q[0]<<8|q[1])!=e) return "bad answer"; for(q+=2;q+4<=e;){ u32 ty=q[0]<<8|q[1],z=q[2]<<8|q[3]; q+=4; if(q+z>e) return "bad answer"; if(ty==43&&z==2) v13=q[0]==3&&q[1]==4; if(ty==51&&z==36&&q[1]==29&&q[3]==32) key=q+4; q+=z; }
  if(!v13||!key) return "the server does not speak TLS 1.3"; u8 z0[32]={0},sh[32],eh[32],s1[32],s2[32],th[32],hs[32],cs[32],ss[32]; x25519(sh,priv,key); if(!ct_diff(sh,z0,32)) return "bad key"; hs_eat(t,&tr,l); if(t->hn) return "bad answer";
  struct sha es; sha_init(&es); sha_end(&es,eh); hmac(z0,32,z0,32,NULL,0,s1); hkdf_label(s1,"derived",eh,32,s2,32); hmac(s2,32,sh,32,NULL,0,hs); hash_now(&tr,th); hkdf_label(hs,"c hs traffic",th,32,cs,32); hkdf_label(hs,"s hs traffic",th,32,ss,32); setkey(&t->rx,ss); setkey(&t->tx,cs); t->on=1;
  static const u8 want[4]={8,11,15,20}; for(int i=0;i<4;i++){ int k=hs_msg(t,&tr,&l); if(k!=want[i]) return "the secure connection failed"; if(k==20){ u8 fk[32],vd[32]; hkdf_label(ss,"finished",NULL,0,fk,32); hash_now(&tr,th); hmac(fk,32,th,32,NULL,0,vd); if(l!=36||ct_diff(vd,t->hs+4,32)) return "the secure connection failed"; } hs_eat(t,&tr,l); } if(t->hn) return "bad answer";
  hkdf_label(hs,"derived",eh,32,s2,32); hmac(s2,32,z0,32,NULL,0,s1); hash_now(&tr,th); u8 ca[32],sa[32],fk[32]; hkdf_label(s1,"c ap traffic",th,32,ca,32); hkdf_label(s1,"s ap traffic",th,32,sa,32); hkdf_label(cs,"finished",NULL,0,fk,32); u8 f[36]={20,0,0,32}; hmac(fk,32,th,32,NULL,0,f+4); if(put_rec(t,22,f,36)) return "the connection was lost"; setkey(&t->rx,sa); setkey(&t->tx,ca); memset(priv,0,32); return NULL; }
const char*tls_open(struct tls*t,int fd,const char*host,int secure){ memset(t,0,sizeof*t); t->fd=fd; if(!secure) return NULL; t->rec=malloc(RMAX); t->hs=malloc(HMAX); if(!t->rec||!t->hs) return "out of memory"; return handshake(t,host); }
i64 tls_read(struct tls*t,void*b,u64 n){
  if(!t->on) return read(t->fd,b,n); while(t->at>=t->len){ if(t->eof) return 0; int k=get_rec(t); if(k==0||k<0) return -1; if(k==23) continue; if(k==21){ int c=t->len==2&&t->rec[1]==0; t->len=t->at=0; t->eof=1; if(!c) return -1; continue; } if(k!=22) return -1;   // It is an error if the line is cut without a word
    if(t->hn+t->len>HMAX) return -1; memcpy(t->hs+t->hn,t->rec,t->len); t->hn+=t->len; t->at=t->len=0; while(t->hn>=4){ u32 z=4+(t->hs[1]<<16|t->hs[2]<<8|t->hs[3]); if(z>HMAX) return -1; if(t->hn<z) break; int ty=t->hs[0],rq=z==5?t->hs[4]:2; hs_eat(t,NULL,z); if(ty==24){ u8 s[32]; if(rq>1||t->hn) return -1; hkdf_label(t->rx.sec,"traffic upd",NULL,0,s,32); setkey(&t->rx,s); if(rq){ u8 m[5]={24,0,0,1,0}; if(put_rec(t,22,m,5)) return -1; hkdf_label(t->tx.sec,"traffic upd",NULL,0,s,32); setkey(&t->tx,s); } } else if(ty!=4) return -1; } }   // 4=ticket for next time (not used) 24=key update
  u64 m=MIN(n,t->len-t->at); memcpy(b,t->rec+t->at,m); t->at+=m; return m; }
int tls_write(struct tls*t,const void*b,u64 n){ const u8*p=b; if(!t->on) return sendall(t->fd,p,n); while(n){ u32 m=MIN(n,16384); if(put_rec(t,23,p,m)) return -1; p+=m; n-=m; } return 0; }
void tls_close(struct tls*t){ if(t->on){ u8 a[2]={1,0}; put_rec(t,21,a,2); } if(t->fd>=0) close(t->fd); free(t->rec); free(t->hs); t->rec=t->hs=NULL; t->fd=-1; t->on=0; }
