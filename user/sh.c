// The Lamella shell: pipes, redirects, && || ; &, if/while/until/for/case, functions, ( ) { }, $(...), $((...)), ${v:-x}, glob, history, completion
#include "ulib.h"
struct var { char*n,*v; int ex; struct var*next; }; static struct var*vars;
struct node; struct fn { char*n; struct node*b; struct fn*next; }; static struct fn*fns;
static int last,inter,brk,cont,ret,lastbg; static char**pos; static int npos;
static char*getv(const char*n){ static char b[24]; if(n[0]=='?'&&!n[1]){ snprintf(b,24,"%d",last); return b; } if(n[0]=='$'&&!n[1]){ snprintf(b,24,"%d",(int)getpid()); return b; } if(n[0]=='!'&&!n[1]){ snprintf(b,24,"%d",lastbg); return b; } if(n[0]=='#'&&!n[1]){ snprintf(b,24,"%d",npos-1); return b; }
  if(*n>='0'&&*n<='9'){ int k=atoi(n); return k<npos?pos[k]:NULL; } for(struct var*v=vars;v;v=v->next) if(!strcmp(v->n,n)) return v->v; return NULL; }
static void setv_(const char*n,const char*x,int ex){ for(struct var*v=vars;v;v=v->next) if(!strcmp(v->n,n)){ if(x){ char*o=v->v; v->v=strdup(x); free(o); } if(ex) v->ex=1; return; } struct var*v=malloc(sizeof*v); v->n=strdup(n); v->v=strdup(x?x:""); v->ex=ex; v->next=vars; vars=v; }
static void setv(const char*n,const char*x,int ex){ int o=m_tmp; m_tmp=0; setv_(n,x,ex); m_tmp=o; }   // Variables outlive the turn of a loop
static void unsetv(const char*n){ for(struct var**p=&vars;*p;p=&(*p)->next) if(!strcmp((*p)->n,n)){ *p=(*p)->next; return; } }
static char**mkenv(void){ int n=0; for(struct var*v=vars;v;v=v->next) n+=v->ex; char**e=malloc((n+1)*8); n=0; for(struct var*v=vars;v;v=v->next) if(v->ex){ char*s=malloc(strlen(v->n)+strlen(v->v)+2); strcpy(s,v->n); strcpy(s+strlen(s),"="); strcpy(s+strlen(s),v->v); e[n++]=s; } e[n]=NULL; return e; }

// ---- String buffer ----
struct buf { char*b; int n,cap; }; static void bp(struct buf*b,char c){ if(b->n+2>b->cap) b->b=realloc(b->b,b->cap=b->cap?b->cap*2:64); b->b[b->n++]=c; b->b[b->n]=0; } static void bs(struct buf*b,const char*s){ while(*s) bp(b,*s++); }
// ---- Lexer: words are cut out with their quotes, and expanded when they run ----
enum { WORD=1,OP,END,NL }; static const char*src; static int tk; static char*tv; static int incomplete,serr; static char*hdq[8]; static struct redir*hdr[8]; static int nhd;
struct redir { int fd,type; char*w; struct redir*next; };   // type: 0 < , 1 > , 2 >> , 3 >& , 4 heredoc
struct node { int t; char**w; int nw; struct redir*r; struct node*a,*b,*c,*next; char*name; };
enum { CMD,PIPE,AND,OR,SEQ,BG,IF,WHILE,UNTIL,FOR,SUB,GRP,FUNC,NOT,CASE,ITEM };
static int skipq(const char*s){ // Length of a block of quotes or $(...)
  if(*s=='\\') return s[1]?2:1; if(*s=='\''){ const char*e=strchr(s+1,'\''); if(!e){ incomplete=1; return strlen(s); } return e-s+1; }
  if(*s=='"'){ int i=1; while(s[i]&&s[i]!='"'){ if(s[i]=='\\'&&s[i+1]) i+=2; else if(s[i]=='$'&&s[i+1]=='(') i+=skipq(s+i); else i++; } if(!s[i]){ incomplete=1; return i; } return i+1; }
  if(*s=='`'){ const char*e=strchr(s+1,'`'); if(!e){ incomplete=1; return strlen(s); } return e-s+1; }
  if(*s=='$'&&(s[1]=='('||s[1]=='{')){ char o=s[1],c=o=='('?')':'}'; int d=1,i=2; while(s[i]&&d){ if(s[i]==o) d++,i++; else if(s[i]==c) d--,i++; else if(s[i]=='\''||s[i]=='"'||s[i]=='\\') i+=skipq(s+i); else i++; } if(d) incomplete=1; return i; } return 1; }
static void heredocs(void){ for(int i=0;i<nhd;i++){ struct buf b={0}; bs(&b,""); int q=*hdq[i]=='\''||*hdq[i]=='"'; char*e=hdq[i]; if(q){ e=strdup(e+1); e[strlen(e)-1]=0; } bp(&b,q?'\'':'"'); for(;;){ if(!*src){ incomplete=1; break; } const char*l=src; while(*src&&*src!='\n') src++; int n=src-l; if(*src) src++; if(n==(int)strlen(e)&&!strncmp(l,e,n)) break; for(int k=0;k<n;k++){ if(!q&&l[k]=='"') bp(&b,'\\'); bp(&b,l[k]); } bp(&b,'\n'); } bp(&b,q?'\'':'"'); hdr[i]->w=b.b; } nhd=0; }
static void next(void){
  for(;;){ while(*src==' '||*src=='\t'||*src=='\r'||(*src=='\\'&&src[1]=='\n')) src+=*src=='\\'?2:1; if(*src=='#') while(*src&&*src!='\n') src++; else break; }
  if(!*src){ if(nhd) incomplete=1; tk=END; tv=""; return; } if(*src=='\n'){ src++; if(nhd) heredocs(); tk=NL; tv="\n"; return; }
  static const char*ops[]={"&&","||",";;","<<",">>",">&","<&","|","&",";","<",">","(",")",NULL}; for(int i=0;ops[i];i++) if(!strncmp(src,ops[i],strlen(ops[i]))){ tk=OP; tv=(char*)ops[i]; src+=strlen(ops[i]); return; }
  const char*s=src; while(*src&&!strchr(" \t\r\n|&;<>()",*src)) src+=skipq(src); int n=src-s; tv=malloc(n+1); memcpy(tv,s,n); tv[n]=0; tk=WORD; }
