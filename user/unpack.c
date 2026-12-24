#include "unpack.h"
static int more(struct src*s){ if(s->at>=s->end) return -1; i64 r=s->get(s->ctx,s->b,MIN(sizeof s->b,s->end-s->at),s->at); if(r<=0) return -1; s->at+=r; s->n=r; s->p=0; return 0; }
static inline int gb(struct src*s){ if(s->p==s->n&&more(s)) return -1; return s->b[s->p++]; }
static int gn(struct src*s,u8*o,u64 n){ while(n){ if(s->p==s->n&&more(s)) return -1; u32 m=MIN(n,s->n-s->p); if(o){ memcpy(o,s->b+s->p,m); o+=m; } s->p+=m; n-=m; } return 0; }

// ---- gzip (deflate) ----
struct huff { u16 cnt[16],sym[288],fast[1024]; };     // fast: codes of up to 10 bits take one table lookup (symbol<<4 | length)
struct inf { struct src*s; u64 bits; int nb,over,bad; u8*w; u32 wp; u64 tot; sink_t out; void*ctx; };
static void need(struct inf*z,int n){ while(z->nb<n){ int c=gb(z->s); if(c<0){ c=0; if(++z->over>16) z->bad=1; } z->bits|=(u64)c<<z->nb; z->nb+=8; } }
static u32 take(struct inf*z,int n){ need(z,n); u32 v=z->bits&((1u<<n)-1); z->bits>>=n; z->nb-=n; return v; }
static int hmake(struct huff*h,const u8*len,int n){
  memset(h,0,sizeof*h); for(int i=0;i<n;i++) h->cnt[len[i]]++; h->cnt[0]=0; int left=1; for(int i=1;i<16;i++){ left=left*2-h->cnt[i]; if(left<0) return -1; }
  u16 off[16],code[16]; off[1]=0; code[0]=0; u32 c=0; for(int i=1;i<16;i++){ if(i>1) off[i]=off[i-1]+h->cnt[i-1]; c=(c+(i>1?h->cnt[i-1]:0))<<1; code[i]=c; }
  for(int i=0;i<n;i++) if(len[i]){ int l=len[i]; h->sym[off[l]++]=i; u32 v=code[l]++,r=0; if(l<=10){ for(int k=0;k<l;k++) r|=(v>>k&1)<<(l-1-k); for(;r<1024;r+=1<<l) h->fast[r]=i<<4|l; } } return 0; }
static int hget(struct inf*z,const struct huff*h){
  need(z,15); u32 e=h->fast[z->bits&1023]; if(e){ z->bits>>=e&15; z->nb-=e&15; return e>>4; }
  int code=0,first=0,at=0; for(int l=1;l<16;l++){ code|=z->bits>>(l-1)&1; int c=h->cnt[l]; if(code-c<first){ z->bits>>=l; z->nb-=l; return h->sym[at+code-first]; } at+=c; first=(first+c)<<1; code<<=1; } z->bad=1; return 0; }
