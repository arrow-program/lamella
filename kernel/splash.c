// Start screen: logo and clock on top, below them a tree of steps (what it is, how long it took, a bar for when it ran). Finished big steps close to one line, except for parts still waiting.
// Takes over what stage2 drew on the text screen, in the same layout. Makes a table of 80x25 cells and draws only cells that changed. The same table is used on the text screen (VGA) and on a frame buffer.
// While it is shown, normal text goes only to the hidden table (cells) and to serial.
// Every step has a number (F B K P + digit), shown before the step begins, so it stays if the machine hangs. If nothing moves for 10 seconds, the watchdog shows a diagnosis (boot_tick). If it is only slow, work goes on behind it and the diagnosis goes away. After a crash it stops (boot_stop).
// Ends when: the shell waits for input, the desktop has drawn its first picture, Esc, or an error in the kernel. The record stays in /dev/bootlog (startup log)
#include "k.h"
#include "vt.h"
struct step { u64 a,b; char code[4],name[24],info[24]; u8 d,bg; };                       // a, b: TSC at begin and end (b=0: still running). d: depth  bg: waits in the background
enum { MAXS=48, TOP=8, BARN=80, XI=23, XT=43, XB=53, BW=27 }; static struct step st[MAXS]; static int ns_; static u64 t0,ready,last; static int slow,stopped,begun,qshown; static u64 lastt;   // stopped: 1=not moving 2=crashed
static void alive(void); int boot_irq;
int splash_on; static u32 cel[2000],old[2000]; static struct gfx g; static volatile int busy; static int ox,oy,kind=-1,held;   // Cell: character | text color<<8 | background<<12
static const u32 logoc[4]={0,0x3d7fc4,0x5aa9e6,0x8fd0ff},pal[16]={0,0x3d7fc4,0x5aa9e6,0x8fd0ff,0xa3241c,0xb9a2ff,0xf29ab8,0xc8d2e1,0x7d879b,0x6edccd,0x6edca0,0,0xff8a75,0,0xffd666,0xf2f6fc};   // 3 blue=boot loader 5 purple=kernel 6 pink=BIOS 9 teal=programs
static int hue(const struct step*s){ return s->code[0]=='F'?6:s->code[0]=='B'?3:s->code[0]=='K'?5:9; }
static int layer(int x,int y,int half){ if(x>512) x=1024-x,y=1024-y; if(x>512-half) return 0; int a=MAX(0,507-x); for(int k=0;k<3;k++){ int v=y-352-160*k; if(a+2*(v<0?-v:v)<=320&&(!k||10000*v>=480000-5612*a)) return 3-k; } return 0; }

// ---- Record of the steps ----
#define MARK 82
static struct mk { char magic[8]; u32 done,build; char code[4],name[24],msg[120]; } prev; static int mk_on;   // LBA 82 of the disk: the current step. done=1 once the start is complete
static struct step*add(int d,const char*n){ if(ns_>=MAXS) return NULL; struct step*s=&st[ns_++]; memset(s,0,sizeof*s); s->d=d; int i=0; for(;i<3&&*n&&*n!=' '&&*n!='\n';) s->code[i++]=*n++; if(*n==' ') n++; outb(0x80,(s->code[0]=='K'?0xc0:0xd0)|(s->code[1]&15)); alive(); slow=0; i=0; for(;n[i]&&n[i]!='\n'&&i<23;i++) s->name[i]=n[i]; s->a=rdtsc(); return s; }
static void shut(int d){ u64 t=rdtsc(); for(int i=0;i<ns_;i++) if(!st[i].b&&!st[i].bg&&st[i].d>=d) st[i].b=t; }
static void info(struct step*s,const char*t){ int i=0; for(;t[i]&&t[i]!='\n'&&i<19;i++) s->info[i]=t[i]; s->info[i]=0; }
static void draw(void); static void mark(struct step*,const char*); static void test_stop(struct step*);
static struct step*cur(void){ for(int i=ns_-1;i>=0;i--) if(!st[i].b&&!st[i].bg) return &st[i]; return ns_?&st[ns_-1]:NULL; }
void step(int d,const char*name){ if(ready) return; shut(d); struct step*s=add(d,name); draw(); if(s) mark(s,0); test_stop(s); }                                 // The previous step at the same depth ends here
void step_note(const char*f,...){ if(ready) return; char b[64]; __builtin_va_list ap; __builtin_va_start(ap,f); vfmt(b,64,f,ap); __builtin_va_end(ap); for(int i=ns_-1;i>=0;i--) if(!st[i].bg){ info(&st[i],b); break; } draw(); }
void step_bg(const char*name){ shut(1); struct step*s=add(1,name); if(s) s->bg=1; draw(); }
void step_done(const char*name,const char*t){ for(int i=0;i<ns_;i++) if(st[i].bg&&!st[i].b&&!strcmp(st[i].name,name)){ st[i].b=rdtsc(); info(&st[i],t); draw(); } }
static void done(void){ if(ready) return; shut(0); ready=rdtsc(); mark(NULL,0); }
int boot_log(char*b,int n){ int k=ksnprintf(b,n,"ready %lu\n",ready?tsc_us(ready-t0):0); for(int i=0;i<ns_;i++){ struct step*s=&st[i]; u64 e=s->b?s->b:rdtsc(); k+=ksnprintf(b+k,n-k,"%d %ld %lu %c %s %s\t%s\n",s->d,s->a>=t0?(i64)tsc_us(s->a-t0):-(i64)tsc_us(t0-s->a),tsc_us(e-s->a),s->b?'.':'*',s->code,s->name,s->info); } if(prev.msg[0]) k+=ksnprintf(b+k,n-k,"last %s %s\t%s\n",prev.code,prev.name,prev.msg); return k; }