static int isop(const char*s){ return tk==OP&&!strcmp(tv,s); } static int isw(const char*s){ return tk==WORD&&!strcmp(tv,s); }
static void err(void){ if(tk==END) incomplete=1; else if(!serr){ serr=1; eprintf("sh: syntax error near '%s'\n",tk==NL?"newline":tv); } }
static void nls(void){ while(tk==NL) next(); }
static struct node*list(void); static struct node*mk(int t){ struct node*n=malloc(sizeof*n); memset(n,0,sizeof*n); n->t=t; return n; }
static void want(const char*w){ if(isw(w)||isop(w)) next(); else err(); }
static int redir(struct node*n){
  int fd=-1; if(tk==WORD&&tv[0]>='0'&&tv[0]<='9'&&!tv[1]&&(*src=='<'||*src=='>')){ fd=tv[0]-'0'; next(); } if(tk!=OP) return 0; int t=isop("<")?0:isop(">")?1:isop(">>")?2:isop(">&")||isop("<&")?3:isop("<<")?4:-1; if(t<0) return 0; if(fd<0) fd=t==0||t==4||isop("<&")?0:1; next(); if(tk!=WORD){ err(); return 0; }
  struct redir*r=malloc(sizeof*r),**p=&n->r; while(*p) p=&(*p)->next; r->fd=fd; r->type=t; r->w=tv; r->next=NULL; *p=r; if(t==4&&nhd<8){ hdq[nhd]=tv; hdr[nhd++]=r; } next(); return 1; }
static void addw(struct node*n,char*w){ n->w=realloc(n->w,(n->nw+2)*8); n->w[n->nw++]=w; n->w[n->nw]=NULL; }
static struct node*ifn(void){ struct node*n=mk(IF); n->a=list(); want("then"); n->b=list(); if(isw("elif")){ next(); n->c=ifn(); return n; } if(isw("else")){ next(); n->c=list(); } want("fi"); return n; }
static struct node*command(void){
  struct node*n; 
  if(isw("if")){ next(); n=ifn(); } else if(isw("while")||isw("until")){ n=mk(isw("while")?WHILE:UNTIL); next(); n->a=list(); want("do"); n->b=list(); want("done"); }
  else if(isw("for")){ next(); n=mk(FOR); n->name=tv; next(); nls(); if(isw("in")){ next(); while(tk==WORD) addw(n,tv),next(); } else addw(n,"\"$@\""); if(isop(";")) next(); nls(); want("do"); n->b=list(); want("done"); }
  else if(isw("case")){ next(); n=mk(CASE); n->name=tv; next(); nls(); want("in"); nls(); struct node**p=&n->a; while(!isw("esac")&&!serr&&tk!=END){ struct node*i=mk(ITEM); if(isop("(")) next(); while(tk==WORD){ addw(i,tv); next(); if(isop("|")) next(); } want(")"); i->a=list(); if(isop(";;")) next(); nls(); *p=i; p=&i->next; } want("esac"); }
  else if(isop("(")){ next(); n=mk(SUB); n->a=list(); want(")"); } else if(isw("{")){ next(); n=mk(GRP); n->a=list(); want("}"); }
  else { n=mk(CMD); for(;;){ if(redir(n)) continue; if(tk!=WORD) break; addw(n,tv); next(); if(n->nw==1&&isop("(")){ next(); want(")"); nls(); struct node*f=mk(FUNC); f->name=n->w[0]; f->a=command(); return f; } } if(!n->nw&&!n->r) err(); return n; }
  while(redir(n)); return n; }
static struct node*pipeline(void){ int neg=0; if(isw("!")) neg=1,next(); struct node*n=command(); if(isop("|")){ struct node*p=mk(PIPE),**q=&p->a; *q=n; q=&n->next; while(isop("|")){ next(); nls(); struct node*c=command(); *q=c; q=&c->next; } n=p; } if(neg){ struct node*x=mk(NOT); x->a=n; return x; } return n; }
static struct node*andor(void){ struct node*n=pipeline(); while(isop("&&")||isop("||")){ struct node*x=mk(isop("&&")?AND:OR); next(); nls(); x->a=n; x->b=pipeline(); n=x; } return n; }
static struct node*list(void){ struct node*r=NULL; nls(); while(!serr&&!incomplete&&tk!=END&&!isop(")")&&!isop(";;")&&!isw("then")&&!isw("else")&&!isw("elif")&&!isw("fi")&&!isw("do")&&!isw("done")&&!isw("}")&&!isw("esac")){
    struct node*n=andor(); if(isop("&")){ struct node*b=mk(BG); b->a=n; n=b; next(); } else if(isop(";")) next(); else if(tk!=NL&&tk!=END&&!isop(")")&&!isop(";;")){ if(!isw("}")) err(); } nls(); if(r){ struct node*s=mk(SEQ); s->a=r; s->b=n; r=s; } else r=n; } return r; }

