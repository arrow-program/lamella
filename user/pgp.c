// Checks the signature of a Debian list (InRelease). The keys are in /etc/apt/debian.keys (made by tools/debkeys.py)
// Uses only RSA (PKCS#1 v1.5), Ed25519 and SHA-256
#include "net.h"
typedef unsigned __int128 u128;
enum { ML=64 };   // Up to 4096 bits
static int ge(const u64*a,const u64*b,int k){ while(k--) if(a[k]!=b[k]) return a[k]>b[k]; return 1; }
static void sub(u64*a,const u64*b,int k){ u64 c=0; for(int i=0;i<k;i++){ u128 v=(u128)a[i]-b[i]-c; a[i]=(u64)v; c=(u64)(v>>64)&1; } }
static void mont(u64*o,const u64*a,const u64*b,const u64*n,u64 n0,int k){   // a*b/2^(64k) mod n
  u64 t[ML+2]={0}; for(int i=0;i<k;i++){ u64 c=0; for(int j=0;j<k;j++){ u128 v=(u128)a[j]*b[i]+t[j]+c; t[j]=(u64)v; c=v>>64; } u128 v=(u128)t[k]+c; t[k]=(u64)v; t[k+1]=v>>64;
    u64 m=t[0]*n0; v=(u128)m*n[0]+t[0]; c=v>>64; for(int j=1;j<k;j++){ v=(u128)m*n[j]+t[j]+c; t[j-1]=(u64)v; c=v>>64; } v=(u128)t[k]+c; t[k-1]=(u64)v; t[k]=t[k+1]+(u64)(v>>64); }
  if(t[k]||ge(t,n,k)) sub(t,n,k); memcpy(o,t,k*8); }
static void load(u64*o,const u8*p,int n){ memset(o,0,ML*8); for(int i=0;i<n;i++) o[i/8]|=(u64)p[n-1-i]<<i%8*8; }
int rsa_ok(const u8*mod,int mn,const u8*sig,int sn,const u8 hash[32]){   // The public exponent is 65537. 1=right
  static const u8 der[19]={0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20}; u64 n[ML],s[ML],r[ML]={0},x[ML]; if(mn>ML*8||(mn&7)||mn<256||sn>mn||!(mod[0]&0x80)||!(mod[mn-1]&1)) return 0; int k=mn/8; load(n,mod,mn); load(s,sig,sn); if(ge(s,n,k)) return 0;
  u64 n0=1; for(int i=0;i<6;i++) n0*=2-n[0]*n0; n0=0-n0; r[0]=1; for(int i=0;i<128*k;i++){ u64 c=r[k-1]>>63; for(int j=k-1;j;j--) r[j]=r[j]<<1|r[j-1]>>63; r[0]<<=1; if(c||ge(r,n,k)) sub(r,n,k); }   // 2^(128k) mod n
  mont(s,s,r,n,n0,k); memcpy(x,s,k*8); for(int i=0;i<16;i++) mont(x,x,x,n,n0,k); mont(x,x,s,n,n0,k); u64 one[ML]={1}; mont(x,x,one,n,n0,k);
  u8 e[ML*8]; for(int i=0;i<mn;i++) e[mn-1-i]=x[i/8]>>i%8*8; if(e[0]||e[1]!=1) return 0; int p=2; while(p<mn-52&&e[p]==0xff) p++; return p==mn-52&&!e[p]&&!memcmp(e+p+1,der,19)&&!memcmp(e+p+20,hash,32); }