// ---- Making the table of cells ----
enum { PANEL=10 }; static char pan[PANEL][81];   // Text of the diagnosis
static void put(int x,int y,const char*s,int c,int n){ for(int i=0;i<n&&x+i<80;i++) cel[y*80+x+i]=(*s?(u8)*s++:' ')|c<<8; }
static void sec(int x,int y,u64 us,int c){ char b[12]; int n=ksnprintf(b,12,"%lu.%03lu",us/1000000,us/1000%1000); if(n<=6) put(x+6-n,y,b,c,n); }
static const char seg[10][25]={"011010011001100110010110","001001100010001000100111","011010010010010010001111","011010010010000110010110","100110011111000100010001","111110001110000110010110","011110001110100110010110","111100010010001001000100","011010010110100110010110","011010010111000110010110"};
static void digit(int x,int v,int c){ for(int j=0;j<3;j++) for(int i=0;i<4;i++){ int a=seg[v][j*8+i]=='1',b=seg[v][j*8+4+i]=='1'; cel[(1+j)*80+x+i]=a&&b?0xdb|c<<8:a?0xdf|c<<8:b?0xdc|c<<8:' '|7<<8; } }
static int more(const u8*see,int i,int d){ for(int k=i+1;k<ns_;k++) if(see[k]){ if(st[k].d<d) return 0; if(st[k].d==d) return 1; } return 0; }
static void build(void){
  for(int i=0;i<2000;i++) cel[i]=' '|7<<8; int kn=tsc_ok(),live=!ready; u64 now=ready?ready:rdtsc(),us=kn?tsc_us(now-t0):0; char b[64];
  if(!kind) for(int y=0;y<6;y++) for(int x=0;x<13;x++){ int c[2]; for(int h=0;h<2;h++){ int n[4]={0}; for(int s=0;s<16;s++) n[layer(512+((8*x+s%4*2+1)-52)*685/104,512+((8*(2*y+h)+s/4*2+1)-48)*685/96,20)]++; c[h]=n[0]>8?0:n[3]>=n[2]&&n[3]>=n[1]?3:n[2]>=n[1]?2:1; } if(c[0]&&c[1]) cel[y*80+x]=0xdf|c[0]<<8|c[1]<<12; else if(c[0]|c[1]) cel[y*80+x]=c[0]?0xdf|c[0]<<8:0xdc|c[1]<<8; }
  ksnprintf(b,64,"Lamella %s",VERSION); put(15,1,b,15,30); put(15,3,stopped>1?"Stopped":stopped?"No progress":live?"Starting...":"Ready",stopped?12:live?8:10,11); if(!stopped) put(15,4,"Esc  open the shell",8,19);
  if(kn){ u32 cs=us/10000; int c=live?3:10; if(cs>=1000) digit(58,cs/1000%10,c); digit(63,cs/100%10,c); cel[3*80+68]=0xdc|c<<8; digit(70,cs/10%10,c); digit(75,cs%10,c); }
  int f=live?MIN(48+ns_*2,78):80; for(int i=0;i<BARN;i++) cel[6*80+i]=0xdc|(i<f?3:8)<<8;
  u8 see[MAXS]={0}; int open=0,o1=0,n=0; for(int i=0;i<ns_;i++){ struct step*s=&st[i]; int run=!s->b; if(!s->d) see[i]=1,open=run,o1=0; else if(s->d==1) see[i]=open||run,o1=open&&run; else see[i]=o1||run; n+=see[i]; }
  u64 span=MAX(us,1000000); int y=TOP,skip=MAX(0,n-(stopped||slow?5:25-TOP));
  for(int i=0;i<ns_;i++){ if(!see[i]) continue; if(skip){ skip--; continue; } struct step*s=&st[i]; int run=!s->b,c=run?14:s->d?7:hue(s),h=hue(s);
    for(int q=1;q<=s->d;q++){ int m=more(see,i,q); u32*p=&cel[y*80+q*3-3]; if(q<s->d){ if(m) *p=0xb3|h<<8; } else p[0]=(m?0xc3:0xc0)|h<<8,p[1]=0xc4|h<<8; }
    put(s->d*3,y,s->code,h,strlen(s->code)); put(s->d*3+3,y,s->name,c,strlen(s->name)); if(s->info[0]) put(XI,y,s->info,run?14:8,strlen(s->info)); else if(!s->d&&!run){ int k=0; for(int j=i+1;j<ns_&&st[j].d;j++) k++; if(k){ ksnprintf(b,64,"%d steps",k); put(XI,y,b,8,strlen(b)); } } else if(s->bg&&run) put(XI,y,"waiting...",14,10);
    if(kn){ u64 e=s->b?s->b:now; sec(XT,y,tsc_us(e-s->a),run?14:h); if(run) cel[y*80+XT+7]="|/-\\"[(us/80000)&3]|14<<8;
      if(s->a>=t0){ int u=BW*8,x0=tsc_us(s->a-t0)*u/span,x1=MAX((int)(tsc_us(e-t0)*u/span),x0+2); x1=MIN(x1,u); x0=MIN(x0,x1-2); int k=run?14:h;   // Bar: a cell is split in 8, given as a length from the left / from the right
        for(int q=x0/8;q*8<x1;q++){ int l=MAX(x0-q*8,0),r=MIN(x1-q*8,8); cel[y*80+XB+q]=(l==0?r:8+(r==8?8-l:MAX(r-l,2)))|k<<8; } } }
    y++; }
  if(stopped||slow) for(int i=0;i<PANEL;i++) for(int x=0;x<80;x++) cel[(14+i)*80+x]=(pan[i][x]?(u8)pan[i][x]:' ')|(i==0?stopped?15|4<<4:0|14:i==PANEL-1?15:pan[i][x]&&x<8?8:7)<<8; }