// ---- Expansion ----
static int run(struct node*); static int runstr(const char*);
struct words { char**w; int n; }; static void wadd(struct words*o,char*s){ o->w=realloc(o->w,(o->n+2)*8); o->w[o->n++]=s; o->w[o->n]=NULL; }
static char*capture(const char*s,int n){ int p[2]; flush(); pipe(p); char*c=malloc(n+1); memcpy(c,s,n); c[n]=0; i64 k=fork(); if(!k){ inter=0; close(p[0]); dup2(p[1],1); close(p[1]); exit(runstr(c)); } close(p[1]); u64 l; char*o=slurp(p[0],&l); close(p[0]); int st; waitpid(k,&st,0); last=st>>8&255; while(l&&o[l-1]=='\n') o[--l]=0; free(c); return o; }
static const char*ax; static i64 aexp(int); static void asp(void){ while(*ax==' '||*ax=='\n') ax++; }
static i64 aprim(void){ asp(); if(*ax=='('){ ax++; i64 v=aexp(0); asp(); if(*ax==')') ax++; return v; } if(*ax=='-'){ ax++; return -aprim(); } if(*ax=='!'){ ax++; return !aprim(); } if(*ax=='~'){ ax++; return ~aprim(); } if(*ax=='+'){ ax++; return aprim(); }
  if(*ax=='$') ax++; if(*ax>='0'&&*ax<='9'){ i64 v=0; if(*ax=='0'&&(ax[1]|32)=='x'){ ax+=2; for(;;ax++){ int c=*ax|32; if(*ax>='0'&&*ax<='9') v=v*16+*ax-'0'; else if(c>='a'&&c<='f') v=v*16+c-'a'+10; else break; } return v; } while(*ax>='0'&&*ax<='9') v=v*10+*ax++-'0'; return v; }
  char n[64]; int k=0; while(((*ax|32)>='a'&&(*ax|32)<='z')||*ax=='_'||(*ax>='0'&&*ax<='9')){ if(k<63) n[k++]=*ax; ax++; } n[k]=0; if(!k){ if(*ax) ax++; return 0; } asp(); if(*ax=='='&&ax[1]!='='){ ax++; i64 v=aexp(0); char b[24]; snprintf(b,24,"%lld",v); setv(n,b,0); return v; } char*v=getv(n); return v?atoi(v):0; }
static i64 aexp(int lv){ static const struct { char o[3]; int p; } t[]={{"||",1},{"&&",2},{"==",6},{"!=",6},{"<=",7},{">=",7},{"<<",8},{">>",8},{"|",3},{"^",4},{"&",5},{"<",7},{">",7},{"+",9},{"-",9},{"*",10},{"/",10},{"%",10}}; i64 a=aprim();
  for(;;){ asp(); int i; for(i=0;i<18;i++) if(!strncmp(ax,t[i].o,strlen(t[i].o))) break; if(i==18||t[i].p<=lv) return a; ax+=strlen(t[i].o); i64 b=aexp(t[i].p); switch(i){ case 0: a=a||b; break; case 1: a=a&&b; break; case 2: a=a==b; break; case 3: a=a!=b; break; case 4: a=a<=b; break; case 5: a=a>=b; break; case 6: a<<=b; break; case 7: a>>=b; break; case 8: a|=b; break; case 9: a^=b; break; case 10: a&=b; break; case 11: a=a<b; break; case 12: a=a>b; break; case 13: a+=b; break; case 14: a-=b; break; case 15: a*=b; break; case 16: a=b?a/b:0; break; case 17: a=b?a%b:0; break; } } }
static char*ex1(const char*s);
// Reads one $... and returns its value. *len gets the number of characters used
static char*dollar(const char*s,int*len){
  if(s[1]=='('&&s[2]=='('){ int n=skipq(s); *len=n; char*c=malloc(n); memcpy(c,s+3,n-5); c[n-5]=0; char*x=ex1(c); const char*sv=ax; ax=x; i64 v=aexp(0); ax=sv; char*b=malloc(24); snprintf(b,24,"%lld",v); return b; }
  if(s[1]=='('){ int n=skipq(s); *len=n; return capture(s+2,n-3); }
  if(s[1]=='{'){ int n=skipq(s); *len=n; char*c=malloc(n); memcpy(c,s+2,n-3); c[n-3]=0; if(*c=='#'&&c[1]){ char*v=getv(c+1),*b=malloc(16); snprintf(b,16,"%d",v?(int)strlen(v):0); return b; } int k=0; while(c[k]&&!strchr(":-=+%#",c[k])) k++; char op=c[k]; int col=op==':'; if(col) op=c[k+1]; char*w=op?c+k+1+col:c+k; c[k]=0; char*v=getv(c); int un=!v||(col&&!*v);
    if(op=='-'&&un) return ex1(w); if(op=='='&&un){ char*x=ex1(w); setv(c,x,0); return x; } if(op=='+') return un?"":ex1(w); if(!v) return "";
    if(op=='%'||op=='#'){ int lng=*w==op; if(lng) w++; w=ex1(w); int L=strlen(v),best=-1; for(int i=0;i<=L;i++){ char*t=strdup(v); int m; if(op=='%') m=glob_match(w,t+i); else { t[i]=0; m=glob_match(w,t); } if(m){ if(best<0||(op=='%')!=lng) best=i; } } if(best<0) return v; v=strdup(v); if(op=='%'){ v[best]=0; return v; } return v+best; } return v; }
  int k=1; if(strchr("?$!#",s[1])&&s[1]) k=2; else if(s[1]>='0'&&s[1]<='9') k=2; else while(((s[k]|32)>='a'&&(s[k]|32)<='z')||s[k]=='_'||(k>1&&s[k]>='0'&&s[k]<='9')) k++; if(k==1){ *len=1; return "$"; } char*n=malloc(k); memcpy(n,s+1,k-1); n[k-1]=0; *len=k; char*v=getv(n); return v?v:""; }
