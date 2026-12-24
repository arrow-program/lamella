// network: an app that shows your traffic. Redraws often only while packets are flying
#include "gui.h"
struct pk { u32 ms,ip; u16 lport,rport,len; u8 proto,out,fl,x[3]; };   // Same as struct nlog in kernel/net.c
enum { MAXP=8, ND=64, HN=121, HEAD=58, ROW=46, FLY=600 };
static struct peer { u32 ip; char name[48],who[16]; u64 in,out,last,spawn[2]; int live; } P[MAXP]; static int np;
static struct dot { u32 ip; int out,r; u64 t; } D[ND]; static int nd; static u32 H[HN][2]; static u64 tot[2],cur[2]; static char card[24],addr[24],state[16];
static void size(char*b,u64 v,const char*u){ if(v<1000) snprintf(b,24,"%d B%s",(int)v,u); else if(v<1024*1000) snprintf(b,24,"%d.%d KB%s",(int)(v>>10),(int)((v&1023)*10>>10),u); else snprintf(b,24,"%d.%d MB%s",(int)(v>>20),(int)(((v>>10)&1023)*10>>10),u); }
static int rows(void){ return MIN(MAXP,MAX(1,(gh-HEAD-150)/ROW)); }
static struct peer*peer(u32 ip,u64 t){ struct peer*o=NULL; for(int i=0;i<np;i++) if(P[i].ip==ip) return &P[i]; if(np<rows()) o=&P[np++]; else for(int i=0;i<np;i++) if(!o||P[i].last<o->last) o=&P[i]; memset(o,0,sizeof*o); o->ip=ip; o->last=t; return o; }
static void drop(u64 t){ for(int i=0;i<np;) if((!P[i].live&&t-P[i].last>12000)||i>=rows()){ memmove(P+i,P+i+1,(np-i-1)*sizeof*P); np--; } else i++; for(int i=0;i<nd;) if(t-D[i].t>=FLY) D[i]=D[--nd]; else i++; }
static int feed(int f,u64 t){   // Reads new records. 1 if there were any
  static struct pk b[256]; int any=0; i64 r; while((r=read(f,b,sizeof b))>0){ any=1; for(int i=0;i<(int)(r/sizeof*b);i++){ struct pk*k=&b[i]; int o=!!k->out; struct peer*p=peer(k->ip,t); *(o?&p->out:&p->in)+=k->len; p->last=t; cur[o]+=k->len; tot[o]+=k->len; if(nd<ND&&t-p->spawn[o]>=60){ p->spawn[o]=t; D[nd++]=(struct dot){k->ip,o,k->len>1000?5:k->len>200?4:3,t}; } } if(r<(i64)sizeof b) break; } return any; }
static char*word(char**p,char*o,int n){ char*s=*p; int k=0; while(*s==' ') s++; while(*s&&*s!=' '&&*s!='\n'){ if(k<n-1) o[k++]=*s; s++; } o[k]=0; *p=s; return o; }
static u32 ipn(const char*s){ u32 v=0; for(int i=0;i<4;i++){ v=v<<8|(u8)atoi(s); while(*s&&*s!='.') s++; if(*s) s++; } return v; }
static int slurpf(const char*n,char*b,int m){ i64 f=open(n,O_CLOEXEC,0); if(f<0) return -1; int k=0; i64 r; while(k<m-1&&(r=read(f,b+k,m-1-k))>0) k+=r; b[k]=0; close(f); return k; }
static void names(void){
  static char b[4200]; if(slurpf("/dev/net",b,sizeof b)>0){ char*p; if((p=strstr(b,"card "))) p+=5,word(&p,card,24); if((p=strstr(b,"state "))) p+=6,word(&p,state,16); if((p=strstr(b,"\nip "))) p+=4,word(&p,addr,24); }
  for(int i=0;i<np;i++) P[i].live=0; if(slurpf("/dev/netcon",b,sizeof b)<=0) return;
  for(char*p=b;*p;){ char k[8],a[24],x[48],y[12],s[12],w[16]; word(&p,k,8); word(&p,a,24); u32 ip=ipn(a); word(&p,x,48); int nm=!strcmp(k,"name"); if(!nm){ word(&p,y,12); word(&p,s,12); word(&p,w,16); } for(int i=0;i<np;i++) if(P[i].ip==ip){ if(nm) strcpy(P[i].name,x); else { strcpy(P[i].who,w); P[i].live=1; } } while(*p&&*p!='\n') p++; if(*p) p++; } }
