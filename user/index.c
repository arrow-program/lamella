// The lists of apt: getting them, checking signatures and hashes, indexing, searching
#include "apt.h"
char why[512]; int nospace;
// ---- Comparing versions (same rules as dpkg) ----
static int ord(int c){ return c=='~'?-1:!c||(c>='0'&&c<='9')?0:(c|32)>='a'&&(c|32)<='z'?c:c+256; }
static int part(const char*a,const char*ae,const char*b,const char*be){
  while(a<ae||b<be){ int d=0; while((a<ae&&!(*a>='0'&&*a<='9'))||(b<be&&!(*b>='0'&&*b<='9'))){ int x=a<ae?ord(*a):0,y=b<be?ord(*b):0; if(x!=y) return x-y; if(a<ae) a++; if(b<be) b++; }
    while(a<ae&&*a=='0') a++; while(b<be&&*b=='0') b++; while(a<ae&&b<be&&*a>='0'&&*a<='9'&&*b>='0'&&*b<='9'){ if(!d) d=*a-*b; a++; b++; } if(a<ae&&*a>='0'&&*a<='9') return 1; if(b<be&&*b>='0'&&*b<='9') return -1; if(d) return d; } return 0; }
int vcmp(const char*a,const char*b){
  const char*c=strchr(a,':'),*d=strchr(b,':'); i64 x=c?atoi(a):0,y=d?atoi(b):0; if(x!=y) return x<y?-1:1; if(c) a=c+1; if(d) b=d+1; const char*e=strrchr(a,'-'),*f=strrchr(b,'-'),*ae=a+strlen(a),*be=b+strlen(b); int r=part(a,e?e:ae,b,f?f:be); return r?r:part(e?e+1:ae,ae,f?f+1:be,be); }
int vok(const char*v,const char*op,const char*w){ if(!*op) return 1; int c=vcmp(v,w); return !strcmp(op,"=")?!c:!strcmp(op,">=")||!strcmp(op,">")?c>=0:!strcmp(op,"<=")||!strcmp(op,"<")?c<=0:!strcmp(op,">>")?c>0:!strcmp(op,"<<")?c<0:0; }
// "a (>= 1) | b, c" one at a time. NULL at the end
const char*dep_next(const char*s,struct dep*d){
  while(*s==' '||*s==','||*s=='\n') s++; if(!*s) return NULL; int k=0; while(*s&&!strchr(" ,|([:\n",*s)){ if(k<127) d->name[k++]=*s; s++; } d->name[k]=0; if(*s==':') while(*s&&!strchr(" ,|(",*s)) s++; while(*s==' ') s++; d->op[0]=d->ver[0]=0;
  if(*s=='('){ s++; k=0; while(*s&&strchr("<>=",*s)){ if(k<2) d->op[k++]=*s; s++; } d->op[k]=0; while(*s==' ') s++; k=0; while(*s&&*s!=')'){ if(k<127) d->ver[k++]=*s; s++; } while(k&&d->ver[k-1]==' ') k--; d->ver[k]=0; if(*s) s++; } while(*s==' ') s++; if(*s=='['){ while(*s&&*s!=']') s++; if(*s) s++; while(*s==' ') s++; }
  d->alt=*s=='|'; if(*s=='|') s++; else if(*s&&*s!=',') s++; return s; }
int prov_has(const char*prov,const struct dep*d){ struct dep x; for(const char*s=prov;(s=dep_next(s,&x));) if(!strcmp(x.name,d->name)&&(!*d->op||(*x.op&&vok(x.ver,d->op,d->ver)))) return 1; return 0; }

