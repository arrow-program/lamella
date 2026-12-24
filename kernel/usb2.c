// USB 1.1 and 2.0: UHCI and EHCI controllers, hubs, keyboards, mice, tablets and sticks. No interrupts: reports are looked at on every tick, everything else is waited for
// EHCI only talks to fast (480 Mb/s) devices. It hands slower ones over to the UHCI controllers that share its ports
#include "k.h"
u32 usb2_pcis[16]; int usb2_n;
struct hc { int ehci; u16 io; volatile u32*op; u32*fl; u8*w,*b; int ports,on; u32 busy; } ;   // fl: list of 1024 frames  w: work area for one transfer  b: setup packet, data from b+64  busy: ports that were looked at
struct udev2 { struct hc*h; struct udev2*par; int port,kind,addr,sp,mps0,nports,fails,tg,tin,tout; u32 busy; u8*pg; struct usbif u; u8 last[8]; };   // sp: 0=12 Mb/s 1=1.5 Mb/s 2=480 Mb/s  par: the hub it is on  pg: list and data for reports
static struct hc H[16]; static struct udev2 U[24]; static int nh,again;
enum { OUT, IN, SETUP };
#define SPIN(c,ms) ({ u64 _e=now_ns()+(ms)*1000000ULL; int _r=0; while(!(c)) if(now_ns()>_e){ _r=-ETIMEDOUT; break; } else __asm__ volatile("pause"); _r; })
static void mdelay(int ms){ u64 e=now_ns()+ms*1000000ULL; while(now_ns()<e) __asm__ volatile("pause"); }
static inline void order(void){ __asm__ volatile("mfence":::"memory"); }
static u32 phys(void*p){ return (u32)V2P(p); }
#define ACTIVE 0x800000u
#define UPORT(h,i) ((h)->io+0x10+(i)*2)
#define EPORT(h,i) (h)->op[17+(i)]
#define ECHG 0x2au   // Bits of an EHCI port that are cleared by writing 1

// ---- Lists that the controller reads by itself ----
// UHCI packet (16 bytes): next, state, what, where
static void td_fill(volatile u32*t,struct udev2*d,int pid,int ep,int tg,u32 p,int n){ static const u8 id[]={0xe1,0x69,0x2d}; t[0]=1; t[2]=id[pid]|d->addr<<8|(ep&15)<<15|tg<<19|((u32)(n-1)&0x7ff)<<21; t[3]=p; order(); t[1]=ACTIVE|3u<<27|(pid==IN?1u<<29:0)|(d->sp==1?1u<<26:0); }
// EHCI transfer of up to 16 KB: next, other next, state, 5 pages
static void qtd_fill(volatile u32*t,int pid,int tg,u32 p,int n){ t[0]=t[1]=1; t[3]=p; for(int i=1;i<5;i++) t[3+i]=(p&~4095u)+i*4096; for(int i=8;i<13;i++) t[i]=0; order(); t[2]=(u32)tg<<31|(u32)n<<16|3<<10|pid<<8|0x80; }
static void qh_fill(volatile u32*q,struct udev2*d,int ep,int mps,int periodic){ q[1]=d->addr|(ep&15)<<8|2<<12|(periodic?0:3<<14)|mps<<16; q[2]=1u<<30|periodic; q[3]=0; q[4]=q[5]=1; for(int i=6;i<17;i++) q[i]=0; }
// Hang the reports of all devices on this controller into the list of frames: looked at every 8 ms
static void relink(struct hc*h){
  u32 end=h->ehci?1:phys(h->w)|2,l=end; int n=0; for(int i=0;i<24;i++){ struct udev2*d=&U[i]; if(d->h!=h||!d->pg) continue; *(volatile u32*)d->pg=l; l=phys(d->pg)|2; n++; } order();
  for(int i=0;i<1024;i++) h->fl[i]=i%8?end:l; order(); if(h->ehci){ u32 c=h->op[0]; if(!!n!=(c>>4&1)){ h->op[0]=n?c|16:c&~16u; SPIN((h->op[1]>>14&1)==!!n,50); } } }

