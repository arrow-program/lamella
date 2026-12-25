// Users and passwords
#include "acct.h"
#include "net.h"
static char*rd(const char*p){ i64 f=open(p,O_CLOEXEC,0); if(f<0) return strdup(""); u64 n; char*b=slurp(f,&n); close(f); return b; }
static const char*wr(const char*p,const char*d,u32 mode){   // All or nothing
  char t[64]; snprintf(t,64,"%s.new",p); unlink(t); i64 f=open(t,O_WR|O_CREAT|O_TRUNC|O_CLOEXEC,mode); if(f<0) return f==-13||f==-1?"only root can change users (use sudo)":"cannot write in /etc"; i64 n=strlen(d); int bad=write(f,d,n)!=n; close(f); if(!bad) bad=rename(t,p)<0; if(bad) unlink(t); return bad?"cannot write in /etc":NULL; }
static char*fld(const char*l,int k,char*o,int n){ while(k--){ while(*l&&*l!=':'&&*l!='\n') l++; if(*l==':') l++; } int i=0; for(;*l&&*l!=':'&&*l!='\n';l++) if(i<n-1) o[i++]=*l; o[i]=0; return o; }
static char*row(char*b,const char*name){ int n=strlen(name); for(char*p=b;p&&*p;p=strchr(p,'\n'),p=p?p+1:p) if(!strncmp(p,name,n)&&p[n]==':') return p; return NULL; }
static char*swap(char*b,const char*name,const char*to){   // Replaces the line of name. to=NULL: takes it away, not there: adds it
  char*p=row(b,name),*e=p?strchr(p,'\n'):NULL; int l=strlen(b),t=to?strlen(to):0; char*o=malloc(l+t+3); int a=p?p-b:l; memcpy(o,b,a); if(!p&&a&&o[a-1]!='\n') o[a++]='\n'; if(to){ memcpy(o+a,to,t); a+=t; o[a++]='\n'; } if(e) strcpy(o+a,e+1); else o[a]=0; return o; }
static void fill(const char*l,struct acct*a){ char t[16]; fld(l,0,a->name,33); a->uid=atoi(fld(l,2,t,16)); a->gid=atoi(fld(l,3,t,16)); fld(l,4,a->full,64); char*c=strchr(a->full,','); if(c) *c=0; fld(l,5,a->home,128); fld(l,6,a->shell,64); if(!a->shell[0]) strcpy(a->shell,"/bin/sh"); if(!a->home[0]) strcpy(a->home,"/"); }
int ac_find(const char*name,i64 uid,struct acct*a){ char*b=rd("/etc/passwd"); int r=-1; for(char*p=b;p&&*p&&r;p=strchr(p,'\n'),p=p?p+1:p){ struct acct x; fill(p,&x); if(x.name[0]&&(name?!strcmp(name,x.name):uid==x.uid)){ if(a) *a=x; r=0; } } free(b); return r; }
int ac_list(struct acct*a,int max){ char*b=rd("/etc/passwd"); int n=0; for(char*p=b;p&&*p&&n<max;p=strchr(p,'\n'),p=p?p+1:p){ struct acct x; fill(p,&x); if(x.name[0]&&x.uid>=1000&&x.uid<60000) a[n++]=x; } free(b); return n; }
static int listed(const char*l,const char*name){ int n=strlen(name); while(*l&&*l!='\n'){ const char*e=l; while(*e&&*e!=','&&*e!='\n') e++; if(e-l==n&&!strncmp(l,name,n)) return 1; l=*e==','?e+1:e; } return 0; }
static const char*members(const char*l){ for(int k=3;k&&*l&&*l!='\n';l++) if(*l==':') k--; return l; }
int ac_in(const char*name,const char*g){ char*b=rd("/etc/group"),*p=row(b,g); int r=p&&listed(members(p),name); free(b); return r; }
int ac_group(const char*name,i64 gid,char*o){ char*b=rd("/etc/group"),n[33],t[16]; int r=-1; for(char*p=b;p&&*p&&r<0;p=strchr(p,'\n'),p=p?p+1:p){ fld(p,0,n,33); i64 g=atoi(fld(p,2,t,16)); if(name?!strcmp(name,n):g==gid){ r=g; if(o) strcpy(o,n); } } free(b); return r; }
int ac_auto(char*name){ char*b=rd("/etc/login"); int r=!strncmp(b,"auto ",5); name[0]=0; if(r){ int i=0; for(char*p=b+5;*p>' '&&i<32;) name[i++]=*p++; name[i]=0; struct acct a; r=!ac_find(name,0,&a); } free(b); return r; }