// ---- Containers ----
void mkdirs(const char*path){ char b[4200]; snprintf(b,sizeof b,"%s",path); for(char*p=b+1;*p;p++) if(*p=='/'){ *p=0; mkdir(b,0755); *p='/'; } }
int hexsha(const u8 d[32],char o[65]){ for(int i=0;i<32;i++) snprintf(o+i*2,3,"%02x",d[i]); return 0; }
int sha_file(const char*p,char o[65]){ i64 f=open(p,O_CLOEXEC,0); if(f<0) return -1; struct sha s; sha_init(&s); static u8 b[65536]; i64 r; while((r=read(f,b,sizeof b))>0) sha_add(&s,b,r); close(f); u8 d[32]; sha_end(&s,d); return r<0?-1:hexsha(d,o); }
char*field_of(const char*para,const char*key){ int l=strlen(key); for(const char*p=para;*p;){ if(!strncmp(p,key,l)&&p[l]==':'){ p+=l+1; while(*p==' ') p++; const char*e=p; while(*e&&*e!='\n') e++; char*o=malloc(e-p+1); memcpy(o,p,e-p); o[e-p]=0; return o; } while(*p&&*p!='\n') p++; if(*p) p++; } return strdup(""); }
static int tty(void){ static int t=-1; struct tio x; if(t<0) t=ioctl(1,0x5401,&x)>=0; return t; }

// ---- Downloading ----
struct dl { int fd; u64 at,size,cap; struct sha s; const char*label; int pct; u8*mem; };
static int dl_sink(void*c,const u8*p,u64 n){ struct dl*d=c; if(d->at+n>(d->size?d->size:d->cap)) return -1; if(d->mem) memcpy(d->mem+d->at,p,n); else if(write(d->fd,p,n)!=(i64)n) return -2; sha_add(&d->s,p,n); d->at+=n; int k=d->size?d->at*100/d->size:0; if(d->label&&(k/5!=d->pct/5||d->pct<0)&&tty()){ d->pct=k; printf("\r%s  %d%%\033[K",d->label,k); flush(); } return 0; }
// Places at to only what matches size and sha. If cut off, goes on from there up to 5 times
const char*fetch(const char*url,u64 size,const char*sha,const char*to,const char*label){
  char h[65]; u8 b[32]; mkdirs(to); i64 f=open(to,O_WR|O_CREAT|O_TRUNC|O_CLOEXEC,0644); if(f<0) return errstr(f); struct dl d={.fd=f,.size=size,.label=label,.pct=-1}; sha_init(&d.s); const char*e=NULL;
  for(int bad=0;d.at<size&&bad<5;){ u64 was=d.at; e=http_get(url,d.at,size-d.at,dl_sink,&d); if(!e||!strncmp(e,"the file",8)) break; if(!strcmp(e,"stopped")){ e="the disk is full"; break; } bad=d.at>was?0:bad+1; u64 t[2]={1+bad,0}; SC(35,t,0,0,0); }
  close(f); if(!e){ sha_end(&d.s,b); hexsha(b,h); if(d.at!=size||strcmp(h,sha)) e="the file does not match the signed list"; } if(e) unlink(to); if(tty()&&label) printf("\r\033[K"); return e; }

// ---- Index ----
// 24 bytes at the start, records (length in 4 bytes + NF strings ending in 0), and at the end a hash table of names {hash, place}. Also finds names that are provided
struct ihead { char magic[8]; u32 n,slots,tab,size; }; struct slot { u32 h,off; };
struct ix { int fd,err; u32 at,bn,n,en,ec,pn,pc,ls; struct slot*e; char*pa; u8 b[65536]; };
static u32 hash(const char*s){ u32 h=2166136261u; while(*s) h=(h^(u8)*s++)*16777619u; return h?h:1; }
static void put(struct ix*x,const void*d,u32 n){ const u8*p=d; x->at+=n; while(n){ u32 m=MIN(n,sizeof x->b-x->bn); memcpy(x->b+x->bn,p,m); x->bn+=m; p+=m; n-=m; if(x->bn==sizeof x->b){ if(write(x->fd,x->b,x->bn)!=x->bn) x->err=1; x->bn=0; } } }
static void name(struct ix*x,const char*s,u32 off){ if(x->en==x->ec){ x->ec=x->ec?x->ec*2:16384; x->e=realloc(x->e,x->ec*sizeof*x->e); if(!x->e){ x->err=1; x->en=x->ec=0; return; } } x->e[x->en++]=(struct slot){hash(s),off}; }
static const char*const keys[]={"Package","Version","Architecture","Depends","Provides","Conflicts","Breaks","Replaces","Recommends","Size","Installed-Size","SHA256","Filename","Description","Section","Homepage"};
// Takes the fields out of a paragraph (which is changed). Pre-Depends is joined before Depends
static int split(char*p,const char*f[NF],const char**pre){
  for(int i=0;i<NF;i++) f[i]=""; *pre=""; while(*p){ char*e=p; while(*e&&*e!='\n') e++; char*nx=*e?e+1:e; *e=0; if(*p!=' '&&*p!='\t'){ char*c=strchr(p,':'); if(c){ *c++=0; while(*c==' ') c++; int hit=0; for(int i=0;i<NF&&!hit;i++) if(*p==*keys[i]&&!strcmp(p,keys[i])) f[i]=c,hit=1; if(!hit&&!strcmp(p,"Pre-Depends")) *pre=c; } } p=nx; } return *f[F_NAME]&&*f[F_VER]?0:-1; }