// ---- One transfer, waiting for its end. Returns the number of bytes, or an error (-EPIPE: refused) ----
static int xfer(struct udev2*d,int pid,int ep,int*tg,u32 p,int n,int mps,int ms){
  struct hc*h=d->h; int got=0; if(!mps) return -EIO; u64 end=now_ns()+ms*1000000ULL;
  do { int len=n-got,r=0,more=1;
    if(h->ehci){ len=MIN(len,16384); volatile u32*q=(void*)h->w,*t=(void*)(h->w+256); qtd_fill(t,pid,*tg,p+got,len); qh_fill(q,d,ep,mps,0); q[0]=phys(h->w)|2; q[4]=phys(h->w+256); order(); h->op[6]=phys(h->w); h->op[0]|=32;
      while(t[2]&0x80){ if(now_ns()>end){ r=-ETIMEDOUT; break; } __asm__ volatile("pause"); } h->op[0]&=~32u; if(SPIN(!(h->op[1]&0x8000),100)&&!r) r=-EIO; u32 s=t[2]; if(!r&&s&0x40) r=s&0x38?-EIO:-EPIPE; if(r) return r; int k=len-(s>>16&0x7fff); got+=k; *tg=q[6]>>31; more=k==len; }
    else { volatile u32*q=(void*)h->w; int k=0,o=0; do { int m=MIN(mps,len-o); volatile u32*t=(void*)(h->w+256+k*16); td_fill(t,d,pid,ep,(*tg+k)&1,p+got+o,m); if(k) t[-4]=phys((void*)t)|4; o+=m; k++; } while(o<len&&k<200); order(); q[1]=phys(h->w+256);
      for(int i=0;i<k&&more&&!r;i++){ volatile u32*t=(void*)(h->w+256+i*16); while(t[1]&ACTIVE){ if(now_ns()>end){ r=-ETIMEDOUT; break; } __asm__ volatile("pause"); } if(r) break; u32 s=t[1]; if(s&0x760000){ r=s&0x360000?-EIO:-EPIPE; break; } int m=(s+1)&0x7ff,w=((t[2]>>21)+1)&0x7ff; got+=m; *tg^=1; if(m<w) more=0; }
      q[1]=1; order(); if(r||!more) mdelay(2); if(r) return r; }
    if(!more) break; } while(got<n);
  return got; }
// The data of a control transfer is at h->b+64
static int ctrl(struct udev2*d,int rt,int rq,int v,int ix,int n){
  u8*b=d->h->b; b[0]=rt; b[1]=rq; b[2]=v; b[3]=v>>8; b[4]=ix; b[5]=ix>>8; b[6]=n; b[7]=n>>8; int tg=0,in=rt>>7,r=xfer(d,SETUP,0,&tg,phys(b),8,d->mps0,500),g=0; if(r<0) return r;
  tg=1; if(n&&(g=xfer(d,in?IN:OUT,0,&tg,phys(b+64),n,d->mps0,1000))<0) return g; tg=1; r=xfer(d,n&&in?OUT:IN,0,&tg,phys(b),0,d->mps0,1000); return r<0?r:g; }
static void unstall(struct udev2*d,int ep){ ctrl(d,2,1,0,ep,0); }
int usb2_bulk(struct udev2*d,int in,u64 p,u32 n){
  if(!d->h) return -EIO; int ep=in?d->u.in:d->u.out,r=xfer(d,in?IN:OUT,ep,in?&d->tin:&d->tout,p,n,in?d->u.min:d->u.mout,8000); if(r==-EPIPE){ unstall(d,ep); *(in?&d->tin:&d->tout)=0; } return r<0?r:0; }