// ---- Passwords: SHA-512 many times over ($6$), so that guessing is slow ----
void ac_crypt(const char*pw,const char*set,char out[128]){
  static const char it[]="./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"; char salt[17]; int sn=0,kn=MIN(strlen(pw),128); const char*s=set+3; while(*s&&*s!='$'&&sn<16) salt[sn++]=*s++; salt[sn]=0;
  static u8 b[17000]; u8 A[64],B[64],P[128],S[16],t[64]; int n=0; sha512((void*)pw,kn,(void*)salt,sn,(void*)pw,kn,B);
#define ADD(p,l) (memcpy(b+n,p,l),n+=(l))
  ADD(pw,kn); ADD(salt,sn); for(int k=kn;k>0;k-=64) ADD(B,MIN(k,64)); for(int k=kn;k;k>>=1) if(k&1) ADD(B,64); else ADD(pw,kn); sha512(b,n,b,0,b,0,A);
  n=0; for(int k=0;k<kn;k++) ADD(pw,kn); sha512(b,n,b,0,b,0,t); for(int k=0;k<kn;k++) P[k]=t[k&63]; n=0; for(int k=0;k<16+A[0];k++) ADD(salt,sn); sha512(b,n,b,0,b,0,t); memcpy(S,t,sn);
  for(int r=0;r<5000;r++){ n=0; if(r&1) ADD(P,kn); else ADD(A,64); if(r%3) ADD(S,sn); if(r%7) ADD(P,kn); if(r&1) ADD(A,64); else ADD(P,kn); sha512(b,n,b,0,b,0,A); }
  char*o=out+snprintf(out,32,"$6$%s$",salt); int x=0,y=21,z=42; for(int i=0;i<21;i++){ u32 v=A[x]<<16|A[y]<<8|A[z]; for(int k=0;k<4;k++,v>>=6) *o++=it[v&63]; int q=x; x=y+1; y=z+1; z=q+1; } u32 v=A[63]; *o++=it[v&63]; *o++=it[v>>6]; *o=0; memset(b,0,sizeof b); memset(P,0,sizeof P); }
void ac_hash(const char*pw,char o[128]){ if(!*pw){ *o=0; return; } u8 r[16]; char s[24]="$6$"; SC(318,r,16,0,0); for(int i=0;i<16;i++) s[3+i]="./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"[r[i]&63]; s[19]=0; ac_crypt(pw,s,o); }
static int secret(const char*name,char h[128]){ char*b=rd("/etc/shadow"),*p=row(b,name); if(p) fld(p,1,h,128); memset(b,0,strlen(b)); free(b); return p?0:-1; }
int ac_open(const char*n){ char h[128]; return !secret(n,h)&&!h[0]; }
int ac_check(const char*n,const char*pw){ char h[128],o[128]; if(secret(n,h)||h[0]=='!'||h[0]=='*'){ ac_crypt(pw,"$6$lamella",o); return 0; } if(!h[0]) return 1; if(strncmp(h,"$6$",3)||strlen(pw)>128) return 0; ac_crypt(pw,h,o); return !ct_diff(o,h,128<strlen(h)+1?128:strlen(h)+1); }   // Takes as long for a user that does not exist

// ---- Changes ----
const char*ac_bad(const char*n){ int l=strlen(n); if(!l) return "a name is needed"; if(l>32) return "the name is too long"; for(int i=0;i<l;i++) if(!((n[i]>='a'&&n[i]<='z')||n[i]=='_'||(i&&((n[i]>='0'&&n[i]<='9')||n[i]=='-')))) return "use small letters a-z, then also 0-9, - and _"; return ac_find(n,0,NULL)?ac_group(n,0,NULL)<0?NULL:"this name is used by the system":"this name is already used"; }
static const char*setline(const char*f,const char*name,const char*to,u32 mode){ char*b=rd(f),*o=swap(b,name,to); const char*e=wr(f,o,mode); memset(b,0,strlen(b)); memset(o,0,strlen(o)); free(b); free(o); return e; }
static const char*member(const char*g,int gid,const char*name,int on){
  char*b=rd("/etc/group"),*p=row(b,g),l[1024]; int n=0; if(p){ const char*m=members(p); n=MIN(m-p,200); memcpy(l,p,n); int any=0; while(*m&&*m!='\n'){ const char*e=m; while(*e&&*e!=','&&*e!='\n') e++; if((e-m!=(i64)strlen(name)||strncmp(m,name,e-m))&&n+(e-m)<900){ if(any++) l[n++]=','; memcpy(l+n,m,e-m); n+=e-m; } m=*e==','?e+1:e; } if(on) n+=snprintf(l+n,40,"%s%s",any?",":"",name); l[n]=0; } else snprintf(l,1024,"%s:x:%d:%s",g,gid,on?name:""); free(b); return setline("/etc/group",g,l,0644); }