static void para(struct ix*x){
  if(!x->pn) return; x->pa[x->pn]=0; x->pn=0; const char*f[NF],*pre; if(split(x->pa,f,&pre)) return; u32 l=0,off=x->at; for(int i=0;i<NF;i++) l+=strlen(f[i])+1; if(*pre) l+=strlen(pre)+2; put(x,&l,4); for(int i=0;i<NF;i++){ if(i==F_DEP&&*pre){ put(x,pre,strlen(pre)); put(x,", ",2); } put(x,f[i],strlen(f[i])+1); }
  x->n++; name(x,f[F_NAME],off); struct dep d; for(const char*s=f[F_PROV];(s=dep_next(s,&d));) name(x,d.name,off); }
static int ix_sink(void*c,const u8*p,u64 n){
  struct ix*x=c; while(n){ u64 m=0; while(m<n&&p[m]!='\n') m++; int nl=m<n; if(nl) m++; if(x->pn+m+1>x->pc){ if(x->pn+m>1<<20) return -1; x->pc=(x->pn+m+1)*2; if(!(x->pa=realloc(x->pa,x->pc))) return -1; } memcpy(x->pa+x->pn,p,m); x->pn+=m; p+=m; n-=m; if(nl){ if(x->pn-x->ls==1){ x->pn=x->ls; para(x); x->ls=0; } else x->ls=x->pn; } } return x->err; }
static i64 fget(void*c,u8*b,u64 n,u64 at){ return pread(*(int*)c,b,n,at); }
static const char*build(const char*gz,const char*to){
  static struct src s; int g=open(gz,O_CLOEXEC,0); if(g<0) return "the list cannot be read"; struct st st; SC(5,g,&st,0,0); memset(&s,0,sizeof s); s.get=fget; s.ctx=&g; s.end=st.size; char tmp[300]; snprintf(tmp,300,"%s.new",to); struct ix*x=malloc(sizeof*x); memset(x,0,__builtin_offsetof(struct ix,b)); x->fd=open(tmp,O_RDWR|O_CREAT|O_TRUNC|O_CLOEXEC,0644); if(x->fd<0){ close(g); return "cannot write to /var"; }
  struct ihead h={"LAPT1"}; put(x,&h,sizeof h); const char*e=unpack(&s,ix_sink,x); if(!e) para(x); close(g); h.n=x->n; h.tab=x->at; for(h.slots=1024;h.slots<x->en+x->en/2;h.slots*=2); struct slot*t=malloc(h.slots*8ULL); if(!e&&(!t||x->err)) e=x->err?"the disk is full":"out of memory";
  if(!e){ memset(t,0,h.slots*8ULL); for(u32 i=0;i<x->en;i++){ u32 k=x->e[i].h&(h.slots-1); while(t[k].off) k=(k+1)&(h.slots-1); t[k]=x->e[i]; } put(x,t,h.slots*8); h.size=x->at; if(x->bn&&write(x->fd,x->b,x->bn)!=x->bn) x->err=1; if(pwrite(x->fd,&h,sizeof h,0)!=sizeof h||x->err) e="the disk is full"; }
  free(t); free(x->e); free(x->pa); close(x->fd); free(x); if(e){ unlink(tmp); return !strcmp(e,"stopped")?"the disk is full":e; } return rename(tmp,to)<0?"cannot write to /var":NULL; }