static inline void lit(struct inf*z,int c){ z->w[z->wp++]=c; if(z->wp==32768){ z->wp=0; z->tot+=32768; if(z->out(z->ctx,z->w,32768)) z->bad=2; } }
static const char*gunzip(struct src*s,sink_t out,void*ctx){
  static struct huff hl,hd; static const u16 lb[29]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258},db[30]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577}; static const u8 ord[19]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
  u8 h[10]; if(gn(s,h,10)||h[0]!=0x1f||h[1]!=0x8b||h[2]!=8) return "the file is damaged"; if(h[3]&4){ int a=gb(s),b=gb(s); if(b<0||gn(s,NULL,a|b<<8)) return "the file is damaged"; } for(int k=8;k<=16;k<<=1) if(h[3]&k){ int c; while((c=gb(s))>0); if(c<0) return "the file is damaged"; } if(h[3]&2) gn(s,NULL,2);
  struct inf z={.s=s,.out=out,.ctx=ctx}; if(!(z.w=malloc(32768))) return "out of memory";
  for(int last=0;!last&&!z.bad;){ last=take(&z,1); int t=take(&z,2); u8 len[320];
    if(t==0){ take(&z,z.nb&7); u32 n=take(&z,16); if((n^0xffff)!=take(&z,16)){ z.bad=1; break; } while(n--&&!z.bad) lit(&z,take(&z,8)); continue; }
    if(t==1){ for(int i=0;i<288;i++) len[i]=i<144?8:i<256?9:i<280?7:8; hmake(&hl,len,288); memset(len,5,30); hmake(&hd,len,30); }
    else if(t==2){ int nl=take(&z,5)+257,nd=take(&z,5)+1,nc=take(&z,4)+4; if(nl>286||nd>30){ z.bad=1; break; } memset(len,0,19); for(int i=0;i<nc;i++) len[ord[i]]=take(&z,3); if(hmake(&hl,len,19)){ z.bad=1; break; }
      for(int i=0;i<nl+nd&&!z.bad;){ int c=hget(&z,&hl); if(c<16){ len[i++]=c; continue; } int v=0,r; if(c==16){ if(!i){ z.bad=1; break; } v=len[i-1]; r=3+take(&z,2); } else r=c==17?3+take(&z,3):11+take(&z,7); if(i+r>nl+nd){ z.bad=1; break; } while(r--) len[i++]=v; }
      static u8 d[32]; memcpy(d,len+nl,nd); if(z.bad||hmake(&hl,len,nl)||hmake(&hd,d,nd)){ z.bad=1; break; } }
    else { z.bad=1; break; }
    while(!z.bad){ int c=hget(&z,&hl); if(c<256){ lit(&z,c); continue; } if(c==256) break; c-=257; if(c>28){ z.bad=1; break; } int n=lb[c]+(c<8||c==28?0:take(&z,(c-4)>>2)); int d=hget(&z,&hd); if(d>29){ z.bad=1; break; } u32 b=db[d]+(d<4?0:take(&z,(d-2)>>1)); if(b>z.tot+z.wp){ z.bad=1; break; }
      while(n--) lit(&z,z.w[(z.wp-b)&32767]); } }
  if(!z.bad&&z.wp&&out(ctx,z.w,z.wp)) z.bad=2; free(z.w); return z.bad==2?"stopped":z.bad||z.over>8?"the file is damaged":NULL; }

// ---- xz (LZMA2) ----
struct lz { u8*d; u32 size,wp,sent; u64 tot; int lc,lp,pb,st,ok; u32 rep[4]; sink_t out; void*ctx;
  u16 match[192],rep_[12],g0[12],g1[12],g2[12],r0l[192],slot[4][64],spec[128],align[16],len[2][2+128+128+256],lit[16*0x300]; };   // lit: 2^(lc+lp) x 0x300 entries (lc+lp up to 4)