const char*ac_admin(const char*n,int on){ return member("sudo",27,n,on); }
const char*ac_pass(const char*n,const char*h){ char l[256]; u64 t; SC(201,&t,0,0,0); snprintf(l,256,"%s:%s:%d:0:99999:7:::",n,h,(int)(t/86400)); return setline("/etc/shadow",n,l,0600); }
const char*ac_setauto(const char*n){ char b[48]=""; if(n&&*n) snprintf(b,48,"auto %s\n",n); return wr("/etc/login",b,0644); }
static void own(const char*p,u32 u,u32 g){ struct st s; if(lstat(p,&s)<0) return; SC(94,p,u,g,0); if(!ISDIR(s.mode)) return; i64 f=open(p,0200000|O_CLOEXEC,0),m; if(f<0) return; char b[2048]; while((m=getdents(f,b,2048))>0) for(i64 q=0;q<m;){ struct dent*e=(void*)(b+q); q+=e->len; if(strcmp(e->name,".")&&strcmp(e->name,"..")){ char x[1024]; if(snprintf(x,1024,"%s/%s",p,e->name)<1024) own(x,u,g); } } close(f); }
const char*ac_add(const char*n,const char*full,const char*hash,int admin){
  const char*e=ac_bad(n); if(e) return e; struct acct a[AC_MAX],r; int k=ac_list(a,AC_MAX); if(k==AC_MAX) return "there are too many users"; char h[64],l[300]; snprintf(h,64,"/home/%s",n); struct st s; u32 uid=1000; for(int i=0;i<k;i++) uid=MAX(uid,a[i].uid+1); int had=stat(h,&s)>=0&&ISDIR(s.mode); if(had&&s.uid>=1000&&s.uid<60000&&ac_find(NULL,s.uid,NULL)) uid=s.uid;   // The home from before the system files were reset: take it over
  if((e=ac_pass(n,hash))) return e; snprintf(l,300,"%s:x:%u:",n,uid); if((e=setline("/etc/group",n,l,0644))) return e; if((admin||!k)&&(e=ac_admin(n,1))) return e; mkdir(h,0700); SC(94,h,uid,uid,0);
  if(!k){   // The first one. Until now /home was the home of root: the files in it now belong to this user
    static char q[256][256]; int m=0; i64 f=open("/home",0200000|O_CLOEXEC,0),z; char b[2048]; while(f>=0&&(z=getdents(f,b,2048))>0) for(i64 o=0;o<z;){ struct dent*d=(void*)(b+o); o+=d->len; char x[320]; snprintf(x,320,"/home/%s",d->name); if(m<256&&strcmp(d->name,".")&&strcmp(d->name,"..")&&strcmp(d->name,n)&&lstat(x,&s)>=0&&!s.uid) strcpy(q[m++],d->name); } if(f>=0) close(f);
    for(int i=0;i<m;i++){ char x[320],y[400]; snprintf(x,320,"/home/%s",q[i]); snprintf(y,400,"%s/%s",h,q[i]); if(lstat(y,&s)<0&&rename(x,y)>=0) own(y,uid,uid); }
    mkdir("/root",0700); if(!ac_find("root",0,&r)&&!strcmp(r.home,"/home")) setline("/etc/passwd","root","root:x:0:0:root:/root:/bin/sh",0644); }
  char fn[64]; int i=0; for(;full&&full[i]&&i<63;i++) fn[i]=full[i]==':'||full[i]==','||(u8)full[i]<' '?' ':full[i]; fn[i]=0; snprintf(l,300,"%s:x:%u:%u:%s:%s:/bin/sh",n,uid,uid,fn,h); return setline("/etc/passwd",n,l,0644); }   // Last, so that a half made user cannot sign in