static int curve(int a,int b,int t){ return a+(int)((i64)(b-a)*t*t/1000*(3000-2*t)/1000000); }   // t is 0-1000. A smooth S curve
static void map(u64 t){
  int h=gh-HEAD-150,x0=170,x1=MAX(x0+60,gw-246),cy=HEAD+h/2,W=gw-16-x1; char b[64],c[24],d[24]; g_fill(&G,0,HEAD,gw,h,T.panel);
  for(int i=0;i<np;i++){ int y=HEAD+h/2-np*ROW/2+i*ROW+ROW/2; u32 col=t-P[i].last<1500?T.acc:T.line; for(int x=x0;x<x1;x++){ int a=curve(cy,y,(x-x0)*1000/(x1-x0)),z=curve(cy,y,(x+1-x0)*1000/(x1-x0)); g_fill(&G,x,MIN(a,z)-1,1,(a>z?a-z:z-a)+2,col); } }
  for(int k=0;k<nd;k++) for(int i=0;i<np;i++) if(P[i].ip==D[k].ip){ int y=HEAD+h/2-np*ROW/2+i*ROW+ROW/2,q=MIN(1000,(int)(t-D[k].t)*1000/FLY),r=D[k].r; if(!D[k].out) q=1000-q; int x=x0+(x1-x0)*q/1000; g_round(&G,x-r,curve(cy,y,q)-r+(D[k].out?-6:6),2*r,2*r,r,D[k].out?T.i3:T.pri); }
  g_round(&G,16,cy-32,x0-16,64,R_WIN,T.card); g_icon(&G,28,cy-16,2,I_LOGO); g_text(&G,68,cy-19,"This system",-1,T.text); g_text(&G,68,cy+1,strcmp(addr,"0.0.0.0")?addr:"no address",-1,T.dim);
  for(int i=0;i<np;i++){ struct peer*p=&P[i]; int y=HEAD+h/2-np*ROW/2+i*ROW+2; g_round(&G,x1,y,W,ROW-4,R_BTN,T.card); g_fill(&G,x1,y+8,3,ROW-20,p->live?T.pri:T.line); if(p->name[0]) snprintf(b,64,"%s",p->name); else snprintf(b,64,"%d.%d.%d.%d",p->ip>>24,p->ip>>16&255,p->ip>>8&255,p->ip&255); int ww=p->who[0]?g_textw(p->who,-1)+12:0; if(ww>W/2) ww=0; if(ww) g_text(&G,x1+W-ww,y+2,p->who,-1,T.dim); g_text(&G,x1+12,y+2,b,g_fit(b,-1,W-24-ww,NULL),T.text);
    size(c,p->in,""); size(d,p->out,""); snprintf(b,64,"in %s  out %s",c,d); g_text(&G,x1+12,y+21,b,g_fit(b,-1,W-20,NULL),T.dim); }
  if(!np){ const char*s=!strcmp(card,"none")?"No supported network card was found.":!strcmp(state,"off")?"The network is off.":!strcmp(state,"asking")?"Waiting for an address...":"No traffic now."; g_text(&G,x0+30,cy-9,s,-1,T.dim); } }