static void lz_reset(struct lz*z){ z->st=0; memset(z->rep,0,16); u16*p=z->match; for(u64 i=0;i<(sizeof*z-__builtin_offsetof(struct lz,match))/2;i++) p[i]=1024; }
static int lz_flush(struct lz*z){ if(z->wp!=z->sent&&z->out(z->ctx,z->d+z->sent,z->wp-z->sent)) return -2; if(z->wp==z->size) z->wp=0; z->sent=z->wp; return 0; }
static int lz_run(struct lz*z,const u8*in,u32 cn,u32 un){
  const u8*end=in+cn; if(cn<5) return -1; u32 range=~0u,code=in[1]<<24|in[2]<<16|in[3]<<8|in[4]; in+=5; u8*d=z->d; u32 wp=z->wp,size=z->size,st=z->st,r0=z->rep[0],r1=z->rep[1],r2=z->rep[2],r3=z->rep[3]; u64 tot=z->tot,stop=tot+un; u32 pm=(1<<z->pb)-1,lm=(1<<z->lp)-1; int lc=z->lc; u16*lits=z->lit;
#define BIT(p,yes,no) { if(range<1u<<24){ range<<=8; code=code<<8|(in<end?*in++:0); } u32 v_=(p),b_=(range>>11)*v_; if(code<b_){ range=b_; (p)=v_+((2048-v_)>>5); no; } else { range-=b_; code-=b_; (p)=v_-(v_>>5); yes; } }
#define TREE(p,n,o) { u32 m_=1; while(m_<(n)) BIT((p)[m_],m_=m_*2+1,m_*=2) o=m_-(n); }
#define PUT(c) { d[wp++]=(c); if(wp==size){ z->wp=wp; int e_=lz_flush(z); if(e_) return e_; wp=0; } tot++; }
  while(tot<stop){
    u32 ps=tot&pm,n; int hit; BIT(z->match[st<<4|ps],hit=1,hit=0)
    if(!hit){ u32 prev=tot?d[wp?wp-1:size-1]:0; u16*p=lits+0x300*(((tot&lm)<<lc)+(prev>>(8-lc))); u32 s=1;
      if(st>=7){ if(r0>=tot||r0>=size) return -1; u32 mb=d[wp>r0?wp-r0-1:wp+size-r0-1],off=0x100; while(s<0x100){ mb<<=1; u32 b=mb&off; BIT(p[off+b+s],(s=s*2+1,off&=b),(s*=2,off&=~b)) } }
      else while(s<0x100) BIT(p[s],s=s*2+1,s*=2)
      PUT((u8)s) st=st<4?0:st<10?st-3:st-6; continue; }
    int rep; BIT(z->rep_[st],rep=1,rep=0) int k=rep;
    if(rep){ if(!tot) return -1; int b; BIT(z->g0[st],b=1,b=0)
      if(!b){ BIT(z->r0l[st<<4|ps],b=1,b=0) if(!b){ st=st<7?9:11; if(r0>=tot||r0>=size) return -1; u8 c=d[wp>r0?wp-r0-1:wp+size-r0-1]; PUT(c) continue; } }
      else { u32 t; BIT(z->g1[st],b=1,b=0) if(!b) t=r1; else { BIT(z->g2[st],b=1,b=0) if(!b) t=r2; else t=r3,r3=r2; r2=r1; } r1=r0; r0=t; }
      st=st<7?8:11; }
    u16*L=z->len[k]; int c; BIT(L[0],c=1,c=0) if(!c) TREE(L+2+ps*8,8,n) else { BIT(L[1],c=1,c=0) if(!c){ TREE(L+130+ps*8,8,n) n+=8; } else { TREE(L+258,256,n) n+=16; } }
    if(!rep){ r3=r2; r2=r1; r1=r0; st=st<7?7:10; u32 sl; u16*q=z->slot[MIN(n,3)]; TREE(q,64,sl) if(sl<4) r0=sl; else { int nb=(sl>>1)-1; r0=(2|(sl&1))<<nb;
        if(sl<14){ u32 m=1; u16*q2=z->spec+r0-sl; for(int i=0;i<nb;i++) BIT(q2[m],(m=m*2+1,r0|=1u<<i),m*=2) }
        else { u32 v=0; for(int i=nb-4;i;i--){ if(range<1u<<24){ range<<=8; code=code<<8|(in<end?*in++:0); } range>>=1; code-=range; u32 t=0-(code>>31); code+=range&t; v=v*2+t+1; } r0|=v<<4; u32 m=1; for(int i=0;i<4;i++) BIT(z->align[m],(m=m*2+1,r0|=1u<<i),m*=2) } } }
    n+=2; if(r0>=tot||r0>=size||n>stop-tot) return -1; u32 f=wp>r0?wp-r0-1:wp+size-r0-1; while(n--){ u8 b=d[f]; if(++f==size) f=0; PUT(b) } }
  z->wp=wp; z->st=st; z->rep[0]=r0; z->rep[1]=r1; z->rep[2]=r2; z->rep[3]=r3; z->tot=tot; return 0; }
static int lzma2(struct src*s,struct lz*z){   // 0=to the end -1=damaged -2=the receiver stopped it
  static u8 in[65536]; int first=1; for(;;){ int c=gb(s); if(c<0) return -1; if(!c) return lz_flush(z); u8 h[4]; if(first&&c!=1&&c<0xe0) return -1; first=0;
    if(c<0x80){ if(c>2||gn(s,h,2)) return -1; u32 n=(h[0]<<8|h[1])+1; if(c==1) z->tot=0; z->ok=z->ok&&c!=1; while(n){ u32 m=MIN(n,z->size-z->wp); if(gn(s,z->d+z->wp,m)) return -1; z->wp+=m; z->tot+=m; n-=m; if(z->wp==z->size){ int e=lz_flush(z); if(e) return e; } } continue; }
    if(gn(s,h,4)) return -1; u32 un=((c&31)<<16|h[0]<<8|h[1])+1,cn=(h[2]<<8|h[3])+1; int r=c>>5&3; if(r==3) z->tot=0; if(r>=2){ int p=gb(s); if(p<0||p>=225) return -1; z->lc=p%9; z->lp=p/9%5; z->pb=p/45; if(z->lc+z->lp>4) return -1; z->ok=1; } if(!z->ok) return -1; if(r) lz_reset(z);
    if(gn(s,in,cn)) return -1; int e=lz_run(z,in,cn,un); if(e) return e; } }