// ---- Drawing ----
static volatile u16*tx(int i){ return (volatile u16*)(PHYS+0xb8000)+i; }
static void dac(int i,u32 v){ outb(0x3c8,i); outb(0x3c9,v>>18&63); outb(0x3c9,v>>10&63); outb(0x3c9,v>>2&63); }
static const u8 dacs[6][2]={{1,1},{2,2},{3,3},{5,5},{6,20},{9,57}}; static const u32 dac0[6]={0x0000aa,0x00aa00,0x00aaaa,0xaa00aa,0xaa5500,0x5555ff};   // Color numbers and DAC numbers. dac0: the original colors
static void cell(int i){   // Draw one cell in dots
  u32 v=cel[i],f=pal[v>>8&15],b=pal[v>>12&15]; int c=v&255; const u8*p=gfx_glyph(c); u32*o=g.fb+(u64)(oy+i/80*16)*g.w+ox+i%80*8;
  for(int y=0;y<16;y++,o+=g.w) for(int x=0;x<8;x++){ int on=c<17?(y>5&&y<11&&(c<=8?x<c:x>=16-c)):c==0xdb?1:c==0xdf?y<8:c==0xdc?(i/80==6?y>5&&y<11:y>=8):c==0xb3?x==3:c==0xc3?x==3||(y==8&&x>2):c==0xc0?(x==3&&y<9)||(y==8&&x>2):c==0xc4?y==8:p[y]<<x&128; o[x]=on?f:b; } }
enum { N=92 };
static void logo(int x0,int y0){   // Only at the edges, split a dot in 4x4 and blend
#define AT(a,b) layer(512+((a)-N*4)*685/(N*8),512+((b)-N*4)*685/(N*8),16)
  for(int y=0;y<N;y++) for(int x=0;x<N;x++){ int a=AT(8*x,8*y),r=0,gr=0,b=0; u32*o=&g.fb[(u64)(y0+y)*g.w+x0+x]; if(a==AT(8*x+8,8*y)&&a==AT(8*x,8*y+8)&&a==AT(8*x+8,8*y+8)){ if(a) *o=logoc[a]; continue; }
    for(int s=0;s<16;s++){ u32 c=logoc[AT(8*x+s%4*2+1,8*y+s/4*2+1)]; r+=c>>16; gr+=c>>8&255; b+=c&255; } *o=(r/16)<<16|(gr/16)<<8|b/16; } }