static int cmpn(const char*a,const char*b){ return strcmp(a,b); }
static void globx(struct words*o,char*pat){ // Quoted parts of pat are already protected with \. Matches one folder level at a time
  int has=0; for(char*p=pat;*p;p++){ if(*p=='\\'&&p[1]) p++; else if(strchr("*?[",*p)) has=1; }
  if(has){ struct words cur={0}; char*p=pat; wadd(&cur,strdup(*p=='/'?"/":"")); while(*p=='/') p++;
    while(*p){ char c[256]; int k=0; while(*p&&*p!='/'&&k<255) c[k++]=*p++; c[k]=0; int more=*p=='/'; while(*p=='/') p++; struct words nx={0};
      for(int i=0;i<cur.n;i++){ i64 f=open(*cur.w[i]?cur.w[i]:".",0,0); if(f<0) continue; char b[2048]; i64 n; while((n=getdents(f,b,2048))>0) for(i64 q=0;q<n;){ struct dent*d=(void*)(b+q); q+=d->len; if(d->name[0]=='.'&&c[0]!='.') continue; if(!glob_match(c,d->name)) continue; char*r=malloc(strlen(cur.w[i])+strlen(d->name)+2); strcpy(r,cur.w[i]); strcpy(r+strlen(r),d->name); if(more){ struct st s; if(stat(r,&s)<0||!ISDIR(s.mode)) continue; strcpy(r+strlen(r),"/"); } wadd(&nx,r); } close(f); } cur=nx; }
    if(cur.n){ sort_ptrs(cur.w,cur.n,cmpn); for(int i=0;i<cur.n;i++) wadd(o,cur.w[i]); return; } }
  char*d=pat; for(char*p=pat;*p;p++){ if(*p=='\\'&&p[1]) p++; *d++=*p; } *d=0; wadd(o,pat); }
static void expand(const char*s,struct words*o,int split){ // split=0: stays one word, no expansion and no glob
  struct buf b={0}; bs(&b,""); int have=0,q=0; bp(&b,0); b.n=0; if(*s=='~'&&(!s[1]||s[1]=='/')){ char*h=getv("HOME"); bs(&b,h?h:"/"); s++; have=1; }
#define LIT(c) do{ char c_=(c); if(split&&strchr("*?[\\",c_)&&c_) bp(&b,'\\'); bp(&b,c_); have=1; }while(0)
  while(*s){
    if(*s=='\''&&!q){ have=1; for(s++;*s&&*s!='\'';s++) LIT(*s); if(*s) s++; continue; } if(*s=='"'){ q=!q; have=1; s++; continue; }
    if(*s=='\\'&&s[1]){ if(s[1]=='\n'){ s+=2; continue; } if(q&&!strchr("$`\"\\",s[1])){ LIT('\\'); s++; continue; } LIT(s[1]); s+=2; continue; }
    if(q&&*s=='$'&&s[1]=='@'){ s+=2; for(int i=1;i<npos;i++){ for(char*c=pos[i];*c;c++) LIT(*c); if(i+1<npos){ if(split){ globx(o,b.b); b=(struct buf){0}; bs(&b,""); bp(&b,0); b.n=0; } else bp(&b,' '); } } if(npos<2) have=0; continue; }
    if(*s=='$'||*s=='`'){ int n; char*v; if(*s=='`'){ n=skipq(s); v=capture(s+1,n-2); } else if(s[1]=='@'||s[1]=='*'){ struct buf x={0}; bp(&x,0); x.n=0; for(int i=1;i<npos;i++){ if(i>1) bp(&x,' '); bs(&x,pos[i]); } v=x.b; n=2; } else v=dollar(s,&n); s+=n;
      if(q||!split) for(;*v;v++) LIT(*v); else for(;*v;v++) if(strchr(" \t\n",*v)){ if(have){ globx(o,b.b); b=(struct buf){0}; bp(&b,0); b.n=0; have=0; } } else { bp(&b,*v); have=1; } continue; }
    if(q) LIT(*s); else { bp(&b,*s); have=1; } s++; }
  if(have||!split){ if(split) globx(o,b.b); else wadd(o,b.b); } }
static char*ex1(const char*s){ struct words w={0}; expand(s,&w,0); return w.w[0]; }

// ---- Running ----
static int doredir(struct redir*r){ for(;r;r=r->next){ char*w=ex1(r->w); i64 f; if(r->type==3){ if(*w=='-'){ close(r->fd); continue; } f=dup2(atoi(w),r->fd); if(f<0){ eprintf("sh: %s: %s\n",w,errstr(f)); return -1; } continue; }
    if(r->type==4){ int p[2]; pipe(p); if(!fork()){ close(p[0]); write(p[1],w,strlen(w)); exit(0); } close(p[1]); f=p[0]; } else f=open(w,r->type==0?0:O_WR|O_CREAT|(r->type==1?O_TRUNC:O_APPEND),0666); if(f<0){ eprintf("sh: %s: %s\n",w,errstr(f)); return -1; } if(f!=r->fd){ dup2(f,r->fd); close(f); } } return 0; }
