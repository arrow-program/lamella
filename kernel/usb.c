// USB 3 controller (xHCI) and USB sticks (Bulk-Only). No interrupts. Waits for the end only when reading
#include "k.h"
struct trb { u64 p; u32 st,ct; };
struct ring { struct trb*t; int i,cy; };
u32 usb_pci=~0u,usb_seq,usb_secs;   // seq: goes up at every plug or unplug  secs: size of the current stick
static volatile u32*op,*rt,*db; static int up,ports,csz; static struct ring cr; static struct trb*ev; static int ei,ec; static u64*dcbaa,input; static u32 seen=~0u;
static struct { int slot,in,out,ine,oute; u64 ctx; struct ring ep0,rin,rout; u8*buf,*cb; u32 tag; } D;
#define PSC(i) op[0x100+(i)*4]
#define KEEP 0x0e00c3e0u   // Do not clear status bits by accident when writing PORTSC
#define SPIN(c,ms) ({ u64 _e=now_ns()+(ms)*1000000ULL; int _r=0; while(!(c)) if(now_ns()>_e){ _r=-ETIMEDOUT; break; } else __asm__ volatile("pause"); _r; })
static void mdelay(int ms){ u64 e=now_ns()+ms*1000000ULL; while(now_ns()<e) __asm__ volatile("pause"); }
static void w64(volatile u32*r,u64 v){ r[0]=v; r[1]=v>>32; }
static int ring_new(struct ring*r){ if(!r->t){ u64 p=alloc_page(); if(!p) return -ENOMEM; r->t=P2V(p); } memset(r->t,0,4096); r->i=0; r->cy=1; return 0; }
static void ring_free(struct ring*r){ if(r->t) free_pages(V2P(r->t)); r->t=NULL; }
static void push(struct ring*r,u64 p,u32 st,u32 ct){ volatile struct trb*t=&r->t[r->i]; t->p=p; t->st=st; __asm__ volatile("sfence":::"memory"); t->ct=ct|r->cy; if(++r->i==255){ t=&r->t[255]; t->p=V2P(r->t); t->st=0; __asm__ volatile("sfence":::"memory"); t->ct=6<<10|2|r->cy; r->i=0; r->cy^=1; } }
// Wait for a completion event of the given type. Returns the completion code (1=success 6=refused 13=short)
static int event(int type,int ms,struct trb*o){
  u64 end=now_ns()+ms*1000000ULL;
  for(;;){ volatile struct trb*e=&ev[ei]; if((int)(e->ct&1)==ec){ __asm__ volatile("lfence":::"memory"); struct trb t={e->p,e->st,e->ct}; if(++ei==256) ei=0,ec^=1; w64(&rt[0x38/4],V2P(&ev[ei])|8); if((int)(t.ct>>10&63)==type){ if(o) *o=t; return t.st>>24; } continue; }
    if(now_ns()>end) return -ETIMEDOUT; __asm__ volatile("pause"); } }
static int cmd(u64 p,u32 ct,struct trb*o){ push(&cr,p,0,ct); db[0]=0; return event(33,1000,o); }
static u32*ctxp(u64 page,int i){ return (u32*)((u8*)P2V(page)+i*csz); }

int usb_init(void){
  if(up) return up>0?0:-ENODEV; up=-1; if(usb_pci==~0u) return -ENODEV; u64 a=pci_bar(usb_pci,0); u32*cap=pci_map(a,65536); if(!cap) return -ENODEV; pci_w(usb_pci,4,(pci_r(usb_pci,4)&0xffff)|6);
  op=(void*)((u8*)cap+(cap[0]&255)); u32 h1=cap[1],h2=cap[2],hc=cap[4]; db=(void*)((u8*)cap+(cap[5]&~3u)); rt=(void*)((u8*)cap+(cap[6]&~31u)); ports=MIN(h1>>24,31); csz=hc&4?64:32;
  for(u32 x=hc>>16;x;){ volatile u32*e=cap+x; if((e[0]&255)==1){ e[0]|=1u<<24; SPIN(!(e[0]&1u<<16),500); e[1]=(e[1]&0x1f1fee)|0xe0000000; } u32 n=e[0]>>8&255; if(!n) break; x+=n; }   // Take over from the BIOS
  op[0]&=~1u; if(SPIN(op[1]&1,100)) return -ENODEV; op[0]|=2; if(SPIN(!(op[0]&2)&&!(op[1]&0x800),1000)) return -ENODEV;
  u64 d=alloc_page(),e=alloc_page(),t=alloc_page(); input=alloc_page(); if(!d||!e||!t||!input||ring_new(&cr)) return -ENOMEM; dcbaa=P2V(d); ev=P2V(e); ei=0; ec=1;
  int sp=(h2>>27&31)|(h2>>21&31)<<5; if(sp){ u64 l=alloc_page(); if(!l||sp>512) return -ENOMEM; for(int i=0;i<sp;i++){ u64 q=alloc_page(); if(!q) return -ENOMEM; ((u64*)P2V(l))[i]=q; } dcbaa[0]=l; }
  op[14]=MIN(h1&255,8); w64(&op[12],d); w64(&op[6],V2P(cr.t)|1); u64*er=P2V(t); er[0]=e; er[1]=256; rt[0x28/4]=1; w64(&rt[0x38/4],e); w64(&rt[0x30/4],t);
  op[0]|=1; if(SPIN(!(op[1]&1),100)) return -ENODEV; for(int i=0;i<ports;i++) if(!(PSC(i)&0x200)) PSC(i)=(PSC(i)&KEEP)|0x200;
  up=1; SPIN(({ int any=0; for(int i=0;i<ports;i++) any|=PSC(i)&1; any; }),200); mdelay(50); usb_tick(); if(!usb_seq) usb_seq=1; return 0; }