// ---- Looking up ----
static struct { int fd; struct ihead h; } X[16]; static int nx=-1; static struct pk*cache[1024];
static void opens(void){ if(nx>=0) return; struct source*s; int n=sources(&s); nx=0; for(int i=0;i<n&&nx<16;i++){ char b[300]; snprintf(b,300,LS"/%s.idx",s[i].id); i64 f=open(b,O_CLOEXEC,0); if(f<0) continue; struct st st; if(pread(f,&X[nx].h,sizeof(struct ihead),0)!=sizeof(struct ihead)||memcmp(X[nx].h.magic,"LAPT1",6)||SC(5,f,&st,0,0)<0||st.size!=X[nx].h.size||!X[nx].h.slots||(X[nx].h.slots&(X[nx].h.slots-1))){ close(f); continue; } X[nx++].fd=f; } }
static struct pk*get(int src,u32 off){
  u32 b=(off^src*7)&1023; for(struct pk*p=cache[b];p;p=p->next) if(p->src==src&&p->off==off) return p; u32 l; if(off>=X[src].h.tab||pread(X[src].fd,&l,4,off)!=4||l>1<<20||l<NF) return NULL; char*r=malloc(l); if(!r||pread(X[src].fd,r,l,off+4)!=l||r[l-1]){ free(r); return NULL; }
  struct pk*p=malloc(sizeof*p); memset(p,0,sizeof*p); p->src=src; p->off=off; p->raw=r; char*q=r; for(int i=0;i<NF;i++){ if(q>=r+l){ free(r); free(p); return NULL; } p->f[i]=q; q+=strlen(q)+1; } p->next=cache[b]; cache[b]=p; return p; }
struct pk*pk_from(char*para){ struct pk*p=malloc(sizeof*p); memset(p,0,sizeof*p); p->src=-1; const char*pre; p->raw=strdup(para); if(split(p->raw,p->f,&pre)) return NULL; if(*pre){ char*d=malloc(strlen(pre)+strlen(p->f[F_DEP])+3); snprintf(d,strlen(pre)+strlen(p->f[F_DEP])+3,"%s, %s",pre,p->f[F_DEP]); p->f[F_DEP]=d; } return p; }
int find(const char*nm,struct pk**o,int max){   // Those with this name, and those that provide it
  opens(); u32 h=hash(nm); int n=0; struct dep d={0}; snprintf(d.name,128,"%s",nm); for(int s=0;s<nx;s++){ u32 k=h&(X[s].h.slots-1); struct slot b[32]; for(int more=1,tries=0;more&&tries<4096;tries++){ u32 m=MIN(32,X[s].h.slots-k); if(pread(X[s].fd,b,m*8,X[s].h.tab+k*8ULL)!=m*8) break; for(u32 i=0;i<m;i++){ if(!b[i].off){ more=0; break; } if(b[i].h!=h) continue; struct pk*p=get(s,b[i].off); if(!p||(strcmp(p->f[F_NAME],nm)&&!prov_has(p->f[F_PROV],&d))) continue; int dup=0; for(int j=0;j<n;j++) dup|=o[j]==p; if(!dup&&n<max) o[n++]=p; } k=(k+m)&(X[s].h.slots-1); } } return n; }
struct pk*best(const struct dep*d){ struct pk*l[256],*b=NULL; int n=find(d->name,l,256); for(int i=0;i<n;i++) if(!strcmp(l[i]->f[F_NAME],d->name)&&vok(l[i]->f[F_VER],d->op,d->ver)&&(!b||vcmp(l[i]->f[F_VER],b->f[F_VER])>0)) b=l[i]; return b; }
int scan(int(*cb)(struct pk*,void*),void*ctx){   // Looks at everything in order. -1 if there is nothing to look at
  opens(); for(int s=0;s<nx;s++){ u32 at=sizeof(struct ihead),end=X[s].h.tab,have=0,cap=1<<18; char*b=malloc(cap); u32 p=0; while(at+p<end){ if(have-p<4||have-p<4+*(u32*)(b+p)){ at+=p; i64 r=pread(X[s].fd,b,MIN(cap,end-at),at); if(r<4) break; have=r; p=0; u32 l=*(u32*)b; if(l>1<<20) break; if(have<4+l){ if(4+l<=cap) break; b=realloc(b,cap=4+l); have=0; continue; } }
      struct pk k={.src=s,.off=at+p}; u32 l=*(u32*)(b+p); char*q=b+p+4,*e=q+l; int i=0; for(;i<NF&&q<e;i++){ k.f[i]=q; q+=strlen(q)+1; } if(i<NF) break; if(cb(&k,ctx)){ free(b); return 1; } p+=4+l; } free(b); } return nx?0:-1; }