// ---- Reports: one is always being waited for ----
static void ask(struct udev2*d){
  int n=MIN(d->u.min,64); if(d->h->ehci){ volatile u32*q=(void*)d->pg,*t=(void*)(d->pg+256); q[4]=q[5]=1; order(); qtd_fill(t,IN,0,phys(d->pg+1024),n); q[4]=phys(d->pg+256); }
  else { td_fill((void*)(d->pg+256),d,IN,d->u.in,d->tg,phys(d->pg+1024),n); ((volatile u32*)d->pg)[1]=phys(d->pg+256); } order(); }
static void drop(struct udev2*d){
  struct hc*h=d->h; if(!h) return; for(int i=0;i<24;i++) if(U[i].h&&U[i].par==d) drop(&U[i]); hid_gone(d->kind,d->last); void*pg=d->pg; d->pg=NULL; if(pg){ relink(h); mdelay(2); free_pages(V2P(pg)); } memset(d,0,sizeof*d); }
static void hub_scan(struct udev2*d);
static int poll(struct udev2*d){   // Returns 1 when something was plugged into or pulled out of a hub
  volatile u32*t=(void*)(d->pg+256); int n; if(d->fails>5) return 0;
  if(d->h->ehci){ u32 s=t[2]; if(s&0x80) return 0; n=s&0x40?-1:MIN(d->u.min,64)-(int)(s>>16&0x7fff); if(n<0){ volatile u32*q=(void*)d->pg; q[4]=1; order(); q[6]=0; } }
  else { u32 s=t[1]; if(s&ACTIVE) return 0; n=s&0x760000?-1:(int)((s+1)&0x7ff); if(n>=0) d->tg^=1; else { ((volatile u32*)d->pg)[1]=1; order(); } }
  if(n<0){ d->fails++; unstall(d,d->u.in); d->tg=0; ask(d); return 0; }
  d->fails=0; u8 b[64]; memcpy(b,d->pg+1024,n); ask(d); if(d->kind==USB_HUB) return n>0; hid_report(d->kind,d->last,b,n); return 0; }