static void qr_px(int,int,int);
static void draw(void){   // busy: do not draw on top if an interrupt arrives while drawing
  if(!splash_on||kind<0) return; busy=1; build(); int x0=80,x1=-1,y0=25,y1=-1;
  for(int i=0;i<2000;i++) if(cel[i]!=old[i]){ int x=i%80,y=i/80; old[i]=cel[i]; if(!kind){ u32 v=cel[i]; if((v&255)<17) v=(v&~255u)|0xdc; *tx(i)=v; } else { cell(i); x0=MIN(x0,x); x1=MAX(x1,x); y0=MIN(y0,y); y1=y; } }
  if(y1>=0) gfx_push(ox+x0*8,oy+y0*16,(x1-x0+1)*8,(y1-y0+1)*16); if(stopped&&kind>0&&!qshown){ qshown=1; qr_px(ox+640-135,oy+15*16,3); } busy=0; }
void splash_redraw(void){   // The size of the screen changed
  if(!splash_on) return; kind=gfx_get(&g); if(kind<0) return; memset(old,0,sizeof old); qshown=0;
  if(!kind){ for(int i=0;i<6;i++) dac(dacs[i][1],pal[dacs[i][0]]); outb(0x3d4,10); outb(0x3d5,0x20); }
  else { if(g.w<640||g.h<400){ splash_end(); return; } ox=(g.w-640)/2&~7; oy=(g.h-400)/2; memset(g.fb,0,(u64)g.w*g.h*4); for(int i=0;i<480;i++) if(i%80<13) old[i]=' '|7<<8; logo(ox,oy+2); gfx_push(0,0,g.w,g.h); }
  draw(); }
void boot_early(const char*s){ outb(0x80,0xc0|(s[1]&15)); if(((u32*)BOOT)[10]==0x4b52414d&&BOOTHDR->splash&&!(BOOT->flags&BF_EFI)) for(int i=0;s[i];i++) *tx(12*80+i+(s[1]=='2'?80:0))=(u8)s[i]|(i<2?5:14)<<8; }   // Until the screen is ready: add to the picture from stage2
void splash_start(u64 mem){   // mem: when memory was ready
  u64*m=(u64*)((u8*)BOOT+48); int ok=((u32*)BOOT)[10]==0x4b52414d; t0=ok?m[0]:mem; struct step*s; char b[24];
  if(ok){ s=add(0,BOOT->flags&BF_EFI?"F0 Firmware (UEFI)":"F0 Firmware (BIOS)"); s->a=0; s->b=m[0]; u64 e=m[3]?m[3]:m[4]; s=add(0,"B0 Boot loader"); s->a=m[0]; s->b=m[4]; s=add(1,"B1 Kernel"); s->a=m[1]; s->b=m[2]; ksnprintf(b,24,"%u KB",BOOTHDR->ksecs/2); info(s,b); s=add(1,"B2 System files"); s->a=m[2]; s->b=e; ksnprintf(b,24,"%u KB",BOOTHDR->isecs/2); info(s,b); if(m[3]){ s=add(1,"B3 Check the update"); s->a=m[3]; s->b=m[4]; } }
  s=add(0,"K0 Kernel"); s->a=ok?m[4]:mem; u64 k=s->a; s=add(1,"K1 Memory"); s->a=k; s->b=mem; ksnprintf(b,24,"%lu MB",(total_pages_count+128)/256); info(s,b); s=add(1,"K2 Display"); s->a=mem; char d[80]; gfx_info(d,80); { char*p=d; while(*p&&*p!='(') p++; while(p>d&&(p[-1]==' '||p[-1]=='\n')) p--; *p=0; } info(s,d);
  begun=1; last=ticks; lastt=rdtsc(); if(BOOT->flags&BF_ESC) return; splash_on=1; splash_redraw(); }
void splash_end(void){
  done(); if(!splash_on) return; splash_on=0; if(!kind){ for(int i=0;i<6;i++) dac(dacs[i][1],dac0[i]); outb(0x3d4,10); outb(0x3d5,13); outb(0x3d4,11); outb(0x3d5,14); }
  wakeup(&held); if(!in_open) con_redraw(); }                          // For the desktop, keep this picture until it starts to draw