// ---- sources.list and update ----
int sources(struct source**o){
  static struct source S[16]; static int n=-1; *o=S; if(n>=0) return n; n=0; i64 f=open("/etc/apt/sources.list",O_CLOEXEC,0); if(f<0) return 0; char*b=slurp(f,NULL); close(f);
  for(char*p=b;*p;){ char*e=p; while(*e&&*e!='\n') e++; int last=!*e; *e=0; char*w[12]; int k=0; for(char*q=p;*q&&k<12;){ while(*q==' '||*q=='\t'||*q=='\r') q++; if(!*q||*q=='#') break; if(*q=='['&&k==1){ while(*q&&*q!=']') q++; if(*q) q++; continue; } w[k++]=q; while(*q&&*q!=' '&&*q!='\t'&&*q!='\r') q++; if(*q) *q++=0; }
    if(k>=4&&!strcmp(w[0],"deb")) for(int i=3;i<k&&n<16;i++){ struct source*s=&S[n]; int l=strlen(w[1]); while(l&&w[1][l-1]=='/') w[1][--l]=0; if(l>255||strlen(w[2])>63||strlen(w[i])>31||strchr(w[2],'/')) continue; strcpy(s->uri,w[1]); strcpy(s->suite,w[2]); strcpy(s->comp,w[i]); u32 h=hash(w[1]); snprintf(s->id,128,"%08x_%s_%s",h,w[2],w[i]); n++; }
    if(last) break; p=e+1; } free(b); return n; }
static i64 rfc(const char*s){   // "Sat, 21 Nov 2026 09:15:44 UTC"
  static const char mn[]="JanFebMarAprMayJunJulAugSepOctNovDec"; const char*c=strchr(s,','); if(!c) return 0; s=c+1; while(*s==' ') s++; i64 d=atoi(s); while(*s&&*s!=' ') s++; s++; int m=-1; for(int i=0;i<12;i++) if(!strncmp(s,mn+i*3,3)) m=i; if(m<0) return 0; s+=4; i64 y=atoi(s); while(*s&&*s!=' ') s++; s++; if(strlen(s)<8) return 0; i64 t=atoi(s)*3600+atoi(s+3)*60+atoi(s+6); m-=1; if(m<=0) m+=12,y--; return ((y/4-y/100+y/400+367*m/12+d)+y*365-719499)*86400+t; }
static int want(const char*rel,const char*path,char sha[65],u64*size){   // One line from the SHA256 part
  const char*p=strstr(rel,"\nSHA256:"); if(!p) return -1; p+=8; int l=strlen(path); while(*p=='\n'&&p[1]==' '){ p+=2; const char*e=p; while(*e&&*e!='\n') e++; if(e-p>66+l&&!strncmp(e-l,path,l)&&e[-l-1]==' '){ memcpy(sha,p,64); sha[64]=0; *size=atoi(p+65); return *size>0&&*size<1LL<<30?0:-1; } p=e; } return -1; }
