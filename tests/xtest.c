// Runs inside the guest (tests/desktop.py x11): a small X11 program that speaks to x11 directly and checks the answers
#include "../user/ulib.h"
static int s,bad; static u16 seq; static u8 buf[1<<20]; static struct { u8 e[32]; } Q[256]; static int nq; static u32 base,root;
static void ok(const char*n,int g){ bad+=!g; printf("%s %s\n",g?"ok  ":"NG  ",n); }
static void all(void*p,u64 n){ u8*b=p; while(n){ i64 k=read(s,b,n); if(k<=0){ printf("NG   the connection was closed\n"); exit(1); } b+=k; n-=k; } }
static u32 r[70000]; static void req(int op,int d,int words){ ((u8*)r)[0]=op; ((u8*)r)[1]=d; ((u16*)r)[1]=words; u8*b=(u8*)r; u64 n=words*4; while(n){ i64 k=write(s,b,n); if(k<=0) exit(1); b+=k; n-=k; } seq++; }
static int one(void){ all(buf,32); if(buf[0]==1){ u32 z=*(u32*)(buf+4)*4; all(buf+32,z); return 1; } if(nq<256) memcpy(Q[nq++].e,buf,32); return 0; }
static int answer(void){ while(!one()) if(!buf[0]&&*(u16*)(buf+2)==seq) return 0; return *(u16*)(buf+2)==seq; }
static int seen(int type,int wait){ for(int t=0;;t++){ for(int i=0;i<nq;i++) if((Q[i].e[0]&127)==type){ memcpy(buf,Q[i].e,32); nq--; for(int k=i;k<nq;k++) Q[k]=Q[k+1]; return 1; } struct { int fd; i16 ev,re; } p={s,1,0}; if(SC(7,&p,1,wait,0)<=0) return 0; one(); } }
static u32 atom(const char*n){ int l=strlen(n); r[1]=l; memcpy(r+2,n,l); req(16,0,2+(l+3)/4); answer(); return *(u32*)(buf+8); }
static u32 pixel(u32 d,int x,int y){ r[1]=d; r[2]=(u16)x|y<<16; r[3]=1|1<<16; r[4]=~0u; req(73,2,5); return answer()?*(u32*)(buf+32)&0xffffff:~0u; }
static void window(u32 id,u32 up,int x,int y,int w,int h,int over,u32 bg,u32 ev){ r[1]=id; r[2]=up; r[3]=(u16)x|y<<16; r[4]=w|h<<16; r[5]=1<<16; r[6]=0; r[7]=1<<1|1<<9|1<<11; r[8]=bg; r[9]=over; r[10]=ev; req(1,0,11); }
static void map(u32 w){ r[1]=w; req(8,0,2); }
static void fill(u32 d,u32 gc,int x,int y,int w,int h){ r[1]=d; r[2]=gc; r[3]=(u16)x|y<<16; r[4]=w|h<<16; req(70,0,5); }
// The clipboard: fetches a text like a browser does, then owns one itself, also in pieces, and loses it when somebody else copies
static void setp(u32 w,u32 a,u32 type,int fmt,const void*d,int n){ r[1]=w; r[2]=a; r[3]=type; r[4]=fmt; r[5]=n/(fmt/8); memcpy(r+6,d,n); req(18,0,6+(n+3)/4); }
static void sys(const char*cmd){ i64 p=fork(); if(!p){ char*a[]={"sh","-c",(char*)cmd,NULL}; execve("/bin/sh",a,environ); exit_now(1); } int st; waitpid(p,&st,0); }
static int same(const char*want,int n){ char b[4096]; int k=0,good=1; i64 g,f; for(int t=0;t<100;t++){ k=0; good=1; f=open("/dev/clip",O_CLOEXEC,0); while((g=read(f,b,sizeof b))>0){ for(int i=0;i<g;i++) good&=k+i<n&&b[i]==want[k+i]; k+=g; } close(f); if(k==n&&good) return 1; u64 z[2]={0,10000000}; SC(35,z,0,0,0); } return k==n&&good; }
static int ask(u32 w,u32 clip,u32 target,u32 pr){ r[1]=w; r[2]=clip; r[3]=target; r[4]=pr; r[5]=0; req(24,0,6); return seen(31,3000)?*(u32*)(buf+20):-1; }
static int wanted(u32*to,u32*pr){ if(!seen(30,3000)) return 0; *to=*(u32*)(buf+12); *pr=*(u32*)(buf+24); return *(u32*)(buf+20)==atom("UTF8_STRING"); }
static void tell(u32 to,u32 clip,u32 pr){ u32 e[8]={31,0,to,clip,atom("UTF8_STRING"),pr}; r[1]=to; r[2]=0; memcpy(r+3,e,32); req(25,0,11); }
static void clips(u32 w){
  u32 cb=atom("CLIPBOARD"),u=atom("UTF8_STRING"),pr=atom("XT"),to,p2; i64 cf=open("/dev/clip",O_WR,0); write(cf,"abc \343\201\202",7); close(cf); r[1]=cb; req(23,0,2); ok("the clipboard has an owner",answer()&&*(u32*)(buf+8)!=0);
  ok("kinds of text",ask(w,cb,atom("TARGETS"),pr)==(int)pr); r[1]=w; r[2]=pr; r[3]=0; r[4]=0; r[5]=100; req(20,1,6); int has=0; if(answer()) for(u32 i=0;i<*(u32*)(buf+16);i++) has|=((u32*)(buf+32))[i]==u; ok("   UTF-8 is one of them",has);
  ok("paste",ask(w,cb,u,pr)==(int)pr); r[1]=w; r[2]=pr; r[3]=0; r[4]=0; r[5]=100; req(20,1,6); ok("   the right text",answer()&&*(u32*)(buf+16)==7&&!memcmp(buf+32,"abc \343\201\202",7)); ok("no picture there",ask(w,cb,atom("image/png"),pr)==0);
  nq=0; r[1]=w; r[2]=cb; r[3]=0; req(22,0,4); int g=wanted(&to,&p2); ok("asked for what we copy",g); setp(to,p2,u,8,"from x11",8); tell(to,cb,p2); ok("copy",same("from x11",8));
  sys("clip other"); ok("told that somebody else copied",seen(29,3000)&&*(u32*)(buf+12)==cb); r[1]=cb; req(23,0,2); ok("   not ours any more",answer()&&*(u32*)(buf+8)!=w);
  static char big[300000]; for(int i=0;i<300000;i++) big[i]='a'+i%23; nq=0; r[1]=w; r[2]=cb; r[3]=0; req(22,0,4); g=wanted(&to,&p2); r[1]=to; r[2]=1<<11; r[3]=1<<22; req(2,0,4); u32 z=300000; setp(to,p2,atom("INCR"),32,&z,4); tell(to,cb,p2);
  for(int o=0;g&&o<=300000;o+=100000){ do g=seen(28,3000); while(g&&!(*(u32*)(buf+4)==to&&buf[16]==1)); if(g) setp(to,p2,u,8,big+o,o<300000?100000:0); } ok("copy a long text in pieces",g&&same(big,300000)); r[1]=w; r[2]=cb; r[3]=0; }
