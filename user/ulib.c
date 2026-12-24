#include "ulib.h"
char **environ; void __main(void){}
__asm__(".globl _ustart\n_ustart:\n xor %ebp,%ebp\n mov %rsp,%rcx\n and $-16,%rsp\n sub $32,%rsp\n call cstart\n");
void cstart(u64*s){ int c=s[0]; char**v=(char**)(s+1); environ=v+c+1; exit(main(c,v)); }
// Where every instruction is imitated, each repeat of rep costs time, so move 8 bytes at a time
void *memset(void*d,int c,u64 n){ void*r=d; u64 q=n>>3; n&=7; __asm__ volatile("rep stosq":"+D"(d),"+c"(q):"a"((u8)c*0x0101010101010101ULL):"memory"); __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return r; }
void *memcpy(void*d,const void*s,u64 n){ void*r=d; u64 q=n>>3; n&=7; __asm__ volatile("rep movsq":"+D"(d),"+S"(s),"+c"(q)::"memory"); __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }
void *memmove(void*d,const void*s,u64 n){ u8*a=d; const u8*b=s; if(a+8<=b||a==b||a>=b+n) return memcpy(d,s,n); if(a<b){ while(n--) *a++=*b++; return d; } while(n--) a[n]=b[n]; return d; }
int memcmp(const void*a,const void*b,u64 n){ const u8*x=a,*y=b; for(;n--;x++,y++) if(*x!=*y) return *x-*y; return 0; }
u64 strlen(const char*s){ u64 n=0; while(s[n]) n++; return n; }
int strcmp(const char*a,const char*b){ while(*a&&*a==*b) a++,b++; return (u8)*a-(u8)*b; }
static int lo(int c){ return c>='A'&&c<='Z'?c+32:c; }
int strcasecmp(const char*a,const char*b){ while(*a&&lo(*a)==lo(*b)) a++,b++; return lo((u8)*a)-lo((u8)*b); }
int strncmp(const char*a,const char*b,u64 n){ for(;n;n--,a++,b++){ if(*a!=*b) return (u8)*a-(u8)*b; if(!*a) break; } return 0; }
char *strcpy(char*d,const char*s){ char*r=d; while((*d++=*s++)); return r; }
char *strchr(const char*s,int c){ for(;;s++){ if(*s==(char)c) return (char*)s; if(!*s) return NULL; } }
char *strrchr(const char*s,int c){ const char*r=NULL; for(;*s;s++) if(*s==(char)c) r=s; return (char*)r; }
char *strstr(const char*h,const char*n){ u64 l=strlen(n); for(;;h++){ if(!strncmp(h,n,l)) return (char*)h; if(!*h) return NULL; } }
char *strdup(const char*s){ u64 n=strlen(s)+1; return memcpy(malloc(n),s,n); }
i64 atoi(const char*s){ i64 v=0; int n=0; while(*s==' ') s++; if(*s=='-') n=1,s++; else if(*s=='+') s++; while(*s>='0'&&*s<='9') v=v*10+*s++-'0'; return n?-v:v; }

// malloc: free lists for sizes that are powers of 2. Above 128KB it is left to mmap, and free gives it back to the OS at once
static void*fl[32]; static char*hp,*he; static int hlock;
static void lk(void){ while(__sync_lock_test_and_set(&hlock,1)) SC(24,0,0,0,0); }
void *malloc(u64 n){
  if(n>131056){ u64 l=(n+16+4095)&~4095ULL; i64 r=sys6(9,0,l,3,0x22,-1,0); if(r<0) return NULL; *(u64*)r=l; *(u64*)(r+8)=n; return (void*)(r+16); }
  int k=5; while((1ULL<<k)<n+16) k++; lk(); u64*p=fl[k];
  if(p) fl[k]=*(void**)(p+2); else { u64 s=1ULL<<k; if(!hp||hp+s>he){ u64 g=MAX(s,65536); i64 r=sys6(9,0,g,3,0x22,-1,0); if(r<0){ hlock=0; return NULL; } hp=(char*)r; he=hp+g; } p=(u64*)hp; hp+=s; p[0]=k; }
  p[1]=n; __sync_lock_release(&hlock); return p+2;
}
void free(void*v){ if(!v) return; u64*p=(u64*)v-2; if(p[0]>=4096){ SC(11,p,p[0],0,0); return; } lk(); int k=p[0]; p[2]=(u64)fl[k]; fl[k]=p; __sync_lock_release(&hlock); }
void *realloc(void*v,u64 n){ if(!v) return malloc(n); u64*p=(u64*)v-2,cap=p[0]>=4096?p[0]-16:(1ULL<<p[0])-16; if(n<=cap){ p[1]=n; return v; } void*q=malloc(n); if(q){ memcpy(q,v,p[1]); free(v); } return q; }