static int vint(struct src*s,u64*v,int*k){ *v=0; for(int i=0;i<9;i++){ int c=gb(s); if(c<0) return -1; ++*k; *v|=(u64)(c&127)<<i*7; if(!(c&128)) return 0; } return -1; }
static const char*unxz(struct src*s,sink_t out,void*ctx){
  static const char bad[]="the file is damaged"; u8 h[12]; if(gn(s,h,12)||memcmp(h,"\3757zXZ",6)||h[6]) return bad; int t=h[7]&15; static const u8 cz[16]={0,4,4,4,8,8,8,16,16,16,32,32,32,64,64,64}; struct lz*z=malloc(sizeof*z); if(!z) return "out of memory"; memset(z,0,__builtin_offsetof(struct lz,match)); z->out=out; z->ctx=ctx; const char*err=bad;
  for(;;){ int hs=gb(s); if(hs<0) break; if(!hs){ err=NULL; break; }   // 0 = the index. All contents have been written already
    int left=hs*4+3,k=0,f=gb(s); left--; u64 v; if(f<0||(f&0x3f)) break; if((f&64)&&vint(s,&v,&k)) break; if((f&128)&&vint(s,&v,&k)) break; if(vint(s,&v,&k)||v!=0x21||vint(s,&v,&k)||v!=1) break; int p=gb(s); k++; if(p<0||p>40||k>left||gn(s,NULL,left-k)) break;
    u64 ds=p==40?~0u:(u64)(2|(p&1))<<(p/2+11); if(ds>256<<20){ err="this file needs too much memory"; break; } ds=MAX(ds,65536); if(ds>z->size){ free(z->d); z->size=ds; if(!(z->d=malloc(ds))){ err="out of memory"; break; } } z->wp=z->sent=0; z->tot=0; z->ok=0;
    u64 a=s->at-(s->n-s->p); int e=lzma2(s,z); if(e){ if(e==-2) err="stopped"; break; } u64 b=s->at-(s->n-s->p)-a; if(gn(s,NULL,(-b&3)+cz[t])) break; }
  free(z->d); free(z); return err; }
static const char*plain(struct src*s,sink_t out,void*ctx){ do { if(s->p<s->n&&out(ctx,s->b+s->p,s->n-s->p)) return "stopped"; s->p=s->n; } while(!more(s)); return s->at<s->end?"the file cannot be read":NULL; }
const char*unpack(struct src*s,sink_t out,void*ctx){ s->p=s->n=0; if(more(s)) return "the file is empty"; if(s->n>2&&s->b[0]==0x1f&&s->b[1]==0x8b) return gunzip(s,out,ctx); if(s->n>6&&!memcmp(s->b,"\3757zXZ",6)) return unxz(s,out,ctx); if(s->n>4&&!memcmp(s->b,"\x28\xb5\x2f\xfd",4)) return "this kind of compression (zstd) is not supported"; return plain(s,out,ctx); }

// ---- ar (the outside of a .deb) ----
int ar_find(struct src*s,const char*name,char*full){
  u64 at=s->at,end=s->end; u8 h[60]; s->p=s->n=0; if(s->get(s->ctx,h,8,at)!=8||memcmp(h,"!<arch>\n",8)) return -1; at+=8;
  while(at+60<=end){ if(s->get(s->ctx,h,60,at)!=60||h[58]!='`') return -1; u64 n=0; for(int i=48;i<58&&h[i]>='0'&&h[i]<='9';i++) n=n*10+h[i]-'0'; at+=60; if(n>end-at) return -1; if(!strncmp((char*)h,name,strlen(name))){ int k=0; while(k<16&&h[k]!=' '&&h[k]!='/') full[k]=h[k],k++; full[k]=0; s->at=at; s->end=at+n; return 0; } at+=n+(n&1); } return -1; }