// Every 0.5 seconds: tell when something was plugged in or out
void usb_tick(void){ if(up<=0) return; int ch=0; for(int i=0;i<ports;i++){ u32 s=PSC(i); if(s&0x20000){ PSC(i)=(s&KEEP)|0x20000; ch=1; } } if(ch){ usb_seq++; wakeup(&usb_seq); } }

static int ctrl(u8 rt_,u8 rq,u16 v,u16 ix,void*b,int n){   // b is inside D.cb (physically in a row)
  int in=rt_>>7; push(&D.ep0,rt_|(u64)rq<<8|(u64)v<<16|(u64)ix<<32|(u64)n<<48,8,2<<10|1<<6|(n?in?3:2:0)<<16); if(n) push(&D.ep0,V2P(b),n,3<<10|in<<16); push(&D.ep0,0,0,4<<10|1<<5|(n&&in?0:1)<<16); db[D.slot]=1; int c=event(32,1500,NULL); return c==1||c==13?0:c<0?c:-EIO; }
static int unstall(int dci,int ep,struct ring*r){ cmd(0,14<<10|dci<<16|(u32)D.slot<<24,NULL); cmd((V2P(&r->t[r->i]))|r->cy,16<<10|dci<<16|(u32)D.slot<<24,NULL); return ctrl(2,1,0,ep,NULL,0); }
static int bulk(int in,u64 p,u32 n){ struct ring*r=in?&D.rin:&D.rout; int dci=in?D.in:D.out; push(r,p,n,1<<10|1<<5|1<<2); db[D.slot]=dci; int c=event(32,8000,NULL); if(c==1||c==13) return 0; if(c>0) unstall(dci,in?D.ine:D.oute,r); return c<0?c:-EPIPE; }
static int scsi(const u8*c,int cl,u32 n){   // Reading only. The result is in D.buf
  u32*w=(void*)D.cb; memset(w,0,31); w[0]=0x43425355; w[1]=++D.tag; w[2]=n; D.cb[12]=n?0x80:0; D.cb[14]=cl; memcpy(D.cb+15,c,cl); int e=bulk(0,V2P(D.cb),31); if(e) return e; if(n&&(e=bulk(1,V2P(D.buf),n))&&e!=-EPIPE) return e;
  memset(D.cb+64,0,16); if((e=bulk(1,V2P(D.cb+64),13))==-EPIPE) e=bulk(1,V2P(D.cb+64),13); if(e) return e; u32*s=(void*)(D.cb+64); return s[0]==0x53425355&&s[1]==D.tag&&!D.cb[76]?0:-EIO; }