static int assign(const char*s){ if(!((*s|32)>='a'&&(*s|32)<='z')&&*s!='_') return 0; int i=0; while(((s[i]|32)>='a'&&(s[i]|32)<='z')||s[i]=='_'||(s[i]>='0'&&s[i]<='9')) i++; return s[i]=='='?i:0; }
static void doassign(const char*s,int ex){ int n=assign(s); char*c=strdup(s); c[n]=0; setv(c,ex1(c+n+1),ex); }
static void fg(int pg){ if(inter) ioctl(0,0x5410,&pg); }
static int wst(int st){ return (st&127)?((st&255)==127?128+(st>>8&255):128+(st&127)):st>>8&255; }
static int waitfor(i64 p){ int st=0; i64 r; while((r=waitpid(p,&st,2))==-4); if(inter){ fg(getpid()); if((st&255)==127) lastbg=p,printf("\n[%d stopped] (fg %d)\n",(int)p,(int)p),flush(); else if((st&127)==11) printf("Segmentation fault\n"),flush(); else if((st&127)==2) printf("\n"),flush(); } return r<0?0:wst(st); }
static void child(void){ if(inter){ setpgid(0,0); } inter=0; for(int s=1;s<32;s++) if(s==2||s==3||s==20||s==21||s==22) sigset(s,NULL); }
static void execv_(char**a){ char**e=mkenv(); i64 r=-2; if(strchr(a[0],'/')) r=execve(a[0],a,e); else { char*p=getv("PATH"); if(!p) p="/bin"; while(*p){ char b[512]; int k=0; while(*p&&*p!=':'&&k<250) b[k++]=*p++; if(*p) p++; b[k++]='/'; snprintf(b+k,512-k,"%s",a[0]); i64 x=execve(b,a,e); if(x!=-2) r=x; if(x==-8) break; snprintf(b+k,512-k,"%s.exe",a[0]); execve(b,a,e); } }
  if(r==-8){ char*s[64]={"sh"}; int k=1; for(;a[k-1]&&k<63;k++) s[k]=a[k-1]; execve("/bin/sh",s,e); } if(r==-2) eprintf("sh: %s: not found\n",a[0]); else eprintf("sh: %s: %s\n",a[0],errstr(r)); exit(r==-2?127:126); }
static int builtin(char**a,int n){ // -1 = not a builtin
  char*c=a[0]; if(!strcmp(c,":")||!strcmp(c,"true")) return 0; if(!strcmp(c,"false")) return 1; if(!strcmp(c,"cd")){ char*d=n>1?a[1]:getv("HOME"); if(n>1&&!strcmp(d,"-")) d=getv("OLDPWD"); char o[1024],w[1024]; getcwd(o,1024); i64 r=chdir(d?d:"/"); if(r<0){ eprintf("cd: %s: %s\n",d,errstr(r)); return 1; } getcwd(w,1024); setv("OLDPWD",o,0); setv("PWD",w,1); return 0; }
  if(!strcmp(c,"exit")) exit(n>1?atoi(a[1]):last); if(!strcmp(c,"export")){ for(int i=1;i<n;i++){ int k=assign(a[i]); if(k){ a[i][k]=0; setv(a[i],a[i]+k+1,1); } else setv(a[i],NULL,1); } if(n==1) for(struct var*v=vars;v;v=v->next) if(v->ex) printf("export %s=%s\n",v->n,v->v); return 0; }
  if(!strcmp(c,"set")){ if(n==1) for(struct var*v=vars;v;v=v->next) printf("%s=%s\n",v->n,v->v); else if(!strcmp(a[1],"--")){ int o=m_tmp; m_tmp=0; npos=n-1; pos=malloc(n*8); pos[0]="sh"; for(int i=2;i<n;i++) pos[i-1]=strdup(a[i]); m_tmp=o; } return 0; } if(!strcmp(c,"unset")){ for(int i=1;i<n;i++) unsetv(a[i]); return 0; }
  if(!strcmp(c,"shift")){ if(npos>1){ char*z=pos[0]; pos++; npos--; char**q=malloc((npos+1)*8); memcpy(q,pos,npos*8); q[0]=z; pos=q; return 0; } return 1; } if(!strcmp(c,"break")){ brk=1; return 0; } if(!strcmp(c,"continue")){ cont=1; return 0; } if(!strcmp(c,"return")){ ret=1; return n>1?atoi(a[1]):last; }
  if(!strcmp(c,".")||!strcmp(c,"source")){ if(n<2) return 1; i64 f=open(a[1],0,0); if(f<0){ eprintf("sh: %s: %s\n",a[1],errstr(f)); return 1; } char*s=slurp(f,NULL); close(f); return runstr(s); }
  if(!strcmp(c,"eval")){ struct buf b={0}; bs(&b,""); bp(&b,' '); for(int i=1;i<n;i++) bs(&b,a[i]),bp(&b,' '); return runstr(b.b); } if(!strcmp(c,"exec")){ if(n>1){ flush(); execv_(a+1); } return 0; } if(!strcmp(c,"wait")){ int st=0; if(n>1){ waitpid(atoi(a[1]),&st,0); return wst(st); } while(waitpid(-1,&st,0)>0); return 0; }
  if(!strcmp(c,"read")){ int l=0,i=1,got=0; if(n>1&&!strcmp(a[1],"-r")) i++; char b[1024],x; flush(); while(read(0,&x,1)==1){ got=1; if(x=='\n') break; if(l<1023) b[l++]=x; } b[l]=0; char*p=b; for(;i<n;i++){ while(*p==' ') p++; char*s=p; if(i<n-1){ while(*p&&*p!=' ') p++; if(*p) *p++=0; } setv(a[i],s,0); } return !got; }
  if(!strcmp(c,"fg")||!strcmp(c,"bg")){ int p=n>1?atoi(a[1]):lastbg; if(!p) return 1; if(*c=='f') fg(p); i64 r=kill(-p,18); if(r<0){ fg(getpid()); eprintf("%s: %s\n",c,errstr(r)); return 1; } return *c=='f'?waitfor(p):0; }
  return -1; }