static void head(void){ char a[24],b[48]; g_fill(&G,0,0,gw,HEAD,T.panel); for(int i=0;i<2;i++){ int x=16+i*150; g_round(&G,x,14,134,32,R_BTN,T.field); g_round(&G,x+10,25,10,10,5,i?T.i3:T.pri); size(a,(u64)H[HN-1][i]*2,"/s"); snprintf(b,48,"%s %s",i?"Out":"In",a); g_text(&G,x+28,20,b,-1,T.text); } snprintf(b,48,"%s",card); int w=g_textw(b,-1); if(gw>340+w) g_text(&G,gw-16-w,20,b,-1,T.dim); }
static void graph(void){
  int y=gh-140,h=108,x=16,w=gw-32; char b[48],c[24]; u32 top=2048; for(int i=0;i<HN;i++) top=MAX(top,MAX(H[i][0],H[i][1])); top=top*9/8; g_fill(&G,0,gh-150,gw,150,T.panel); g_round(&G,x,y,w,h,R_BTN,T.field); for(int i=1;i<4;i++) g_fill(&G,x+1,y+h*i/4,w-2,1,g_blend(T.field,T.line,110));
  int last[2]={-1,-1}; u32 fill=g_blend(T.field,T.acc,90); for(int i=2;i<w-2;i++){ int p=i*(HN-1)*16/w,k=p/16,f=p%16; for(int s=0;s<2;s++){ u32 v=(u32)(((u64)H[k][s]*(16-f)+(u64)H[MIN(k+1,HN-1)][s]*f)/16); int z=y+h-3-(int)((u64)v*(h-10)/top); if(!s) g_fill(&G,x+i,z,1,y+h-2-z,fill); int o=last[s]<0?z:last[s]; g_fill(&G,x+i,MIN(o,z),1,(o>z?o-z:z-o)+2,s?T.i3:T.pri); last[s]=z; } }
  size(c,(u64)top*2,"/s"); g_text(&G,x+8,y+4,c,-1,T.dim); snprintf(b,48,"60 seconds"); g_text(&G,x,gh-26,b,-1,T.dim); char d[24]; size(c,tot[0],""); size(d,tot[1],""); snprintf(b,48,"Total  in %s   out %s",c,d); g_text(&G,gw-16-g_textw(b,-1),gh-26,b,-1,T.dim); }
int network(void){
  if(gui_open("Network",640,440,I_NET)) return 1; i64 f=open("/dev/netmon",O_CLOEXEC,0); if(f<0) return 1; read(f,&(struct pk){0},sizeof(struct pk)); struct uev e={0}; u64 ts=now_ms(),cost=0; int full=1,quiet=0,oldn=-1,asked=0; names();
  for(;;){
    u64 t=now_ms(); int any=feed(f,t),map_=any||nd,tick=0; drop(t); if(t-ts>=500){ ts=t-ts>5000?t:ts+500; memmove(H,H+1,(HN-1)*sizeof*H); H[HN-1][0]=cur[0]; H[HN-1][1]=cur[1]; quiet=cur[0]+cur[1]?0:quiet+1; cur[0]=cur[1]=0; char os[16]; strcpy(os,state); names(); if(quiet<HN) tick=1; if(np!=oldn||strcmp(os,state)||quiet<5) map_=1; oldn=np; }   // Stop drawing if nothing happens for a minute
    if(full){ head(); map(t); graph(); if(full==2){ struct req q={RQ_BUF}; q.w=gw; q.h=gh; gui_send(&q); } else gui_damage(0,0,gw,gh); full=0; } else { if(map_){ map(t); gui_damage(0,HEAD,gw,gh-HEAD-150); } if(tick){ head(); graph(); gui_damage(0,0,gw,HEAD); gui_damage(0,gh-150,gw,150); } }
    if(map_) cost=now_ms()-t; int fast=nd&&cost<6; if(fast&&!asked) gui_frame(),asked=1; if(gui_wait(&e,-1,fast?250:nd?MIN(200,(int)cost*3):quiet<4?100:250)){ if(e.type==EV_FRAME) asked=0;   // While something is flying, draw as fast as the screen. Leave gaps where drawing is slow
       if(e.type==EV_CLOSE) return 0; if(e.type==EV_SIZE) full=2; if(e.type==EV_THEME) full=1; } } }