int main(int c,char**v){
  s=SC(41,1,1,0,0); struct { u16 f; char p[108]; } a={1,"/tmp/.X11-unix/X0"}; if(SC(42,s,&a,2+18,0)<0){ printf("NG   cannot connect\n"); return 1; } u8 h[12]={'l',0,11}; write(s,h,12); all(buf,8); ok("connected",buf[0]==1); u32 n=*(u16*)(buf+6)*4; all(buf+8,n); base=*(u32*)(buf+12); int vl=*(u16*)(buf+24),nf=buf[29]; u8*q=buf+40+((vl+3)&~3)+nf*8; root=*(u32*)q; ok("size of the screen",*(u16*)(q+20)>=640&&*(u16*)(q+22)>=400);
  u32 w=base+1,k=base+2,gc=base+3,p=base+4,m=base+5,g2=base+6; ok("names",atom("WM_NAME")==39&&atom("xtest")==atom("xtest")&&atom("xtest")!=atom("ytest"));
  window(w,root,100,60,300,200,0,0xffffff,1|2|4|8|0x40|1<<15|1<<17|1<<22); r[1]=w; r[2]=39; r[3]=31; r[4]=8; r[5]=5; memcpy(r+6,"XTEST",5); req(18,0,8); u32 pr=atom("WM_PROTOCOLS"),del=atom("WM_DELETE_WINDOW"); r[1]=w; r[2]=pr; r[3]=4; r[4]=32; r[5]=1; r[6]=del; req(18,0,7); map(w); ok("MapNotify",seen(19,3000)); ok("Expose",seen(12,3000)&&*(u16*)(buf+12)==300&&*(u16*)(buf+14)==200);
  r[1]=w; r[2]=39; r[3]=0; r[4]=0; r[5]=100; req(20,0,6); ok("property",answer()&&*(u32*)(buf+16)==5&&!memcmp(buf+32,"XTEST",5)); ok("background",pixel(w,150,100)==0xffffff);
  r[1]=gc; r[2]=w; r[3]=4; r[4]=0xff0000; req(55,0,5); fill(w,gc,10,10,50,40); ok("PolyFillRectangle",pixel(w,10,10)==0xff0000&&pixel(w,59,49)==0xff0000&&pixel(w,60,49)==0xffffff&&pixel(w,9,10)==0xffffff);
  window(k,w,40,20,60,60,0,0x00ff00,0); map(k); ok("window inside a window",pixel(w,45,25)==0x00ff00&&pixel(k,0,0)==0x00ff00); fill(w,gc,0,0,120,120); ok("children cut the drawing",pixel(w,45,25)==0x00ff00&&pixel(w,30,25)==0xff0000); r[1]=k; req(10,0,2); ok("what was behind is cleared",pixel(w,45,25)==0xffffff); while(seen(12,200));
  r[1]=p; r[2]=w; r[3]=64|32<<16; req(53,24,4); r[1]=p; r[2]=gc; r[3]=64|32<<16; r[4]=0; r[5]=24<<8; for(int i=0;i<64*32;i++) r[6+i]=i*3; req(72,2,6+64*32); ok("PutImage",pixel(p,5,7)==(7*64+5)*3); r[1]=p; r[2]=w; r[3]=gc; r[4]=0; r[5]=200|100<<16; r[6]=64|32<<16; req(62,0,7); ok("CopyArea",pixel(w,205,107)==(7*64+5)*3);
  r[1]=g2; r[2]=w; r[3]=1|4; r[4]=6; r[5]=0xffffff; req(55,0,6); fill(w,g2,200,100,4,4); ok("XOR",pixel(w,201,100)==(3^0xffffff)); r[1]=gc; r[2]=0; r[3]=(u16)130|10<<16; r[4]=5|5<<16; req(59,0,5); fill(w,gc,120,0,100,50);  ok("clipping",pixel(w,132,12)==0xff0000&&pixel(w,136,12)==0xffffff);
  r[1]=w; r[2]=1; r[3]=0; req(22,0,4); r[1]=1; req(23,0,2); ok("selection owner",answer()&&*(u32*)(buf+8)==w); r[1]=99; req(14,0,2); ok("error for a wrong name",!answer()&&buf[0]==0&&buf[1]==9);
  clips(w); window(m,root,420,300,80,60,1,0x0000ff,1<<15); map(m); r[1]=gc; r[2]=1<<19; r[3]=0; req(56,0,4); ok("menu window",seen(12,3000)&&pixel(m,3,3)==0x0000ff); r[1]=m; r[2]=0; r[3]=0; r[4]=0; req(12,0,3); r[1]=w; r[2]=4|8; r[3]=320; r[4]=240; req(12,0,5); ok("resize",seen(12,3000)&&pixel(w,310,230)==0xffffff); fill(w,gc,0,0,50,50); pixel(w,0,0); printf("ready\n"); flush();
  if(c>1){ int got[40]={0}; u32 key=0,x=0; for(;;){ one(); u8*e=NULL; if(nq){ e=Q[--nq].e; int t=e[0]&127; got[t]++; if(t==2) key=e[1]; if(t==4&&e[1]==1) x=*(u16*)(e+24)|*(u16*)(e+26)<<16; if(t==33&&*(u32*)(e+12)==del) break; } } ok("motion",got[6]>0); ok("click",got[4]>0&&got[5]>0&&(x&0xffff)-49<3&&(x>>16)-59<3); ok("wheel",got[4]>=4); ok("key",got[2]&&got[3]&&key==38); ok("asked to close",1); }
  printf("%d failures\n",bad); return bad!=0; }