void splash_key(void){ if(ready) splash_end(); else { BOOT->flags|=BF_ESC; splash_end(); struct task*t=find_task(1); if(t) send_sig(t,SIGUSR1); } }   // init gives up what it is waiting for and opens a shell

// ---- QR code: always version 5 (37x37), error correction L, mask 0. Up to 106 bytes ----
enum { QN=37 }; static u8 qr[QN][QN],qfix[QN][QN]; static int qr_ok;
static void qset(int x,int y,int v){ if(x>=0&&y>=0&&x<QN&&y<QN) qr[y][x]=v,qfix[y][x]=1; }
static u8 gmul(int a,int b){ int r=0; for(;b;b>>=1,a=a<<1^(a&128?0x11d:0)) if(b&1) r^=a; return r; }
static void qr_make(const char*s){
  static u8 d[134]; int n=strlen(s),k=0; if(n>106) n=106; memset(d,0,sizeof d); memset(qr,0,sizeof qr); memset(qfix,0,sizeof qfix);
  d[0]=0x40|n>>4; d[1]=n<<4; for(int i=0;i<n;i++) d[1+i]|=(u8)s[i]>>4,d[2+i]=(u8)s[i]<<4; for(k=n+2;k<108;k++) d[k]=(k-n)&1?0x11:0xec;
  u8 g[27]={1},r[27]={0}; for(int i=0,a=1;i<26;i++,a=gmul(a,2)) for(int j=i+1;j>0;j--) g[j]^=gmul(g[j-1],a);   // The polynomial to divide by, and the remainder (26 bytes)
  for(int i=0;i<108;i++){ u8 f=d[i]^r[0]; for(int j=0;j<26;j++) r[j]=(j<25?r[j+1]:0)^gmul(g[j+1],f); } memcpy(d+108,r,26);
  for(int c=0;c<3;c++) for(int y=-1;y<8;y++) for(int x=-1;x<8;x++){ int m=MAX(x<3?3-x:x-3,y<3?3-y:y-3); qset((c==1?QN-7:0)+x,(c==2?QN-7:0)+y,m!=2&&m!=4); }
  for(int y=-2;y<3;y++) for(int x=-2;x<3;x++) qset(30+x,30+y,MAX(x<0?-x:x,y<0?-y:y)!=1); for(int i=8;i<QN-8;i++) qset(i,6,!(i&1)),qset(6,i,!(i&1));
  static const u8 fx[15]={0,1,2,3,4,5,7,8,8,8,8,8,8,8,8},fy[15]={8,8,8,8,8,8,8,8,7,5,4,3,2,1,0}; for(int i=0;i<15;i++){ int b=0x77c4>>(14-i)&1; qset(fx[i],fy[i],b); if(i<7) qset(8,QN-1-i,b); else qset(QN-15+i,8,b); } qset(8,QN-8,1);
  k=0; for(int x=QN-1,up=1;x>0;x-=2,up^=1){ if(x==6) x--; for(int i=0;i<QN;i++) for(int c=0;c<2;c++){ int X=x-c,Y=up?QN-1-i:i; if(qfix[Y][X]) continue; int b=k<134*8?d[k/8]>>(7-k%8)&1:0; k++; qr[Y][X]=b^!((X+Y)&1); } }
  qr_ok=1; }
static int qat(int x,int y){ x-=4; y-=4; return x<0||y<0||x>=QN||y>=QN||!qr[y][x]; }   // 1=white. A margin of 4 dots all around
static void qr_px(int x0,int y0,int z){ for(int y=0;y<(QN+8)*z;y++) for(int x=0;x<(QN+8)*z;x++) if(x0+x<g.w&&y0+y<g.h) g.fb[(u64)(y0+y)*g.w+x0+x]=qat(x/z,y/z)?0xffffff:0; gfx_push(x0,y0,(QN+8)*z,(QN+8)*z); }
static void qr_page(const char*url){   // Fill the screen
  memset(old,0xff,sizeof old); if(kind){ memset(g.fb,0,(u64)g.w*g.h*4); gfx_push(0,0,g.w,g.h); }
  for(int i=0;i<2000;i++) cel[i]=' '|7<<8; for(int i=0;url[i]&&i<24*8;i++) cel[(kind?3+i/24:2+i/24)*80+i%24+(kind?0:1)]=(u8)url[i]|8<<8; put(kind?0:1,0,"Read this with a phone.",15,24); put(kind?0:1,14,"Press any key.",15,14);
  if(!kind) for(int y=0;y<25;y++) for(int x=0;x<QN+8;x++){ int a=qat(x,2*y+1),b=qat(x,2*y+2); cel[y*80+30+x]=a&&b?0xdb|15<<8:a?0xdf|15<<8:b?0xdc|15<<8:' '|7<<8; } }