const char*ac_del(const char*n,int home){
  struct acct a[AC_MAX]; int k=ac_list(a,AC_MAX),me=-1,adm=0; for(int i=0;i<k;i++) if(!strcmp(a[i].name,n)) me=i; else adm+=ac_in(a[i].name,"sudo"); if(me<0) return "there is no such user"; if(k>1&&!adm) return "this is the only administrator";
  char w[33]; const char*e=setline("/etc/passwd",n,NULL,0644); if(e) return e; setline("/etc/shadow",n,NULL,0600); setline("/etc/group",n,NULL,0644); ac_admin(n,0); if(ac_auto(w)==0&&!strcmp(w,n)) ac_setauto(NULL); if(home&&!strncmp(a[me].home,"/home/",6)&&fork()==0){ char*v[]={"rm","-rf",a[me].home,NULL}; execve("/bin/rm",v,environ); exit_now(1); } return NULL; }

const char*host_bad(const char*n){ int l=strlen(n); if(!l||l>63) return "the name of the computer needs 1 to 63 letters"; for(int i=0;i<l;i++) if(!((n[i]>='a'&&n[i]<='z')||(n[i]>='0'&&n[i]<='9')||(n[i]=='-'&&i&&i<l-1))) return "for the computer use a-z, 0-9 and -"; return NULL; }
const char*host_set(const char*n){ const char*e=host_bad(n); if(e) return e; if(SC(107,0,0,0,0)) return "only root can change the name (use sudo)"; char b[80]; snprintf(b,80,"%s\n",n); if((e=wr("/etc/hostname",b,0644))) return e; char*h=rd("/etc/hosts"),*q=strchr(h,'\n'); char o[100]; snprintf(o,100,"127.0.0.1\tlocalhost %s\n",n); if(!strncmp(h,"127.0.0.1\tlocalhost",19)&&q){ char*z=malloc(strlen(h)+100); strcpy(z,o); strcpy(z+strlen(z),q+1); wr("/etc/hosts",z,0644); free(z); } free(h); return SC(170,n,strlen(n),0,0)<0?"the name could not be set":NULL; }

// ---- Becoming a user ----
int ac_become(const struct acct*a){ u32 g[32]; int n=0; g[n++]=a->gid; char*b=rd("/etc/group"),t[16]; for(char*p=b;p&&*p&&n<32;p=strchr(p,'\n'),p=p?p+1:p) if(listed(members(p),a->name)) g[n++]=atoi(fld(p,2,t,16)); free(b); return SC(116,n,g,0,0)<0||SC(106,a->gid,0,0,0)<0||SC(105,a->uid,0,0,0)<0?-1:0; }
char**ac_env(const struct acct*a){ static char s[6][160]; static char*e[24]; int n=0; snprintf(s[0],160,"HOME=%s",a->home); snprintf(s[1],160,"USER=%s",a->name); snprintf(s[2],160,"LOGNAME=%s",a->name); snprintf(s[3],160,"SHELL=%s",a->shell); for(int i=0;i<4;i++) e[n++]=s[i]; e[n++]="PATH=" PATH_; e[n++]="LANG=C.UTF-8"; e[n++]="PS1="; char*t=getenv("TERM"); snprintf(s[4],160,"TERM=%s",t?t:"linux"); e[n++]=s[4]; char*z=rd("/etc/TZ"); snprintf(s[5],100,"TZ=%s",*z?z:"JST-9"); free(z); if((z=strchr(s[5],'\n'))) *z=0; e[n++]=s[5]; e[n]=NULL; return e; }
int ac_line(int fd,char*b,int n){ int i=0; char c; i64 r; while((r=read(fd,&c,1))==1&&c!='\n') if(i<n-1) b[i++]=c; b[i]=0; return r<=0&&!i?-1:i; }
int ac_prompt(int fd,const char*q,char*b,int n,int show){
  struct tio t,u; write(fd,q,strlen(q)); if(ioctl(fd,0x5401,&t)<0) return ac_line(fd,b,n); u=t; u.l&=~013; ioctl(fd,0x5402,&u); int i=0; char c; for(;;){ if(read(fd,&c,1)!=1||c==3||(c==4&&!i)){ i=-1; break; } if(c=='\r'||c=='\n') break; if(c==127||c==8){ if(i){ i--; if(show) write(fd,"\b \b",3); } continue; } if(c==21){ while(i) i--,show&&write(fd,"\b \b",3); continue; } if((u8)c>=' '&&i<n-1){ b[i++]=c; if(show) write(fd,&c,1); } }
  b[MAX(i,0)]=0; ioctl(fd,0x5402,&t); write(fd,"\n",1); return i; }