// printf: also used by the Windows layer, so it handles 32/64-bit sizes and floating point
static void num(void(*put)(void*,char),void*c,int*n,const char*s,int l,int w,int left,int zero,const char*pre){
  int p=strlen(pre),t=l+p; if(!left&&!zero) while(t<w) put(c,' '),t++,++*n; for(const char*q=pre;*q;q++) put(c,*q),++*n; if(!left&&zero) while(t<w) put(c,'0'),t++,++*n; for(int i=0;i<l;i++) put(c,s[i]),++*n; while(t<w) put(c,' '),t++,++*n; }
static int fdigits(double v,int prec,char*b){ // Fixed point notation (v>=0)
  int n=0; double r=0.5; for(int i=0;i<prec;i++) r/=10; v+=r; double e=1; int d=1; while(v/e>=10&&d<310) e*=10,d++;
  for(;d>0;d--){ int x=(int)(v/e); if(x>9) x=9; if(x<0) x=0; b[n++]='0'+x; v-=x*e; e/=10; } if(prec) b[n++]='.'; for(int i=0;i<prec;i++){ v*=10; int x=(int)v; if(x>9) x=9; b[n++]='0'+x; v-=x; } return n; }
int vfmt(void(*put)(void*,char),void*c,const char*f,va_list ap){
  int n=0;
  for(;*f;f++){
    if(*f!='%'){ put(c,*f); n++; continue; }
    int left=0,zero=0,w=0,p=-1,l=0,plus=0,alt=0; f++;
    for(;;f++){ if(*f=='-') left=1; else if(*f=='0') zero=1; else if(*f=='+') plus='+'; else if(*f==' ') plus=' '; else if(*f=='#') alt=1; else break; }
    if(*f=='*'){ w=__builtin_va_arg(ap,int); if(w<0) left=1,w=-w; f++; } else while(*f>='0'&&*f<='9') w=w*10+*f++-'0';
    if(*f=='.'){ f++; p=0; if(*f=='*'){ p=__builtin_va_arg(ap,int); f++; } else while(*f>='0'&&*f<='9') p=p*10+*f++-'0'; }
    for(;;f++){ if(*f=='l'||*f=='h'||*f=='z'||*f=='j'||*f=='t'||*f=='w'){ if(*f=='z'||*f=='j'||*f=='t'||(*f=='l'&&f[1]=='l')) l=2; else if(*f=='l'||*f=='w') l=MAX(l,1); } else if(*f=='I'){ if(f[1]=='6'){ l=2; f+=2; } else if(f[1]=='3') f+=2; else l=2; } else break; }
    char b[400],pre[4]={0}; int k=0; u64 v; int base=10;
    switch(*f){
    case 'c': b[0]=__builtin_va_arg(ap,int); num(put,c,&n,b,1,w,left,0,""); break;
    case 'S': l=1; /* fallthrough */
    case 's': if(l==1){ u16*s=__builtin_va_arg(ap,u16*); if(!s) s=(u16*)u"(null)"; while(s[k]&&k<399&&(p<0||k<p)) b[k]=s[k]<128?s[k]:'?',k++; num(put,c,&n,b,k,w,left,0,""); }
      else { char*s=__builtin_va_arg(ap,char*); if(!s) s="(null)"; while((p<0||k<p)&&s[k]) k++; num(put,c,&n,s,k,w,left,0,""); } break;
    case 'd': case 'i': { i64 d=l==2?__builtin_va_arg(ap,i64):__builtin_va_arg(ap,int); if(d<0) pre[0]='-'; else if(plus) pre[0]=plus; v=d<0?-(u64)d:(u64)d; goto pn; }
    case 'p': l=2; p=16; /* fallthrough */
    case 'x': case 'X': base=16; /* fallthrough */
    case 'o': if(*f=='o') base=8; /* fallthrough */
    case 'u': v=l==2?__builtin_va_arg(ap,u64):__builtin_va_arg(ap,u32); if(alt&&base==16&&v) pre[0]='0',pre[1]=*f;
    pn: { char t[70]; int m=0; const char*dg=*f=='X'||*f=='p'?"0123456789ABCDEF":"0123456789abcdef"; while(v) t[m++]=dg[v%base],v/=base; if(!m&&p!=0) t[m++]='0'; while(m<p&&m<66) t[m++]='0'; while(m) b[k++]=t[--m]; num(put,c,&n,b,k,w,left,zero&&p<0,pre); break; }
    case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': {
      double d=__builtin_va_arg(ap,double); if(d<0||(d==0&&1/d<0)) pre[0]='-',d=-d; else if(plus) pre[0]=plus; if(p<0) p=6; if(p>60) p=60;
      if(d!=d||d>1.7e308){ num(put,c,&n,d!=d?"nan":"inf",3,w,left,0,pre); break; }
      int ex=0; double m=d; if(m>0){ while(m>=10) m/=10,ex++; while(m<1) m*=10,ex--; } int e=*f=='e'||*f=='E',g=*f=='g'||*f=='G';
      if(g){ if(!p) p=1; char t[80]; fdigits(m,p-1,t); if(t[0]=='1'&&t[1]=='0') {} double r=0.5; for(int i=1;i<p;i++) r/=10; if(m+r>=10) m/=10,ex++; if(ex<-4||ex>=p) e=1,p--; else p=p-1-ex; }
      else if(e){ double r=0.5; for(int i=0;i<p;i++) r/=10; if(m+r>=10) m/=10,ex++; }
      k=fdigits(e?m:d,p,b); if(g&&!alt&&p>0){ while(b[k-1]=='0') k--; if(b[k-1]=='.') k--; }
      if(e){ b[k++]=*f<'a'?'E':'e'; b[k++]=ex<0?'-':'+'; if(ex<0) ex=-ex; if(ex>99) b[k++]='0'+ex/100; b[k++]='0'+ex/10%10; b[k++]='0'+ex%10; }
      num(put,c,&n,b,k,w,left,zero,pre); break; }
    case '%': put(c,'%'); n++; break; case 0: return n; default: put(c,*f); n++;
    }
  }
  return n;
}
struct sb { char*b; u64 n,max; }; static void sput(void*c,char x){ struct sb*s=c; if(s->n+1<s->max) s->b[s->n]=x; s->n++; }
int snprintf(char*b,u64 m,const char*f,...){ struct sb s={b,0,m}; va_list ap; __builtin_va_start(ap,f); vfmt(sput,&s,f,ap); __builtin_va_end(ap); if(m) b[MIN(s.n,m-1)]=0; return s.n; }
static char ob[8192]; static int on,werr;
void flush(void){ int o=0; while(o<on){ i64 r=write(1,ob+o,on-o); if(r==-4) continue; if(r<=0){ if(r!=-32) werr=r; break; } o+=r; } on=0; }
void putch(char c){ ob[on++]=c; if(on==sizeof ob) flush(); }
void outn(const void*p,u64 n){ const char*s=p; while(n--) putch(*s++); }
void puts_(const char*s){ outn(s,strlen(s)); }
static void oput(void*c,char x){ (void)c; putch(x); } static void eput(void*c,char x){ (void)c; write(2,&x,1); }
int printf(const char*f,...){ va_list ap; __builtin_va_start(ap,f); int n=vfmt(oput,NULL,f,ap); __builtin_va_end(ap); return n; }
int eprintf(const char*f,...){ flush(); va_list ap; __builtin_va_start(ap,f); int n=vfmt(eput,NULL,f,ap); __builtin_va_end(ap); return n; }
void exit(int c){ flush(); if(werr){ int e=werr; werr=0; eprintf("write error: %s\n",e==-28?"no space left on the disk":e==-5?"disk error":"the output could not be written"); if(!c) c=1; } exit_now(c); for(;;); }
char *getenv(const char*n){ u64 l=strlen(n); for(char**e=environ;*e;e++) if(!strncmp(*e,n,l)&&(*e)[l]=='=') return *e+l+1; return NULL; }
__asm__(".globl sigrest\nsigrest: mov $15,%eax\n syscall\n"); void sigrest(void);
void sigset(int s,void*h){ u64 a[4]={(u64)h,0x04000000,(u64)sigrest,0}; SC(13,s,a,0,8); }
int tty_raw(struct tio*s,int on_){ if(!on_) return ioctl(0,0x5402,s); if(ioctl(0,0x5401,s)<0) return -1; struct tio t=*s; t.l&=~(2|8|1); t.i&=~0x100; t.cc[6]=1; t.cc[5]=0; return ioctl(0,0x5402,&t); }
const char *errstr(i64 e){ switch(-e){ case 1: return "Operation not permitted"; case 2: return "No such file or directory"; case 3: return "No such process"; case 8: return "Exec format error"; case 9: return "Bad file descriptor"; case 12: return "Out of memory"; case 13: return "Permission denied"; case 16: return "Busy"; case 17: return "File exists"; case 20: return "Not a directory"; case 21: return "Is a directory"; case 22: return "Invalid argument"; case 28: return "No space left"; case 38: return "Not implemented"; case 39: return "Directory not empty"; case 40: return "Too many symbolic links"; } static char b[24]; snprintf(b,24,"error %d",(int)-e); return b; }
char *readline_fd(int fd,int*len){ static char b[4096]; static int n,p,cf=-1; if(cf!=fd) n=p=0,cf=fd; char*o=NULL; int k=0,cap=0; for(;;){ if(p==n){ n=read(fd,b,sizeof b); p=0; if(n<=0){ n=0; break; } } if(k+2>cap) o=realloc(o,cap=cap?cap*2:128); o[k++]=b[p]; if(b[p++]=='\n') break; } if(!k){ free(o); return NULL; } o[k]=0; if(len) *len=k; return o; }
char *slurp(int fd,u64*len){ u64 n=0,cap=8192; char*b=malloc(cap); for(;;){ if(n+4097>cap){ char*q=realloc(b,cap*=2); if(!q){ eprintf("out of memory\n"); exit(1); } b=q; } i64 r=read(fd,b+n,cap-n-1); if(r<=0) break; n+=r; } b[n]=0; if(len) *len=n; return b; }
u64 now_ms(void){ u64 t[2]; SC(228,1,t,0,0); return t[0]*1000+t[1]/1000000; }
int glob_match(const char*p,const char*s){
  for(;*p;p++){ if(*p=='*'){ while(*p=='*') p++; if(!*p) return 1; for(;*s;s++) if(glob_match(p,s)) return 1; return glob_match(p,s); }
    if(!*s) return 0; if(*p=='?'){ s++; continue; }
    if(*p=='['&&strchr(p+1,']')){ int neg=p[1]=='!'||p[1]=='^',ok=0; p+=1+neg; do { if(p[1]=='-'&&p[2]&&p[2]!=']'){ if(*s>=*p&&*s<=p[2]) ok=1; p+=3; } else ok|=*p++==*s; } while(*p&&*p!=']'); if(ok==neg) return 0; s++; continue; }
    if(*p=='\\'&&p[1]) p++; if(*p!=*s++) return 0; }
  return !*s;
}
void sort_ptrs(char**a,int n,int(*c)(const char*,const char*)){ // Stable merge sort
  if(n<2) return; int m=n/2; sort_ptrs(a,m,c); sort_ptrs(a+m,n-m,c); char**t=malloc(n*8); int i=0,j=m,k=0; while(i<m&&j<n) t[k++]=c(a[j],a[i])<0?a[j++]:a[i++]; while(i<m) t[k++]=a[i++]; while(j<n) t[k++]=a[j++]; memcpy(a,t,n*8); free(t); }