static struct words xw(struct node*n,int from){ struct words w={0}; for(int i=from;i<n->nw;i++) expand(n->w[i],&w,1); return w; }
static int runcmd(struct node*n,int infork){
  int k=0; while(k<n->nw&&assign(n->w[k])) k++; struct words w=xw(n,k); if(!w.n){ if(k) last=0; for(int i=0;i<k;i++) doassign(n->w[i],0); if(n->r){ int s=SC(72,1,1030,20,0),z=SC(72,0,1030,20,0),r=doredir(n->r); dup2(s,1); close(s); dup2(z,0); close(z); return r?1:0; } return k?last:0; }
  struct fn*f; for(f=fns;f;f=f->next) if(!strcmp(f->n,w.w[0])) break; static const char*bn[]={":","true","false","cd","exit","export","set","unset","shift","break","continue","return",".","source","eval","exec","wait","read","fg","bg",NULL}; int isb=0; for(int i=0;bn[i];i++) isb|=!strcmp(bn[i],w.w[0]);
  if(f||isb){ int sv[3],r; int keep=!strcmp(w.w[0],"exec")&&w.n==1; if(n->r&&!keep) for(int i=0;i<3;i++) sv[i]=SC(72,i,1030,20,0); for(int i=0;i<k;i++) doassign(n->w[i],0); flush(); if(doredir(n->r)) r=1; else if(f){ char**op=pos; int on=npos; pos=w.w; npos=w.n; run(f->b); r=last; ret=0; pos=op; npos=on; } else r=builtin(w.w,w.n); flush(); if(n->r&&!keep) for(int i=0;i<3;i++) if(sv[i]>=0){ dup2(sv[i],i); close(sv[i]); } return r; }
  flush(); i64 p=infork?0:fork(); if(p<0){ eprintf("sh: fork: %s\n",errstr(p)); return 1; } if(!p){ if(!infork){ int was=inter; child(); if(was){ int pg=getpid(); sigset(22,(void*)1); ioctl(0,0x5410,&pg); sigset(22,NULL); } } for(int i=0;i<k;i++) doassign(n->w[i],1); if(doredir(n->r)) exit(1); execv_(w.w); } if(inter){ setpgid(p,p); fg(p); } return waitfor(p); }
static int run(struct node*n){
  if(!n||brk||cont||ret) return last;
  if(n->t!=CMD&&n->t!=FUNC&&n->r){ int sv[3]; flush(); for(int i=0;i<3;i++) sv[i]=SC(72,i,1030,20,0); struct redir*r=n->r; if(doredir(r)) last=1; else { n->r=NULL; run(n); n->r=r; } flush(); for(int i=0;i<3;i++) if(sv[i]>=0){ dup2(sv[i],i); close(sv[i]); } return last; }
  switch(n->t){
  case CMD: last=runcmd(n,0); break; case SEQ: run(n->a); run(n->b); break; case AND: if(!run(n->a)) run(n->b); break; case OR: if(run(n->a)) run(n->b); break; case NOT: last=!run(n->a); break;
  case BG: { flush(); i64 p=fork(); if(!p){ int was=inter; child(); if(!was){ i64 z=open("/dev/null",0,0); dup2(z,0); } struct node*a=n->a; if(a->t==CMD) last=runcmd(a,1); else if(a->t==SUB){ if(doredir(a->r)) exit(1); run(a->a); } else run(a); exit(last); } if(inter){ setpgid(p,p); printf("[%d]\n",(int)p); flush(); } lastbg=p; last=0; break; }
  case SUB: { flush(); i64 p=fork(); if(!p){ child(); run(n->a); exit(last); } if(inter){ setpgid(p,p); fg(p); } last=waitfor(p); break; } case GRP: run(n->a); break;
  case PIPE: { flush(); int in=-1,pg=0; i64 lp=0; int cnt=0,all=0; for(struct node*c=n->a;c;c=c->next) all++; i64*pids=malloc(all*8); for(struct node*c=n->a;c;c=c->next){ int p[2]={-1,-1}; if(c->next) pipe(p); i64 k=fork(); if(!k){ if(inter) setpgid(0,pg); inter=0; for(int s=2;s<23;s++) if(s==2||s==3||s>19) sigset(s,NULL); if(in>=0){ dup2(in,0); close(in); } if(p[1]>=0){ dup2(p[1],1); close(p[1]); close(p[0]); } if(c->t==CMD) last=runcmd(c,1); else run(c); exit(last); } if(!pg) pg=k; if(inter){ setpgid(k,pg); if(!cnt) fg(pg); } if(in>=0) close(in); if(p[1]>=0) close(p[1]); in=p[0]; lp=k; pids[cnt++]=k; }
    int st=0; for(int i=0;i<cnt;i++){ i64 k; while((k=waitpid(inter?-pg:pids[i],&st,2))==-4); if(k==lp) last=wst(st); if(k<0&&inter) break; } fg(getpid()); break; }   // By number: a job in the background may end at the same time
  case IF: if(!run(n->a)) { last=0; run(n->b); } else { last=0; run(n->c); } break;
  case WHILE: case UNTIL: { int r=0; for(;;){ struct mark m=m_mark(); int c=run(n->a),e=brk||ret||(n->t==WHILE?c:!c); if(!e){ r=run(n->b); cont=0; e=brk||ret; } m_drop(m); if(e) break; } brk=0; if(!ret) last=r; break; }
  case FOR: { struct words w=xw(n,0); int r=0; for(int i=0;i<w.n;i++){ struct mark m=m_mark(); setv(n->name,w.w[i],0); r=run(n->b); cont=0; m_drop(m); if(brk||ret) break; } brk=0; last=r; break; }
  case CASE: { char*v=ex1(n->name); last=0; for(struct node*i=n->a;i;i=i->next) for(int k=0;k<i->nw;k++) if(glob_match(ex1(i->w[k]),v)){ run(i->a); return last; } break; }
  case FUNC: { int o=m_tmp; m_tmp=0; struct fn*f=malloc(sizeof*f); m_tmp=o; f->n=n->name; f->b=n->a; f->next=fns; fns=f; last=0; break; } }
  return last; }