// ---- Diagnosis ----
extern const u32 ksyms[];   // Count, list of (low 32 bits of the address, place of the name), names (made by build.py)
static int name_of(u64 a,char*b,int n){ int lo=0,hi=ksyms[0]; if(a<0xffffffff80100000ULL||!hi||(u32)a>ksyms[hi*2-1]+65536u) return ksnprintf(b,n,"%lx",a); while(hi-lo>1){ int m=(lo+hi)/2; if(ksyms[1+m*2]<=(u32)a) lo=m; else hi=m; } return ksnprintf(b,n,"%s",(const char*)ksyms+ksyms[2+lo*2]); }
static void trace(u64 rsp,char*b,int n){   // Picks only the values on the stack that look like return addresses of a call (a guess)
  int k=0,c=0; b[0]=0; extern u8 bss_start[]; u64 top=(u64)ksyms; for(u64*p=(u64*)(rsp&~7ULL);((u64)p&8191)&&c<6&&k<n-26;p++){ u64 v=*p; if(v<0xffffffff80100005ULL||v>=top) continue; const u8*q=(const u8*)v; if(q[-5]!=0xe8&&q[-2]!=0xff&&q[-3]!=0xff) continue; if(c++) k+=ksnprintf(b+k,n-k," < "); k+=name_of(v,b+k,n-k); } (void)bss_start; }
static const char*advice(const char*c){ static const struct { const char*c,*t; } A[]={{"K1","Give the machine at least 64 MB of memory."},{"K2","Try another display card (VGA or virtio-gpu)."},{"K3","The timer did not answer. Try another machine type."},{"K4","Check the disk and its cable. In the firmware, set SATA to AHCI."},{"K5","This version may be damaged. Hold Shift at start to use the other one."},{"K6","Press S to start without your saved changes."},{"K7","Try another network card (e1000 or virtio-net), or none."},{"P1","Press Esc to stop it, then look at /etc/rc."},{"P3","Press Esc to open the shell instead."}};
  for(u32 i=0;i<sizeof A/sizeof*A;i++) if(!strcmp(A[i].c,c)) return A[i].t; return "Restart. If it happens again, hold Shift at start to use the other version."; }
static void line(int i,const char*f,...){ __builtin_va_list ap; __builtin_va_start(ap,f); int n=vfmt(pan[i],81,f,ap); __builtin_va_end(ap); memset(pan[i]+n,0,81-n); }
static u8*mkb; static void mark(struct step*s,const char*msg){ if(!mk_on||disk_busy) return; struct mk*m=(void*)mkb; memset(m,0,512); memcpy(m->magic,"LAMMARK1",8); m->done=!s; m->build=BOOTHDR->build; if(s){ memcpy(m->code,s->code,4); memcpy(m->name,s->name,24); } if(msg) ksnprintf(m->msg,120,"%s",msg); disk_rw(MARK,mkb,1,1); }   // Also called from interrupts, so no kmalloc here
void boot_mark_on(void){   // The disk can be used now. If the last start did not finish, remember that
  u8*b=mkb=kmalloc(512); if(!b) return; if(!disk_rw(MARK,b,1,0)&&!memcmp(b,"LAMMARK1",8)&&!((struct mk*)b)->done){ memcpy(&prev,b,sizeof prev); prev.code[3]=prev.name[23]=prev.msg[119]=0; if(!prev.msg[0]) strcpy(prev.msg,"it did not get further (power off, or no answer)"); kprintf("\x1b[1;33mThe last start stopped at %s %s:\x1b[0m %s\n",prev.code,prev.name,prev.msg); } mk_on=1; mark(cur(),0); }
static void messages(void){   // Show the last lines of the normal text screen
  int e=rows-1; while(e>0){ int any=0; for(int x=0;x<cols;x++) if((cells[e*cols+x]&255)>32) any=1; if(any) break; e--; } for(int y=8;y<24;y++) for(int x=0;x<80;x++){ int r=e-(23-y); cel[y*80+x]=r>=0&&x<cols?cells[r*cols+x]&0xfff:' '|7<<8; } for(int x=0;x<80;x++) cel[24*80+x]=(x<26?"Press any key to go back  "[x]:' ')|15<<8; }