// ---- A new device, right after its port was reset ----
static int arrive(struct hc*h,struct udev2*par,int port,int sp){
  struct udev2*d=NULL; int a=0; for(int i=0;i<24;i++) if(!U[i].h){ d=&U[i]; a=i+1; break; } if(!d) return -ENOMEM;   // The address is the place in U, so it is never used twice
  memset(d,0,sizeof*d); d->h=h; d->par=par; d->port=port; d->sp=sp; d->mps0=sp==2?64:8; u8*b=h->b+64; int r; mdelay(10);
  for(int k=0;(r=ctrl(d,0x80,6,0x100,0,8))<8;k++){ if(k==2) goto bad; mdelay(20); } d->mps0=b[7]; if(d->mps0!=8&&d->mps0!=16&&d->mps0!=32&&d->mps0!=64) goto bad;
  if(ctrl(d,0,5,a,0,0)<0) goto bad; d->addr=a; mdelay(5); if(ctrl(d,0x80,6,0x200,0,9)<9) goto bad; int n=MIN(b[2]|b[3]<<8,1024),cfg=b[5]; if((r=ctrl(d,0x80,6,0x200,0,n))<n) goto bad;
  int kind=usb_parse(b,n,&d->u); if(!kind) return -ENODEV;   // Stays with an address, but is not used
  if(kind==HID_TABLET&&(ctrl(d,0x80,6,0x100,0,18)<18||!hid_tablet_ok(b))) return -ENODEV; if(ctrl(d,0,9,cfg,0,0)<0) goto bad;
  if(kind==HID_KBD||kind==HID_MOUSE) ctrl(d,0x21,11,0,d->u.ifn,0); if(kind==HID_KBD) ctrl(d,0x21,10,0,d->u.ifn,0);   // The simple (boot) format, and only tell about changes
  if(kind==USB_HUB){ if(ctrl(d,0xa0,6,0x2900,0,8)<7) goto bad; d->nports=MIN(b[2],15); int w=b[5]*2; for(int i=1;i<=d->nports;i++) ctrl(d,0x23,3,8,i,0); mdelay(MAX(w,20)+20); }
  if(kind!=USB_STICK){ u64 p=alloc_page(); if(!p) goto bad; u8*pg=P2V(p); if(h->ehci) qh_fill((void*)pg,d,d->u.in,d->u.min,1); else ((u32*)pg)[1]=1; d->pg=pg; ask(d); relink(h); }
  d->kind=kind; if(kind==USB_HUB) hub_scan(d); return 0;
bad: drop(d); return -EIO; }
static struct udev2*at(struct hc*h,struct udev2*par,int port){ for(int i=0;i<24;i++) if(U[i].h==h&&U[i].par==par&&U[i].port==port) return &U[i]; return NULL; }
static u32 hub_port(struct udev2*d,int i){ return ctrl(d,0xa3,0,0,i,4)<4?~0u:*(u32*)(d->h->b+64); }
static void hub_scan(struct udev2*d){
  int depth=0; for(struct udev2*p=d;p;p=p->par) depth++; for(int i=1;i<=d->nports;i++){
    u32 s=hub_port(d,i); if(s==~0u) return; if(s>>16&1){ ctrl(d,0x23,1,16,i,0); d->busy&=~(1u<<i); struct udev2*o=at(d->h,d,i); if(o) drop(o); } for(int k=17;k<20;k++) if(s>>k&1) ctrl(d,0x23,1,k,i,0);
    if(!(s&1)||d->busy>>i&1||depth>5) continue; d->busy|=1u<<i; mdelay(50); if(ctrl(d,0x23,3,4,i,0)<0) continue; for(int k=0;k<30;k++){ mdelay(10); s=hub_port(d,i); if(s==~0u||s>>20&1) break; } if(s==~0u||(s&3)!=3) continue; ctrl(d,0x23,1,20,i,0);
    int sp=s>>10&1?2:s>>9&1; if(sp!=d->sp&&d->sp==2) continue;   // A slow device on a fast hub would need split transfers
    arrive(d->h,d,i,sp); } }

// ---- Ports of the controllers ----
static int port_scan(struct hc*h){   // Returns 1 when something changed
  int ch=0; for(int i=0;i<h->ports;i++){ u32 s=h->ehci?EPORT(h,i):inw(UPORT(h,i));
    if(s&2){ if(h->ehci) EPORT(h,i)=(s&~ECHG)|2; else outw(UPORT(h,i),(s&~10u)|2); h->busy&=~(1u<<i); ch=1; struct udev2*o=at(h,NULL,i); if(o) drop(o); s=h->ehci?EPORT(h,i):inw(UPORT(h,i)); }
    if(!(s&1)||h->busy>>i&1||(h->ehci&&s&0x2000)) continue; h->busy|=1u<<i; ch=1; mdelay(20);
    if(h->ehci){ if((s>>10&3)==1){ EPORT(h,i)=(s&~ECHG)|0x2000; again=1; continue; } EPORT(h,i)=(s&~(ECHG|4))|0x100; mdelay(50); EPORT(h,i)&=~(ECHG|0x100u); SPIN(!(EPORT(h,i)&0x100),20); mdelay(5); if(!(EPORT(h,i)&4)){ EPORT(h,i)=(EPORT(h,i)&~ECHG)|0x2000; again=1; continue; } arrive(h,NULL,i,2); }
    else { if(!h->on){ outw(h->io,0xc1); h->on=1; } outw(UPORT(h,i),0x200); mdelay(50); outw(UPORT(h,i),0); mdelay(1); for(int k=0;k<10&&!((s=inw(UPORT(h,i)))&4);k++){ outw(UPORT(h,i),(s&~10u)|4); mdelay(5); } outw(UPORT(h,i),s&~2u); if(s&4) arrive(h,NULL,i,s>>8&1); } }
  if(!h->ehci&&h->on&&ch){ int n=0; for(int i=0;i<h->ports;i++) n+=inw(UPORT(h,i))&1; if(!n) outw(h->io,0xc0),h->on=0; }   // Nothing connected: do not run, it costs time in an emulator
  return ch; }