static void detach(void){ if(D.slot){ cmd(0,10<<10|(u32)D.slot<<24,NULL); dcbaa[D.slot]=0; } if(D.ctx) free_pages(D.ctx); ring_free(&D.ep0); ring_free(&D.rin); ring_free(&D.rout); if(D.buf) free_pages(V2P(D.buf)); if(D.cb) free_pages(V2P(D.cb)); memset(&D,0,sizeof D); usb_secs=0; }
static void epctx(int dci,int type,int mps,struct ring*r){ u32*e=ctxp(input,dci+1); e[1]=3<<1|type<<3|mps<<16; e[2]=V2P(r->t)|1; e[3]=V2P(r->t)>>32; e[4]=type==4?8:4096; }
static int attach(int p){
  u32 s=PSC(p); if(!(s&1)) return -ENODEV; if(!(s&2)){ mdelay(100); PSC(p)=(PSC(p)&KEEP)|0x10; if(SPIN(PSC(p)&0x200000,500)) return -EIO; } PSC(p)=(PSC(p)&KEEP)|0xfe0000; mdelay(20); s=PSC(p); if((s&3)!=3) return -EIO;
  int sp=s>>10&15,mps=sp>=4?512:sp==3?64:8; struct trb o; if(cmd(0,9<<10,&o)!=1) return -EIO; D.slot=o.ct>>24; D.ctx=alloc_page(); u64 b=alloc_pages(4),c=alloc_page(); if(b) D.buf=P2V(b); if(c) D.cb=P2V(c); if(!D.ctx||!b||!c||ring_new(&D.ep0)) return -ENOMEM; dcbaa[D.slot]=D.ctx;
  memset(P2V(input),0,4096); u32*ic=P2V(input),*sc=ctxp(input,1); ic[1]=3; sc[0]=1<<27|sp<<20; sc[1]=(p+1)<<16; epctx(1,4,mps,&D.ep0); if(cmd(input,11<<10|(u32)D.slot<<24,NULL)!=1) return -EIO; mdelay(10);
  u8*d=D.cb+128; if(ctrl(0x80,6,0x100,0,d,8)) return -EIO; int m=sp>=4?512:d[7]; if(m!=mps){ memset(ic,0,csz); ic[1]=2; epctx(1,4,m,&D.ep0); ctxp(input,2)[2]=V2P(&D.ep0.t[D.ep0.i])|D.ep0.cy; if(cmd(input,13<<10|(u32)D.slot<<24,NULL)!=1) return -EIO; }
  if(ctrl(0x80,6,0x200,0,d,9)) return -EIO; int n=MIN(d[2]|d[3]<<8,1024),cfg=d[5]; if(ctrl(0x80,6,0x200,0,d,n)) return -EIO; int on=0,mi=0,mo=0;
  for(int i=0;i+2<=n&&d[i]>=2;i+=d[i]){ if(d[i+1]==4&&i+9<=n) on=!mi&&d[i+3]==0&&d[i+5]==8&&d[i+6]==6&&d[i+7]==0x50; if(d[i+1]==5&&i+7<=n&&on&&(d[i+3]&3)==2){ int a=d[i+2],w=(d[i+4]|d[i+5]<<8)&0x7ff; if(a&0x80) D.ine=a,D.in=(a&15)*2+1,mi=w; else D.oute=a,D.out=(a&15)*2,mo=w; } }
  if(!mi||!mo) return -ENODEV;   // Not a USB stick
  if(ring_new(&D.rin)||ring_new(&D.rout)) return -ENOMEM; memset(ic,0,4096); ic[1]=1|1u<<D.in|1u<<D.out; memcpy(sc,P2V(D.ctx),csz); sc[0]=(sc[0]&0x07ffffff)|(u32)MAX(D.in,D.out)<<27; sc[3]=0; epctx(D.in,6,mi,&D.rin); epctx(D.out,2,mo,&D.rout);
  if(cmd(input,12<<10|(u32)D.slot<<24,NULL)!=1||ctrl(0,9,cfg,0,NULL,0)) return -EIO;
  static const u8 inq[6]={0x12,0,0,0,36,0},tur[6],sen[6]={3,0,0,0,18,0},cap[10]={0x25}; scsi(inq,6,36); int k; for(k=0;k<30;k++){ int e=scsi(tur,6,0); if(!e) break; if(e==-ETIMEDOUT) return e; scsi(sen,6,18); mdelay(100); } if(k==30||scsi(cap,10,8)) return -EIO;
  u8*q=D.buf; u32 last=q[0]<<24|q[1]<<16|q[2]<<8|q[3],bs=q[4]<<24|q[5]<<16|q[6]<<8|q[7]; if(bs!=512){ kprintf("usb: %u-byte sectors are not supported\n",bs); return -EIO; } usb_secs=last+1?last+1:last; return 0; }
// Get the first connected USB stick ready. Stays as it is if nothing was plugged or unplugged
int usb_open(void){ int e=usb_init(); if(e) return e; usb_tick(); if(D.slot&&seen==usb_seq&&usb_secs) return 0; detach(); seen=usb_seq; e=-ENXIO; for(int i=0;i<ports;i++){ if(!(PSC(i)&1)) continue; int r=attach(i); if(!r) return 0; if(r!=-ENODEV) e=r; detach(); } return e; }
int usb_read(u32 lba,void*b,u32 n){
  usb_tick(); if(!usb_secs||seen!=usb_seq) return -EIO; u8 c[10]={0x28,0,lba>>24,lba>>16,lba>>8,lba,0,n>>8,n}; int e=scsi(c,10,n*512); if(e&&e!=-ETIMEDOUT){ static const u8 sen[6]={3,0,0,0,18,0}; scsi(sen,6,18); e=scsi(c,10,n*512); } if(e){ if(e==-ETIMEDOUT) seen--; return -EIO; } memcpy(b,D.buf,n*512); return 0; }