static void paint(void){ if(!begun||kind<0) for(int i=0;i<PANEL;i++) for(int x=0;x<80;x++) *tx((14+i)*80+x)=(pan[i][x]?(u8)pan[i][x]:' ')|(i?7:0x4f)<<8; else for(int i=0;i<2000;i++) if(cel[i]!=old[i]){ old[i]=cel[i]; if(!kind){ u32 v=cel[i]; if((v&255)<17) v=(v&~255u)|0xdc; *tx(i)=v; } else cell(i); } if(begun&&kind>0) gfx_push(ox,oy,640,400); }
static int poll(void){ int s=inb(0x64); if(s!=0xff&&(s&1)){ int c=inb(0x60); if(!(s&0x20)&&!(c&0x80)) switch(c){ case 0x13: return 'r'; case 0x32: return 'm'; case 0x10: return 'q'; case 0x1f: return 's'; default: return 1; } } s=ser_key(); return s>0?s|32:0; }
static int para(int i,const char*l,const char*t,int max){   // Put in a heading and text, wrapped between words
  int w=kind>0?54:72,n=strlen(t); for(int k=0;k<max&&n>0&&i<PANEL-1;k++){ int m=MIN(n,w); if(n>w&&k<max-1){ while(m>w/2&&t[m]!=' ') m--; } memset(pan[i],' ',8); if(!k) memcpy(pan[i],l,strlen(l)); memcpy(pan[i]+8,t,m); i++; while(m<n&&t[m]==' ') m++; t+=m; n-=m; } return i; }
static char url[108]; static u64 stopt;
static void show(struct regs*r,u64 sp,const char*msg){   // Make and show the text of the diagnosis and the QR code. msg: why it crashed (NULL: it stopped moving)
  struct step*s=cur(); char w[64],c[160],b[160]; const char*code=s?s->code:"K1",*nm=s?s->name:"Memory",*why=msg?msg:"No progress for 10 seconds. If this step only needs more time, the start goes on by itself."; memset(pan,0,sizeof pan); w[0]=0; if(r) name_of(r->rip,w,64); trace(r?r->rsp:sp,c,160);
  if(msg&&r){ u64 a; __asm__ volatile("mov %%cr2,%0":"=r"(a)); if(r->vec==14) ksnprintf(b,160,"Bad memory address %lx (%s).",a,r->err&2?"write":r->err&16?"run":"read"); else ksnprintf(b,160,"%s (exception %d).",r->vec==0?"Divide by zero":r->vec==6?"Unknown instruction":r->vec==8?"The stack is broken":r->vec==13?"Bad pointer or instruction":"CPU error",(int)r->vec); why=b; }
  line(0," %s at %s  %s",msg?"STOPPED":"NO PROGRESS",code,nm); int i=para(1,"Why",why,2); if(r){ char t[96]; ksnprintf(t,96,"%s  (%lx)",w,r->rip); i=para(i,"Where",t,1); } i=para(i,"Called",c,2);
  char t[160]; ksnprintf(t,160,"%s (%u) slot %d%s, %lu MB free, disk %x",BOOTHDR->ver,BOOTHDR->build,BOOT->slot,BOOT->flags&BF_TRIAL?" trial":"",free_pages_count/256,inb(0x1f7)); i=para(i,"System",t,1); para(i,"Try",BOOT->flags&BF_TRIAL?msg?"Wait. The previous version starts by itself in 15 seconds.":"Wait. The previous version starts by itself in a minute.":advice(code),2);
  line(PANEL-1,"R restart%s%s%s",begun?"   M messages":"",mk_on&&!disk_busy?"   S safe start":"",begun&&kind>=0?"   Q QR code":"");
  { char q[20]; int j=0; for(;w[j]&&j<16;j++) q[j]=(w[j]>='a'&&w[j]<='z')||(w[j]>='0'&&w[j]<='9')||w[j]=='_'?w[j]:'-'; q[j]=0; ksnprintf(url,108,"https://github.com/arrow-program/lamella/blob/main/BOOT.md?%s-%s-%u-%x-%s#%c%c",code,BOOTHDR->ver,BOOTHDR->build,r?(u32)r->rip:0,q,code[0]|32,code[1]); } qr_make(url);   // Only the step number, version, address and function
  ser_puts("\r\n"); for(int j=0;j<PANEL;j++) if(pan[j][0]){ ser_puts(pan[j]); ser_puts("\r\n"); } ser_puts(url); ser_puts("\r\n"); if(msg){ ser_puts(msg); ser_puts("\r\n"); }
  ksnprintf(t,120,"%s in %s",msg?why:"no progress for 10 seconds",w[0]?w:c); mark(s,t); stopt=rdtsc(); stopped=msg?2:1; busy=0; if(begun){ splash_on=1; splash_redraw(); } if(!begun||kind<0) paint(); }