static int runstr(const char*s){ int om=m_tmp; m_tmp=0; const char*os=src; int ot=tk; char*ov=tv; src=s; incomplete=serr=nhd=0; next(); struct node*n=list(); int bad=serr,inc=incomplete; if(!bad&&!inc&&tk!=END){ err(); bad=1; } src=os; tk=ot; tv=ov; incomplete=serr=0; m_tmp=om; if(inc){ eprintf("sh: unexpected end of file\n"); return last=2; } if(bad) return last=2; m_tmp=1; struct mark m=m_mark(); int r=run(n); m_drop(m); m_tmp=om; return r; }
static int isinc(const char*s){ src=s; incomplete=serr=nhd=0; next(); list(); int r=incomplete&&!serr; incomplete=serr=0; if(!r) return 0; return 1; }

// ---- Line editing ----
static char*hist[200]; static int nh;
// scr = position of the cursor counted from the start of the line (left end of the prompt). It can return to the start even when the line is wrapped over many rows
static int scr; static int wid(const char*s,int n){ int w=0; for(int i=0;i<n;i++){ if(s[i]==27){ while(i<n&&!((s[i]|32)>='a'&&(s[i]|32)<='z')) i++; continue; } if((s[i]&0xc0)!=0x80) w++; } return w; }
static int columns(void){ u16 w[4]={0}; ioctl(1,0x5413,w); return w[1]?w[1]:80; }
static void redraw(const char*pr,char*b,int n,int c){
  int C=columns(),p=wid(pr,strlen(pr)),e=p+wid(b,n),t=p+wid(b,c); if(scr/C) printf("\033[%dA",scr/C); printf("\r%s",pr); outn(b,n); if(e&&e%C==0) puts_(" \r"); puts_(scr/C||e/C?"\033[J":"\033[K");
  if(e/C>t/C){ printf("\033[%dA\r",e/C-t/C); if(t%C) printf("\033[%dC",t%C); } else if(e>t) printf("\033[%dD",e-t); scr=t; flush(); }
static void complete(const char*pr,char*b,int*n,int*c){
  int s=*c; while(s&&!strchr(" |;&<>",b[s-1])) s--; int first=1; for(int i=0;i<s;i++) if(b[i]!=' ') first=0; for(int i=s-1;i>=0;i--) if(b[i]!=' '){ if(strchr("|;&",b[i])) first=1; break; } char w[512]; int l=MIN(*c-s,500); memcpy(w,b+s,l); w[l]=0; char*sl=strrchr(w,'/'),dir[512]; const char*base=sl?sl+1:w; int bl=strlen(base); struct words m={0};
  if(sl){ int k=sl-w+1; memcpy(dir,w,k); dir[k]=0; } else strcpy(dir,"."); const char*ds[3]={dir,NULL,NULL}; if(first&&!sl) ds[0]="/bin",ds[1]="/linux"; for(int d=0;ds[d];d++){ i64 f=open(ds[d],0,0); if(f<0) continue; char x[2048]; i64 k; while((k=getdents(f,x,2048))>0) for(i64 q=0;q<k;){ struct dent*e=(void*)(x+q); q+=e->len; if(strncmp(e->name,base,bl)||(e->name[0]=='.'&&!bl)||!strcmp(e->name,".")||!strcmp(e->name,"..")) continue; char*y=malloc(strlen(e->name)+2); strcpy(y,e->name); if(e->type==4) strcpy(y+strlen(y),"/"); wadd(&m,y); } close(f); }
  if(!m.n) return; int cm=strlen(m.w[0]); for(int i=1;i<m.n;i++){ int j=0; while(j<cm&&m.w[i][j]==m.w[0][j]) j++; cm=j; } if(cm==bl&&m.n>1){ sort_ptrs(m.w,m.n,cmpn); printf("\n"); for(int i=0;i<m.n;i++) printf("%s  ",m.w[i]); printf("\n"); scr=0; return; }
  char add[300]; int k=0; for(int i=bl;i<cm;i++) add[k++]=m.w[0][i]; if(m.n==1&&add[MAX(k-1,0)]!='/'&&m.w[0][cm-1]!='/') add[k++]=' '; if(*n+k>4000) return; memmove(b+*c+k,b+*c,*n-*c); memcpy(b+*c,add,k); *n+=k; *c+=k; }