int update(void){
  struct source*s; int n=sources(&s),bad=0; u64 now; SC(201,&now,0,0,0); if(!n){ snprintf(why,sizeof why,"/etc/apt/sources.list has no usable line"); return -1; } if(net_wait(8)){ snprintf(why,sizeof why,"there is no network"); return -1; } i64 kf=open("/etc/apt/debian.keys",O_CLOEXEC,0); if(kf<0){ snprintf(why,sizeof why,"/etc/apt/debian.keys is missing"); return -1; } char*kt=slurp(kf,NULL); close(kf); mkdirs(LS"/x"); u8*m=malloc(4<<20);
  for(int i=0;i<n;i++){ char url[700],label[200],rf[300],idx[300],gz[300],pth[100],who[40]; const char*e=NULL; snprintf(label,200,"%s %s",s[i].suite,s[i].comp); static char last[400]; static int lastok; static struct dl d; char key[400]; snprintf(key,400,"%s %s",s[i].uri,s[i].suite);
    if(strcmp(last,key)){ strcpy(last,key); lastok=0; snprintf(url,700,"%s/dists/%s/InRelease",s[i].uri,s[i].suite); for(int t=0;t<3;t++){ memset(&d,0,sizeof d); d.mem=m; d.cap=(4<<20)-1; sha_init(&d.s); if(!(e=http_get(url,0,0,dl_sink,&d))||!strncmp(e,"the file",8)) break; } if(!e){ m[d.at]=0; e=pgp_text((char*)m,d.at,kt,now,who); if(e) snprintf(why,sizeof why,"%s",e); }
      if(!e){ char*su=field_of((char*)m,"Suite"),*co=field_of((char*)m,"Codename"),*vu=field_of((char*)m,"Valid-Until"),*dt=field_of((char*)m,"Date"); i64 v=rfc(vu),t=rfc(dt); if(strcmp(su,s[i].suite)&&strcmp(co,s[i].suite)) e="the server sent the list of another release"; else if(*vu&&v<(i64)now) e="the list is too old. Check the date of this computer, or try later"; else if(!t) e="the list has no date"; else { snprintf(rf,300,LS"/%08x_%s.date",hash(s[i].uri),s[i].suite); char o[32]={0}; i64 f=open(rf,O_CLOEXEC,0); if(f>=0){ read(f,o,31); close(f); } if(atoi(o)>t) e="the server sent an older list than before"; else { f=open(rf,O_WR|O_CREAT|O_TRUNC,0644); char z[32]; if(f>=0){ write(f,z,snprintf(z,32,"%lld\n",t)); close(f); } } } free(su); free(co); free(vu); free(dt); } lastok=!e; if(e){ printf("Err  %s: %s\n",s[i].suite,e); bad++; flush(); } }
    if(!lastok) continue; char sha[65],old[80]={0},hf[300]; u64 size; int no=1; for(int t=0;t<2&&no;t++){ snprintf(pth,100,"%s/binary-amd64/Packages.%s",s[i].comp,t?"xz":"gz"); no=want((char*)m,pth,sha,&size); } if(no){ printf("Err  %s: there is no list for amd64\n",label); bad++; continue; } snprintf(idx,300,LS"/%s.idx",s[i].id); snprintf(hf,300,LS"/%s.sha",s[i].id); i64 f=open(hf,O_CLOEXEC,0); if(f>=0){ read(f,old,64); close(f); } struct st st; if(!strcmp(old,sha)&&stat(idx,&st)>=0){ printf("Hit  %s\n",label); flush(); continue; }
    snprintf(gz,300,CACHE"/%s.gz",s[i].id); char*bh=field_of((char*)m,"Acquire-By-Hash"); if(!strcmp(bh,"yes")) snprintf(url,700,"%s/dists/%s/%s/binary-amd64/by-hash/SHA256/%s",s[i].uri,s[i].suite,s[i].comp,sha); else snprintf(url,700,"%s/dists/%s/%s",s[i].uri,s[i].suite,pth); free(bh); if((e=fetch(url,size,sha,gz,label))){ nospace|=!strcmp(e,"the disk is full"); printf("Err  %s: %s\n",label,e); bad++; continue; }
    if(tty()){ printf("\r%s  reading\033[K",label); flush(); } e=build(gz,idx); unlink(gz); if(tty()) printf("\r\033[K"); if(e){ nospace|=!strcmp(e,"the disk is full"); printf("Err  %s: %s\n",label,e); bad++; continue; } f=open(hf,O_WR|O_CREAT|O_TRUNC,0644); if(f>=0){ write(f,sha,64); close(f); } printf("Get  %s  %lld KB\n",label,size>>10); flush(); }
  free(m); free(kt); nx=-1; if(bad) snprintf(why,sizeof why,"%d of %d lists could not be updated. The old ones are still used",bad,n); return bad?-1:0; }