static void act(int k){   // Keys of the diagnosis
  if(BOOT->flags&BF_TRIAL&&tsc_us(rdtsc()-stopt)>(stopped>1?15000000:60000000)) k='r';   // When trying a version, go back to the old one without help
  if(k=='r') reboot(); if(k=='s'&&mk_on&&!disk_busy){ fs_req_safe(); reboot(); } if((k!='q'&&k!='m')||!begun||kind<0) return;
  busy=1; if(k=='q'){ qr_page(url); paint(); if(kind) qr_px(ox+640-(QN+8)*8,oy+20,8); } else { messages(); paint(); } while(!poll()); splash_redraw(); }
void boot_stop(struct regs*r,u64 sp,const char*msg){ static int again; if(again++) for(;;) act(poll()); show(r,sp,msg); for(;;) act(poll()); }   // Crashed: stop here. If it crashes again while showing the diagnosis, leave it
static void alive(void){   // It moved
  last=ticks; lastt=rdtsc(); if(stopped!=1) return; stopped=0; for(int i=14*80;i<2000;i++) old[i]=~0u; }
void boot_alive(void){ if(boot_irq&&!stopped) last=ticks,lastt=rdtsc(); else if(boot_irq) alive(); }   // One disk transfer succeeded
static int quiet(void){ if(!tsc_ok()) return ticks>last&&ticks-last>=10*HZ; u64 n=rdtsc(); return n>lastt&&tsc_us(n-lastt)>=10000000; }   // Nothing moved for 10 seconds. Drawing delays the timer, so measure with the TSC
void boot_tick(struct regs*r){ if(stopped) act(poll()); else if(quiet()) show(r,0,NULL); if(!busy&&splash_on&&ticks%8==0) draw(); }   // An interrupt during the start of the kernel. The kernel goes on when this returns
void splash_tick(void){   // Steps of programs
  if(!splash_on||ready||!EVERY(4)) return; if(!slow&&quiet()){ slow=1; memset(pan,0,sizeof pan); struct step*s=cur(); line(0," SLOW at %s  %s",s->code,s->name); int k=para(1,"Why","No progress for 10 seconds. The system is still running.",2),k0=k; char w[96];
    for(struct task*t=tasks;t&&k<7;t=t->next){ if(t->state==ZOMBIE||t->pid==1||t->leader!=t) continue; struct regs*q=(void*)(t->kstack+(PGSZ<<KSTK)-sizeof*q); if(t->state==SLEEP) ksnprintf(w,96,"%d %s waits in system call %d",t->pid,t->name,(int)q->err); else ksnprintf(w,96,"%d %s is busy at %lx",t->pid,t->name,q->rip); k=para(k,k==k0?"Program":"",w,1); }
    para(k,"Try",advice(s->code),2); line(PANEL-1,"Esc open the shell"); for(int i=0;i<PANEL;i++) if(pan[i][0]){ ser_puts(pan[i]); ser_puts("\r\n"); } mark(s,"no progress for 10 seconds"); }
  draw(); }
static void test_stop(struct step*s){ u32 t=BOOTHDR->test; if(!t||!s||s->code[0]!='K'||s->code[1]-'0'!=(int)(t%10)) return; if(t<10) for(;;) __asm__ volatile("pause"); if(t<20) *(volatile int*)0xdead0000dead0000ULL=1; if(t<30) panic("test"); u64 a=now_ns(); while(now_ns()-a<13000000000ULL); }   // For tests (tests/boot.py): hang / crash / panic / take 13 seconds at a chosen step
// Writes to /dev/bootlog: "step <depth> <name>" "note <text>" "wait <ms>" (keep the screen that long after the start is complete)
#ifdef PROF
void sym_name(u64 a,char*b,int n){ name_of(a,b,n); }
#endif
int boot_say(const char*s){
#ifdef PROF
  if(!strncmp(s,"prof",4)){ prof_dump(); return 0; }
#endif
  if(!strncmp(s,"step ",5)&&s[5]>='0'&&s[5]<='2'&&s[6]==' '){ step(s[5]-'0',s+7); return 0; } if(!strncmp(s,"note ",5)){ step_note("%s",s+5); return 0; }
  if(!strncmp(s,"wait ",5)){ int n=0; for(s+=5;*s>='0'&&*s<='9'&&n<10000;s++) n=n*10+*s-'0'; done(); draw(); u64 e=ticks+MIN(n,10000)*HZ/1000; while(splash_on&&ticks<e) if(sleep_on(&held,e)==-EINTR) return -EINTR; return 0; } return -EINVAL; }