static int intr;
static char*edit(const char*pr){ // NULL on Ctrl-D. Ctrl-C sets intr=1 and gives an empty line
  static char b[4096]; int n=0,c=0,h=nh; struct tio t; if(tty_raw(&t,1)<0){ puts_(pr); flush(); int l; char*s=readline_fd(0,&l); if(s&&l&&s[l-1]=='\n') s[l-1]=0; return s; } scr=0; redraw(pr,b,0,0);
  for(;;){ char x; i64 r=read(0,&x,1); if(r==-4) continue; if(r<=0){ tty_raw(&t,0); return NULL; }
    if(x=='\r'||x=='\n') break; if(x==4){ if(!n){ tty_raw(&t,0); return NULL; } x=0; if(c<n){ memmove(b+c,b+c+1,n-c-1); n--; } }
    else if(x==3){ puts_("^C\n"); flush(); tty_raw(&t,0); intr=1; b[0]=0; return b; } else if(x==1) c=0; else if(x==5) c=n; else if(x==21){ memmove(b,b+c,n-c); n-=c; c=0; } else if(x==11) n=c; else if(x==12) puts_("\033[H\033[2J"),scr=0; else if(x==9) complete(pr,b,&n,&c);
    else if(x==23){ int s=c; while(s&&b[s-1]==' ') s--; while(s&&b[s-1]!=' ') s--; memmove(b+s,b+c,n-c); n-=c-s; c=s; }
    else if(x==127||x==8){ if(c){ int s=c-1; while(s&&(b[s]&0xc0)==0x80) s--; memmove(b+s,b+c,n-c); n-=c-s; c=s; } }
    else if(x==27){ char e[2]; if(read(0,e,1)<1||(e[0]!='['&&e[0]!='O')) continue; read(0,e+1,1); int k=e[1]; if(k>='0'&&k<='9'){ char z; do read(0,&z,1); while(z!='~'&&!(z>='A'&&z<='Z')); k=k=='3'?'x':k=='1'?'H':k=='4'?'F':0; }
      if(k=='C'&&c<n){ c++; while(c<n&&(b[c]&0xc0)==0x80) c++; } if(k=='D'&&c){ c--; while(c&&(b[c]&0xc0)==0x80) c--; } if(k=='H') c=0; if(k=='F') c=n; if(k=='x'&&c<n){ memmove(b+c,b+c+1,n-c-1); n--; }
      if((k=='A'&&h>0)||(k=='B'&&h<nh)){ h+=k=='A'?-1:1; if(h==nh) n=0; else { strcpy(b,hist[h]); n=strlen(b); } c=n; } }
    else if((u8)x>=32&&n<4000){ memmove(b+c+1,b+c,n-c); b[c++]=x; n++; if(c==n){ putch(x); if((x&0xc0)!=0x80&&++scr%columns()==0) puts_(" \r"); flush(); continue; } } redraw(pr,b,n,c); }
  if(c<n) redraw(pr,b,n,n); b[n]=0; puts_("\n"); flush(); tty_raw(&t,0); return b; }
static void addh(const char*s){ if(!*s||(nh&&!strcmp(hist[nh-1],s))) return; if(nh==200){ free(hist[0]); memmove(hist,hist+1,199*8); nh--; } hist[nh++]=strdup(s); }
int main(int c,char**v){
  for(char**e=environ;*e;e++){ char*s=strdup(*e),*q=strchr(s,'='); if(q){ *q=0; setv(s,q+1,1); } } pos=v; npos=c;
  if(c>2&&!strcmp(v[1],"-c")){ pos=v+2; npos=c-2; if(npos>1){ pos=v+3; npos=c-3; } return runstr(v[2]); }
  if(c>1&&v[1][0]!='-'){ i64 f=open(v[1],0,0); if(f<0){ eprintf("sh: %s: %s\n",v[1],errstr(f)); return 127; } char*s=slurp(f,NULL); close(f); pos=v+1; npos=c-1; return runstr(s); }
  struct tio t; if(ioctl(0,0x5401,&t)<0) return runstr(slurp(0,NULL)); inter=1; sigset(2,(void*)1); sigset(3,(void*)1); sigset(20,(void*)1); sigset(21,(void*)1); sigset(22,(void*)1); setpgid(0,0); fg(getpid());
  int root=!SC(107,0,0,0,0); for(;;){ int st; while(waitpid(-1,&st,1)>0); char w[1024],pr[1200]; if(getcwd(w,1024)<0) strcpy(w,"?"); char*h=getv("HOME"); int hl=h?strlen(h):0; int in=hl>1&&!strncmp(w,h,hl)&&(!w[hl]||w[hl]=='/'); char un[390]; if(SC(63,un,0,0,0)<0) strcpy(un+65,"lamella"); snprintf(pr,1200,"\033[1;32m%s\033[0m:\033[1;34m%s%s\033[0m%s ",un+65,in?"~":"",in?w+hl:w,last?root?"\033[31m#\033[0m":"\033[31m$\033[0m":root?"#":"$");
    intr=0; char*l=edit(pr); if(!l){ puts_("exit\n"); return last; } struct buf b={0}; bp(&b,0); b.n=0; bs(&b,l); while(isinc(b.b)){ l=edit("> "); if(!l||intr) break; bp(&b,'\n'); bs(&b,l); } if(intr) continue; if(!strchr(b.b,'\n')) addh(b.b); if(b.n) runstr(b.b); flush(); } }