// ---- tar ----
enum { T_HEAD, T_DATA, T_SKIP, T_TEXT };
static u64 num(const u8*s,int n){ u64 v=0; if(*s&0x80){ v=*s&0x7f; while(--n) v=v<<8|*++s; return v; } while(n&&*s==' ') s++,n--; for(;n--&&*s>='0'&&*s<='7';s++) v=v*8+*s-'0'; return v; }
static void head(struct tar*t){
  u8*h=t->h; t->hn=0; int z=1; for(int i=0;i<512&&z;i++) z=!h[i]; if(z){ t->done=1; return; } u32 sum=0; for(int i=0;i<512;i++) sum+=i>=148&&i<156?' ':h[i]; if(sum!=num(h+148,8)){ t->err="the archive is damaged"; return; }
  u64 sz=num(h+124,12); int ty=h[156]; if(!ty||ty=='7') ty='0'; if(sz>1ULL<<40){ t->err="the archive is damaged"; return; }
  if(ty=='L'||ty=='K'||ty=='x'||ty=='g'){ if(sz>65536){ t->err="the archive is damaged"; return; } free(t->ext); t->ext=malloc(sz+1); if(!t->ext){ t->err="out of memory"; return; } t->en=0; t->left=sz; t->pad=-sz&511; t->mode=sz?T_TEXT:T_HEAD; h[156]=ty; return; }
  char nm[260],lk[101]; int k=0; if(!memcmp(h+257,"ustar\0",6)&&h[345]){ memcpy(nm,h+345,155); nm[155]=0; k=strlen(nm); nm[k++]='/'; } memcpy(nm+k,h,100); nm[k+100]=0; memcpy(lk,h+157,100); lk[100]=0;
  struct tent e={t->lname?t->lname:nm,t->llink?t->llink:lk,ty,num(h+100,8)&07777,ty=='0'?sz:0,num(h+136,12)}; t->err=t->ent(t->ctx,&e); free(t->lname); free(t->llink); t->lname=t->llink=NULL; if(ty!='0') { t->left=0; if(!t->err) t->err=t->end(t->ctx); t->mode=T_HEAD; if(sz){ t->mode=T_SKIP; t->left=0; t->pad=(sz+511)&~511ULL; } return; }
  t->left=sz; t->pad=-sz&511; t->mode=T_DATA; if(!sz){ if(!t->err) t->err=t->end(t->ctx); t->mode=T_HEAD; } }
static void pax(struct tar*t,int g){ char*p=t->ext,*e=p+t->en; while(p<e){ u64 n=0; char*q=p; while(q<e&&*q>='0'&&*q<='9') n=n*10+*q++-'0'; if(n>(u64)(e-p)||n<(u64)(q-p)+3){ t->err="the archive is damaged"; return; } char*z=p+n-1; *z=0; q++; if(!g&&!strncmp(q,"path=",5)) free(t->lname),t->lname=strdup(q+5); if(!g&&!strncmp(q,"linkpath=",9)) free(t->llink),t->llink=strdup(q+9); p+=n; } }
int tar_sink(void*c,const u8*p,u64 n){
  struct tar*t=c; while(n&&!t->err&&!t->done){ u64 m;
    switch(t->mode){ case T_HEAD: m=MIN(n,512-t->hn); memcpy(t->h+t->hn,p,m); t->hn+=m; if(t->hn==512) head(t); break;
    case T_DATA: m=MIN(n,t->left); t->err=t->data(t->ctx,p,m); t->left-=m; if(!t->left){ if(!t->err) t->err=t->end(t->ctx); t->mode=t->pad?T_SKIP:T_HEAD; } break;
    case T_TEXT: m=MIN(n,t->left); memcpy(t->ext+t->en,p,m); t->en+=m; t->left-=m; if(!t->left){ t->ext[t->en]=0; int y=t->h[156]; if(y=='L') free(t->lname),t->lname=strdup(t->ext); else if(y=='K') free(t->llink),t->llink=strdup(t->ext); else pax(t,y=='g'); t->mode=t->pad?T_SKIP:T_HEAD; } break;
    default: m=MIN(n,t->pad); t->pad-=m; if(!t->pad) t->mode=T_HEAD; } p+=m; n-=m; } return t->err!=NULL; }
void tar_free(struct tar*t){ free(t->lname); free(t->llink); free(t->ext); t->lname=t->llink=t->ext=NULL; }