int usb2_scan(void){ int ch=0; for(int k=0;k<3;k++){ again=0; for(int i=0;i<nh;i++) ch|=port_scan(&H[i]); if(!again) break; mdelay(20); } return ch; }
int usb2_poll(void){ int ch=0; for(int i=0;i<24;i++) if(U[i].pg&&U[i].kind&&poll(&U[i])){ hub_scan(&U[i]); ch=1; } return ch; }
int usb2_kinds(void){ int s=0; for(int i=0;i<24;i++) s|=1<<U[i].kind; return s; }
struct udev2*usb2_stick(void){ for(int i=0;i<24;i++) if(U[i].h&&U[i].kind==USB_STICK) return &U[i]; return NULL; }

static int hc_init(u32 pci,int ehci){
  struct hc*h=&H[nh]; memset(h,0,sizeof*h); h->ehci=ehci; u64 f=alloc_page(),w=alloc_page(),b=alloc_page(); if(!f||!w||!b) goto bad; h->fl=P2V(f); h->w=P2V(w); h->b=P2V(b);
  if(ehci){ u32*cap=pci_map(pci_bar(pci,0),4096); if(!cap) goto bad; pci_w(pci,4,(pci_r(pci,4)&0xffff)|6); h->op=(void*)((u8*)cap+(cap[0]&255)); h->ports=MIN(cap[1]&15,15);
    int e=cap[2]>>8&255; if(e>=0x40){ u32 l=pci_r(pci,e); if((l&255)==1){ pci_w(pci,e,l|1u<<24); SPIN(!(pci_r(pci,e)&1u<<16),500); pci_w(pci,e+4,0xe0000000); } }   // Take over from the BIOS
    h->op[0]&=~0x31u; if(SPIN(h->op[1]&0x1000,100)) goto bad; h->op[0]|=2; if(SPIN(!(h->op[0]&2),500)) goto bad; h->op[2]=0; h->op[4]=0; for(int i=0;i<1024;i++) h->fl[i]=1; h->op[5]=f; h->op[0]=8<<16|1; if(SPIN(!(h->op[1]&0x1000),100)) goto bad; h->op[16]=1; mdelay(5);
    if(cap[1]&16) for(int i=0;i<h->ports;i++) EPORT(h,i)=(EPORT(h,i)&~ECHG)|0x1000; }
  else { h->io=pci_r(pci,0x20)&0xffe0; if(!h->io) goto bad; pci_w(pci,4,(pci_r(pci,4)&0xffff)|5); pci_w(pci,0xc0,0x8f00); outw(h->io,2); if(SPIN(!(inw(h->io)&2),100)) goto bad; outw(h->io+4,0); outw(h->io+2,0x1f); u32*q=(void*)h->w; q[0]=q[1]=1; for(int i=0;i<1024;i++) h->fl[i]=w|2; outl(h->io+8,f); outw(h->io+6,0);
    for(h->ports=0;h->ports<8;h->ports++){ u32 s=inw(UPORT(h,h->ports)); if(!(s&0x80)||s==0xffff) break; } if(h->ports<2) h->ports=2; }
  nh++; return 0;
bad: if(f) free_pages(f); if(w) free_pages(w); if(b) free_pages(b); return -EIO; }
int usb2_init(void){
  for(int e=1;e>=0;e--) for(int i=0;i<usb2_n;i++) if((pci_r(usb2_pcis[i],8)>>8==0x0c0320)==e) hc_init(usb2_pcis[i],e);   // The fast ones first, so that they decide who gets the ports
  if(!nh) return -ENODEV; mdelay(100); usb2_scan(); return 0; }