static int b64(const char*p,const char*e,u8*o,int max){ int n=0,k=0; u32 v=0; for(;p<e;p++){ int c=*p,d; if(c>='A'&&c<='Z') d=c-'A'; else if(c>='a'&&c<='z') d=c-'a'+26; else if(c>='0'&&c<='9') d=c-'0'+52; else if(c=='+') d=62; else if(c=='/') d=63; else if(c=='\n'||c=='\r') continue; else break; v=v<<6|d; if(++k==4){ if(n+3>max) return -1; o[n++]=v>>16; o[n++]=v>>8; o[n++]=v; k=0; v=0; } } if(k==1) return -1; if(k>1&&n<max) o[n++]=v>>(k==2?4:10); if(k==3&&n<max) o[n++]=v>>2; return n; }
static int hex(const char*s,u8*o,int max){ int n=0; for(;;s+=2){ int v=0; for(int i=0;i<2;i++){ char c=s[i]; int d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1; if(d<0) return i?-1:n; v=v<<4|d; } if(n==max) return -1; o[n++]=v; } }
static u32 b4(const u8*p){ return (u32)p[0]<<24|p[1]<<16|p[2]<<8|p[3]; }
// One line of the key table: kind (rsa / ed25519), name, expiry (0=none), public value in hex
static int known(const char*keys,int algo,const u8*mp,int left,const u8 h[32],u32 made,char*who){
  for(const char*p=keys;*p;){ char ty[12],nm[40],ex[16]; const char*q=p; char*to[]={ty,nm,ex}; int mx[]={12,40,16},ok=*p!='#'; for(int i=0;i<3&&ok;i++){ int k=0; while(*q&&*q!=' '&&*q!='\n'){ if(k<mx[i]-1) to[i][k++]=*q; q++; } to[i][k]=0; if(*q!=' ') ok=0; else q++; }
    if(ok&&(!atoi(ex)||made<=atoi(ex))){ static u8 key[ML*8]; int n=hex(q,key,sizeof key),bits=left<2?0:mp[0]<<8|mp[1],l=(bits+7)/8; if(l&&l+2<=left){ int good=0;
        if(!strcmp(ty,"rsa")&&algo==1) good=rsa_ok(key,n,mp+2,l,h); else if(!strcmp(ty,"ed25519")&&algo==22&&n==32&&l<=32&&l+4<=left){ const u8*m2=mp+2+l; int l2=((m2[0]<<8|m2[1])+7)/8; if(l2<=32&&l+4+l2<=left){ u8 s[64]={0}; memcpy(s+32-l,mp+2,l); memcpy(s+64-l2,m2+2,l2); good=ed25519_ok(s,h,32,key); } }
        if(good){ strcpy(who,nm); return 1; } } }
    while(*p&&*p!='\n') p++; if(*p) p++; } return 0; }
// t (n bytes) is a signed text. Only the checked contents are moved to the start of t. NULL=genuine
const char*pgp_text(char*t,u64 n,const char*keys,u64 now,char who[40]){
  static const char hd[]="-----BEGIN PGP SIGNED MESSAGE-----\n",sg[]="\n-----BEGIN PGP SIGNATURE-----\n",ed[]="\n-----END PGP SIGNATURE-----"; if(strlen(t)!=n||strncmp(t,hd,strlen(hd))) return "it is not signed"; char*b=strstr(t,"\n\n"); if(!b) return "it is not signed"; b+=2; char*e=strstr(b,sg); if(!e) return "it is not signed"; char*a=strstr(e+strlen(sg)-1,"\n\n"),*z=a?strstr(a,ed):NULL; if(!z) return "the signature is damaged";
  static u8 raw[16384]; int rn=b64(a+2,z,raw,sizeof raw); if(rn<10) return "the signature is damaged"; *e=0;
  struct sha s; sha_init(&s); char*o=t; for(char*p=b;;){ if(p[0]=='-'){ if(p[1]!=' ') return "the signature is damaged"; p+=2; } char*q=p; while(*q&&*q!='\n') q++; char*r=q; while(r>p&&(r[-1]==' '||r[-1]=='\t'||r[-1]=='\r')) r--; sha_add(&s,p,r-p); memmove(o,p,r-p); o+=r-p; if(!*q){ *o++='\n'; break; } sha_add(&s,"\r\n",2); *o++='\n'; p=q+1; } *o=0;
  const char*err="it is not signed with a Debian key";
  for(int i=0;i<rn;){ int h=raw[i++],tag,l; if(!(h&0x80)) break; if(h&0x40){ tag=h&63; if(i>=rn) break; l=raw[i++]; if(l>=224&&l<255) break; if(l==255){ if(i+4>rn) break; l=b4(raw+i); i+=4; } else if(l>=192){ if(i>=rn) break; l=((l-192)<<8)+raw[i++]+192; } } else { tag=h>>2&15; int k=h&3; if(k==3||i+(1<<k)>rn) break; l=0; for(int j=0;j<1<<k;j++) l=l<<8|raw[i++]; } if(l<0||l>rn-i) break;
    const u8*p=raw+i; i+=l; if(tag!=2||l<12||p[0]!=4||p[1]>1||p[3]!=8) continue; int hl=p[4]<<8|p[5]; if(6+hl+2>l) continue; int ul=p[6+hl]<<8|p[7+hl],at=8+hl+ul+2; if(at>l) continue; u32 made=0; for(int j=6;j<6+hl;){ int sl=p[j++]; if(sl>=192||!sl||j+sl>6+hl) break; if((p[j]&127)==2&&sl==5) made=b4(p+j+1); j+=sl; } if(!made||made>now+86400){ err="the signature is from the future. Check the date and time of this computer"; continue; }
    struct sha c=s; u8 tl[6]={4,0xff,0,0,(6+hl)>>8,6+hl},d[32]; sha_add(&c,p,6+hl); sha_add(&c,tl,6); sha_end(&c,d); if(d[0]!=p[at-2]||d[1]!=p[at-1]) continue; if(known(keys,p[2],p+at,l-at,d,made,who)) return NULL; }
  return err; }
