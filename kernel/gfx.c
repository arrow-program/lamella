// Display: compares the table of characters written by the terminal (dev.c), cells, with shown, which is on the screen, and draws only the cells that differ.
// The output is chosen automatically: VGA text / DISPI (bochs-display, QEMU standard VGA, VirtualBox: straight to the frame buffer) / virtio-gpu (draw in memory, then transfer) / VMware SVGA II (straight, and tell which part changed. VMSVGA in VirtualBox).
// Also Cirrus (the standard card of UTM for the i440FX PC).
// On VirtualBox and virtio-gpu, hears about changes of the window size and adapts the resolution (gfx_want)
#include "k.h"
#include "vt.h"
#include "font.h"
#define MAXW 2560
#define MAXH 1600
static int curshown=-1,pending; static u64 last;
static u8 glyph[95][16];
enum { TEXT, BOCHS, VGPU, SVGA, CIRRUS, UEFI, NONE }; static int mode=NONE,W,H; static u32 *fb; static int vga_pci;
static const u32 pal[16]={0,0x0000aa,0x00aa00,0x00aaaa,0xaa0000,0xaa00aa,0xaa5500,0xaaaaaa,0x555555,0x5555ff,0x55ff55,0x55ffff,0xff5555,0xff55ff,0xffff55,0xffffff};

// ---- PCI ----

static u32 pr(u32 d,int o){ outl(0xcf8,0x80000000|d<<8|(o&0xfc)); return inl(0xcfc)>>(o&3)*8; }
static void pw(u32 d,int o,u32 v){ outl(0xcf8,0x80000000|d<<8|(o&0xfc)); outl(0xcfc,v); }
static u64 bar(u32 d,int n){ u32 v=pr(d,16+n*4); if(v&1) return 0; u64 a=v&~15u; if((v&6)==4) a|=(u64)pr(d,20+n*4)<<32; return a; }
// Makes device memory visible to the kernel. Below 4GB it is visible from the start (set up by stage2). Every process has its own copy of the top table, so a new entry there goes to all of them
static void *mapio(u64 pa,u64 len){
  if(!pa) return NULL; for(u64 a=pa&~0x1fffffULL;a<pa+len;a+=0x200000){ if(a<1ULL<<32) continue; if(a>>46) return NULL; u64 va=PHYS+a,*t=P2V(0x70000);
    for(int s=39;s>21;s-=9){ u64*e=&t[va>>s&511]; if(!(*e&1)){ u64 p=alloc_page(); if(!p) return NULL; *e=p|3; if(s==39) for(struct task*k=tasks;k;k=k->next) if(k->mm) ((u64*)P2V(k->mm->cr3))[va>>39&511]=*e; } t=P2V(*e&0xffffffffff000ULL); } t[va>>21&511]=a|0x9b; }
  setcr3(0x70000); return P2V(pa); }

// ---- bochs-display / QEMU standard VGA ----
static u32 bochs_dev=~0u,vbox_dev=~0u; static volatile u16*vbe;
static u16 vr(int i){ if(vbe) return vbe[i]; outw(0x1ce,i); return inw(0x1cf); }
static void vw(int i,u16 v){ if(vbe) vbe[i]=v; else { outw(0x1ce,i); outw(0x1cf,v); } }
u32 pci_r(u32 d,int o){ return pr(d,o); } void pci_w(u32 d,int o,u32 v){ pw(d,o,v); } u64 pci_bar(u32 d,int n){ return bar(d,n); }
void*pci_map(u64 a,u64 n){ u64 c; __asm__ volatile("mov %%cr3,%0":"=r"(c)); void*p=mapio(a,n); setcr3(c); return p; }   // Does not change the visible memory even when called from the middle of a process
static u64 barsize(u32 d,int n){ int o=16+n*4; u32 v=pr(d,o); pw(d,o,~0u); u32 s=pr(d,o)&~15u; pw(d,o,v); return s?(u32)-s:0; }
static u64 vram; static int fbbar; static u32 vmm_dev=~0u;
static int bochs_init(void){
  u32 d=bochs_dev!=~0u?bochs_dev:vbox_dev; if(d==~0u) return -ENODEV;
  if(!vram){ u32 c=pr(d,4)&0xffff; pw(d,4,c&~3u); fbbar=bar(d,0)?0:1; vram=barsize(d,fbbar); pw(d,4,c|3); u8*m; if(d==bochs_dev&&(m=mapio(bar(d,2),4096))) vbe=(void*)(m+0x500); if((vr(0)&0xfff0)!=0xb0c0){ vram=0; vbe=NULL; return -EIO; }
    if(d==bochs_dev) vram=MIN(vram,(u64)vr(10)*65536); else if(pr(d,0)==0x01001b36) vram=MIN(vram,(u64)vr(10)*65536); else if(vmm_dev!=~0u){ u32 n=inl(0x1cf); if(n>=1<<20) vram=MIN(vram,n); } }   // VirtualBox returns the amount of video memory on a 32-bit read
  return 0; }
static int bochs_set(int w,int h){
  int e=bochs_init(); if(e) return e; u32 d=bochs_dev!=~0u?bochs_dev:vbox_dev; if((u64)w*h*4>vram) return -EINVAL; u32*f=mapio(bar(d,fbbar),(u64)w*h*4); if(!f) return -EIO; int ow=vr(1),oh=vr(2),on=vr(4);
  vw(4,0); vw(1,w); vw(2,h); vw(3,32); vw(6,w); vw(8,0); vw(9,0); vw(4,0x41); if(vr(1)!=w||vr(2)!=h||vr(6)!=w){ vw(4,0); if(on&1){ vw(1,ow); vw(2,oh); vw(3,32); vw(6,ow); vw(4,0xc1); } return -EINVAL; }
  if(vga_pci){ inb(0x3da); outb(0x3c0,0x20); } fb=f; return 0; }

// ---- virtio-gpu ----
static u32 vg_dev=~0u; static volatile u8*vc; static volatile u16*vn; static u8*vq; static u16 vidx; static int vqn; static u32 res; static u64 vfb,vfbn; static volatile u32*vcfg;
struct vh { u32 type,flags; u64 fence; u32 ctx,ring; };
static int vcmd(void*q,int qn,void*a,int an){ // Sends one request and waits for it to finish. q/a are inside the page of vq
  struct { u64 a; u32 l; u16 f,n; } *d=(void*)vq; u16*av=(u16*)(vq+256); volatile u16*us=(void*)(vq+512); d[0].a=V2P(q); d[0].l=qn; d[0].f=1; d[0].n=1; d[1].a=V2P(a); d[1].l=an; d[1].f=2;
  *(volatile u32*)a=0; av[2+vidx%vqn]=0; __asm__ volatile("mfence"); *(volatile u16*)&av[1]=++vidx; __asm__ volatile("mfence"); *vn=0; for(u64 i=0;i<200000000;i++){ if(us[1]==vidx){ u32 t=*(volatile u32*)a; return t>=0x1100&&t<0x1200?0:-EIO; } __asm__ volatile("pause"); } return -EIO; }
#define VREQ (vq+1024)
#define VANS (vq+2048)
static int vsend(u32 type,const void*body,int n){ struct vh*h=(void*)VREQ; memset(h,0,24); h->type=type; memcpy(h+1,body,n); return vcmd(h,24+n,VANS,24); }
static int vgpu_init(void){
  if(vq) return 0; if(vg_dev==~0u) return -ENODEV; pw(vg_dev,4,(pr(vg_dev,4)&0xffff)|6); u32 mul=0,noff=0; u8*nb=NULL;
  for(int c=pr(vg_dev,0x34)&0xfc,k=0;c&&k<48;c=pr(vg_dev,c+1)&0xfc,k++){ if((pr(vg_dev,c)&255)!=9) continue; int t=pr(vg_dev,c+3)&255,b=pr(vg_dev,c+4)&255; if(t!=1&&t!=2&&t!=4) continue; u32 o=pr(vg_dev,c+8),l=pr(vg_dev,c+12); u8*m=b<6?mapio(bar(vg_dev,b)+o,l):NULL; if(!m) return -EIO; if(t==1&&!vc) vc=m; if(t==4&&!vcfg) vcfg=(void*)m; if(t==2&&!nb){ nb=m; mul=pr(vg_dev,c+16); } }
  if(!vc||!nb) return -EIO;
#define V8(o) (*(volatile u8*)(vc+(o)))
#define V16(o) (*(volatile u16*)(vc+(o)))
#define V32(o) (*(volatile u32*)(vc+(o)))
  V8(20)=0; for(int i=0;i<1000000&&V8(20);i++); V8(20)=1; V8(20)=3; V32(0)=1; if(!(V32(4)&1)) return -EIO; V32(8)=0; V32(12)=0; V32(8)=1; V32(12)=1; V8(20)=11; if(!(V8(20)&8)) return -EIO;
  V16(22)=0; vqn=V16(24); if(!vqn) return -EIO; if(vqn>8) vqn=8; V16(24)=vqn; u64 p=alloc_page(); if(!p) return -ENOMEM; vq=P2V(p); *(u16*)(vq+256)=1; V32(32)=p; V32(36)=p>>32; V32(40)=p+256; V32(44)=0; V32(48)=p+512; V32(52)=0; noff=V16(30); vn=(void*)(nb+noff*mul); V16(28)=1; V8(20)=15; return 0; }
static int vgpu_set(int w,int h){
  int e=vgpu_init(); if(e) return e; u64 pn=PGUP((u64)w*h*4)>>12,p=alloc_range(pn); if(!p) return -ENOMEM; u32 id=res+1;
  u32 a[4]={id,2,w,h}; e=vsend(0x101,a,16); struct { u32 id,n; u64 a; u32 l,z; } b={id,1,p,w*h*4,0}; if(!e) e=vsend(0x106,&b,24); u32 s[6]={0,0,w,h,0,id}; if(!e) e=vsend(0x103,s,24);
  if(e){ vsend(0x102,(u32[2]){id,0},8); free_range(p,pn); return e; } if(vfb){ vsend(0x102,(u32[2]){res,0},8); free_range(vfb,vfbn); } vfb=p; vfbn=pn; res=id; fb=P2V(p); return 0; }
static void vgpu_push(int x,int y,int w,int h){ struct { u32 r[4]; u64 off; u32 id,z; } t={{x,y,w,h},((u64)y*W+x)*4,res,0}; vsend(0x105,&t,32); u32 f[6]={x,y,w,h,res,0}; vsend(0x104,f,24); }

// ---- VMware SVGA II ----
// Tells which part changed through a queue of commands (FIFO). If we only write to video memory, VirtualBox updates its window just every 20ms (50 times a second)
static u32 sv_dev=~0u; static u16 sv_io; static volatile u32*sq; static u32 sqn; static u32*sfb; static u64 sfbn;
static u32 sr(int i){ outl(sv_io,i); return inl(sv_io+1); } static void sw(int i,u32 v){ outl(sv_io,i); outl(sv_io+1,v); }
static int svga_init(void){
  if(sq) return 0; if(sv_dev==~0u) return -ENODEV; u32 io=pr(sv_dev,16); if(!(io&1)) return -ENODEV; pw(sv_dev,4,(pr(sv_dev,4)&0xffff)|7); sv_io=io&~3u; sw(0,0x90000002); if(sr(0)!=0x90000002) return -EIO;
  sfbn=sr(15); sqn=sr(19); u64 f=bar(sv_dev,1),q=bar(sv_dev,2); if(!f||!q||sqn<32768||sfbn<1<<20) return -EIO; sfb=mapio(f,sfbn); sq=mapio(q,sqn); if(!sfb||!sq){ sq=NULL; return -EIO; } return 0; }
static void svga_push(int x,int y,int w,int h){
  u32 c[5]={1,x,y,w,h},n=sq[2]; for(int i=0;i<5;i++){ u32 k=n+4>=sq[1]?sq[0]:n+4; if(k==sq[3]){ sw(21,1); for(int j=0;j<1000000&&k==sq[3]&&sr(22);j++); if(k==sq[3]) return; } sq[n/4]=c[i]; n=k; } __asm__ volatile("mfence"); sq[2]=n; sw(21,1); }
static int svga_set(int w,int h){
  int e=svga_init(); if(e) return e; if((u64)w*h*4>sfbn||(u32)w>sr(4)||(u32)h>sr(5)) return -EINVAL; for(int k=0;;k++){ sw(1,0); sw(2,w); sw(3,h); sw(7,32); sw(1,1); if(sr(12)==(u32)w*4&&!sr(14)) break; if(k||mode!=SVGA){ sw(1,0); return -EINVAL; } w=W; h=H; e=-EINVAL; }   // Must be turned off before the change, or the old width stays. If it fails, go back to the old size
  sq[0]=4096; sq[1]=sqn&~4095u; sq[2]=sq[3]=4096; sw(20,1); sw(45,0); fb=sfb; return e; }

// ---- Cirrus GD5446 ----
// A line is at most 4088 bytes. Up to 1016 dots wide: 4 bytes a dot, straight to video memory. Wider (up to 1360): 3 bytes, drawn in memory first
static u32 cir_dev=~0u; static u8*cfb; static u64 cshadow,cshn; static int c24;
static void rw(u16 p,int i,int v){ outb(p,i); outb(p+1,v); }
static int cirrus_set(int w,int h){
  if(cir_dev==~0u) return -ENODEV; outb(0x3c4,6); outb(0x3c5,0x12); outb(0x3c4,15); int m=inb(0x3c5); u64 mem=(m&0x18)==0x18?(m&0x80?4:2)<<20:1<<20; int d=w*4<=4088?4:3,pitch=w*d/8; if(w*d>4088||h>1024||(u64)w*h*d>mem) return -EINVAL;
  if(!cfb){ pw(cir_dev,4,(pr(cir_dev,4)&0xffff)|3); if(!(cfb=mapio(bar(cir_dev,0),mem))) return -EIO; } u64 sh=0,sn=0; if(d==3){ sn=PGUP((u64)w*h*4)>>12; if(!(sh=alloc_range(sn))) return -ENOMEM; }
  static const u8 gr[9]={0,0,0,0,0,0x40,5,15,255}; int hd=w/8,ht=hd+hd/4,vt=h+h/20; rw(0x3c4,1,0x21); outb(0x3c2,0xef); rw(0x3c4,0,1); rw(0x3c4,2,15); rw(0x3c4,3,0); rw(0x3c4,4,14); rw(0x3c4,7,d==4?9:5); rw(0x3c4,0x12,0); rw(0x3c4,0,3);
  rw(0x3d4,0x11,0); rw(0x3d4,0,ht-5); rw(0x3d4,1,hd-1); rw(0x3d4,2,hd); rw(0x3d4,3,0x80|(ht&31)); rw(0x3d4,4,hd+2); rw(0x3d4,5,(hd+8)&31); rw(0x3d4,6,vt); rw(0x3d4,7,(vt>>8&1)|((h-1)>>8&1)<<1|((h+2)>>8&1)<<2|(h>>8&1)<<3|16|(vt>>9&1)<<5|((h-1)>>9&1)<<6|((h+2)>>9&1)<<7);
  rw(0x3d4,8,0); rw(0x3d4,9,0x40|(h>>9&1)<<5); rw(0x3d4,10,0x20); for(int i=11;i<16;i++) rw(0x3d4,i,0); rw(0x3d4,16,h+2); rw(0x3d4,18,h-1); rw(0x3d4,19,pitch); rw(0x3d4,20,0); rw(0x3d4,21,h); rw(0x3d4,22,vt); rw(0x3d4,23,0xc3); rw(0x3d4,24,0xff); rw(0x3d4,0x1a,0); rw(0x3d4,0x1b,0x22|(pitch>>8&1)<<4); rw(0x3d4,0x1d,0);
  for(int i=0;i<9;i++) rw(0x3ce,i,gr[i]); for(int i=9;i<12;i++) rw(0x3ce,i,0); inb(0x3da); for(int i=0;i<21;i++){ outb(0x3c0,i); outb(0x3c0,i<16?i:i==16?1:i==18?15:0); } outb(0x3c0,0x20); outb(0x3c6,0xff); for(int i=0;i<4;i++) inb(0x3c6); outb(0x3c6,0xc5); rw(0x3c4,1,1);
  if(cshadow) free_range(cshadow,cshn); cshadow=sh; cshn=sn; c24=d==3; fb=c24?P2V(sh):(void*)cfb; return 0; }
static void cirrus_push(int x,int y,int w,int h){
  if(!c24) return; int n=((x&3)+w+3)>>2; x&=~3; for(;h--;y++){ u32*s=fb+(u64)y*W+x,*d=(void*)(cfb+((u64)y*W+x)*3); for(int i=0;i<n;i++,s+=4,d+=3){ u32 b=s[1]&0xffffff,c=s[2]&0xffffff; d[0]=(s[0]&0xffffff)|b<<24; d[1]=b>>8|c<<16; d[2]=c>>16|s[3]<<8; } } }

// ---- The picture memory that UEFI has set up ----
// Works with every card, but the size cannot be changed. Drawn in normal memory first: reading from picture memory is very slow
static u8*ufb; static u64 ushadow; static u32 uline;
static int uefi_set(int w,int h){
  struct bootinfo*b=BOOT; if(!(b->flags&BF_EFI)||!b->fb||w!=(int)(MIN(b->w,MAXW)&~7u)||h!=(int)MIN(b->h,MAXH)) return -ENODEV; if(!ufb){ if(!(ushadow=alloc_range(PGUP((u64)w*h*4)>>12))) return -ENOMEM; ufb=mapio(b->fb,(u64)b->line*b->h*4); uline=b->line*4; if(!ufb) return -EIO; } fb=P2V(ushadow); return 0; }
static void uefi_push(int x,int y,int w,int h){ for(;h--;y++){ u32*s=fb+(u64)y*W+x,*d=(u32*)(ufb+(u64)y*uline)+x; if(BOOT->fmt) memcpy(d,s,w*4); else for(int i=0;i<w;i++){ u32 v=s[i]; d[i]=(v&0xff00)|(v>>16&255)|(v&255)<<16; } } }

// ---- VirtualBox guest device (VMMDev): used only to hear about the size of the window ----
static u32*vmm; static volatile u8*vmm_mem; static u16 vmm_port;
static int vmm_req(u32 type,int n){ vmm[0]=24+n; vmm[1]=0x10001; vmm[2]=type; vmm[3]=~0u; vmm[4]=vmm[5]=0; __asm__ volatile("":::"memory"); outl(vmm_port,V2P(vmm)); __asm__ volatile("":::"memory"); return (int)vmm[3]<0?-EIO:0; }
static void vmm_init(void){
  if(vmm_dev==~0u) return; pw(vmm_dev,4,(pr(vmm_dev,4)&0xffff)|7); u32 io=pr(vmm_dev,16); volatile u8*m=mapio(bar(vmm_dev,1),4096); u64 p; if(!(io&1)||!m||!(p=alloc_page())) return; vmm=P2V(p); vmm_port=io&~3u;
  vmm[6]=0x10004; vmm[7]=0x100; if(vmm_req(50,8)) return;                   // Say that guest software is present
  vmm[6]=20; vmm[7]=50; vmm[8]=0; vmm_req(59,12);                           // "the guest driver is running"
  vmm[6]=0x204; vmm[7]=0; if(vmm_req(42,8)) return; vmm[6]=4; vmm[7]=0; if(vmm_req(56,8)) return; vmm_mem=m; }   // Receive size changes / say that the resolution can be changed
static u32 vev; static void vmm_events(void){ if(!vmm_mem||!vmm_mem[8]) return; vmm[6]=0; if(!vmm_req(41,4)) vev|=vmm[6]; }
// Get the mouse position as absolute coordinates in the window (0..65535)
int vbox_port(void){ return vmm_mem?vmm_port:0; }
int vbox_mouse_on(int on){ if(!vmm_mem) return 0; vmm[6]=on?0x11:0; vmm[7]=vmm[8]=0; return !vmm_req(2,12); }
int vbox_mouse(u32*x,u32*y,int force){ vmm_events(); if(!(vev&0x200)&&!force) return 0; vev&=~0x200u; vmm[6]=vmm[7]=vmm[8]=0; if(vmm_req(1,12)||!(vmm[6]&2)) return 0; *x=vmm[7]; *y=vmm[8]; return 1; }
static int hw,hh; static int hint(u32 x,u32 y){ if(x<64||y<64||x>16384||y>16384) return 0; u64 lim=vmm_mem?vram:MAXW*MAXH*4; u32 mw=MAXW,mh=MAXH; if(!svga_init()) mw=MIN(mw,sr(4)),mh=MIN(mh,sr(5)); while(x>mw||y>mh||(u64)x*y*4>lim) x=x*15/16,y=y*15/16; hw=MAX(x,320)&~7u; hh=MAX(y,200); return 1; }   // Round to a size that can be shown, and remember it
// Returns 1 if the wanted size has changed
int gfx_want(int*w,int*h){
  u32 x=0,y=0;
  if(vmm_mem){ vmm_events(); if(!(vev&4)) return 0; vev&=~4u; vmm[6]=vmm[7]=vmm[8]=0; vmm[9]=4; if(vmm_req(51,16)) return 0; x=vmm[6]; y=vmm[7]; }
  else if(vcfg&&EVERY(8)&&(vcfg[0]&1)){ vcfg[1]=1; struct vh*q=(void*)VREQ; memset(q,0,24); q->type=0x100; if(vcmd(q,24,VANS,408)) return 0; u32*r=(u32*)(VANS+24); if(!r[4]) return 0; x=r[2]; y=r[3]; }
  if(!hint(x,y)||(mode!=TEXT&&hw==W&&hh==H)) return 0; *w=hw; *h=hh; return 1; }
// Current size of the window. VirtualBox never reports the same size twice, nor when started maximized, so remember the last one it told us
int gfx_hint(int*w,int*h){ if(vmm_mem){ vmm[6]=vmm[7]=vmm[8]=0; vmm[9]=4; if(!vmm_req(51,16)) hint(vmm[6],vmm[7]); } *w=hw; *h=hh; return hw?0:-ENXIO; }

static void push(int x,int y,int w,int h){ if(mode==VGPU) vgpu_push(x,y,w,h); else if(mode==SVGA) svga_push(x,y,w,h); else if(mode==CIRRUS) cirrus_push(x,y,w,h); else if(mode==UEFI) uefi_push(x,y,w,h); }

// ---- Drawing ----
static void drawcell(int i,u16 c,int cur){
  u32 fg=pal[c>>8&15],bg=pal[c>>12&7]; int ch=c&255; static const u8 none[16]; u8 bx[16]; const u8*g=ch>=33&&ch<127?glyph[ch-32]:none; if(ch>=0xb0&&box_row(ch,0)>=0){ for(int y=0;y<16;y++) bx[y]=box_row(ch,y); g=bx; } u64 t[4]={bg|(u64)bg<<32,bg|(u64)fg<<32,fg|(u64)bg<<32,fg|(u64)fg<<32};
  u64*p=(u64*)(fb+(u64)(i/cols*16)*W+i%cols*8); for(int y=0;y<16;y++,p=(u64*)((u32*)p+W)){ int b=cur&&y>=14?255:g[y]; p[0]=t[b>>6]; p[1]=t[b>>4&3]; p[2]=t[b>>2&3]; p[3]=t[b&3]; } }
void con_flush(int cur,int force){
  if(in_open||splash_on) return;
  if(!force&&ticks-last<2&&ticks){ pending=1; return; } last=ticks; pending=0; if(mode==NONE) return; int n=cols*rows;
  if(mode==TEXT){ u16*v=(u16*)(PHYS+0xb8000); for(int i=0;i<n;i++) if(cells[i]!=shown[i]) v[i]=(shown[i]=cells[i])&0x7fff; if(cur!=curshown){ outb(0x3d4,14); outb(0x3d5,cur>>8); outb(0x3d4,15); outb(0x3d5,cur); curshown=cur; } return; }
  int x0=cols,x1=-1,y0=rows,y1=-1;
  for(int y=0,i=0;y<rows;y++) for(int x=0;x<cols;x++,i++) if(cells[i]!=shown[i]||(cur!=curshown&&(i==cur||i==curshown))){ drawcell(i,shown[i]=cells[i],i==cur); if(x<x0) x0=x; if(x>x1) x1=x; if(y<y0) y0=y; y1=y; }
  curshown=cur; if(y1>=0) push(x0*8,y0*16,(x1-x0+1)*8,(y1-y0+1)*16); }
int con_pending(void){ return pending; }
static int setmode(int m,int w,int h){
  if(vt_prepare(w/8,h/16)) return -ENOMEM; int e=m==BOCHS?bochs_set(w,h):m==SVGA?svga_set(w,h):m==CIRRUS?cirrus_set(w,h):m==UEFI?uefi_set(w,h):vgpu_set(w,h); if(e){ vt_cancel(); return e; } vt_commit(); curshown=-1;
  mode=m; W=w; H=h; memset(fb,0,(u64)w*h*4); push(0,0,w,h); return 0; }
int gfx_mode(int w,int h){ if(w<320||h<200||w>MAXW||h>MAXH||(w&7)) return -EINVAL; if(sv_dev!=~0u&&!setmode(SVGA,w,h)) return 0; if(mode==SVGA) return -EINVAL; int e=setmode(vg_dev!=~0u?VGPU:cir_dev!=~0u?CIRRUS:BOCHS,w,h); return e?setmode(UEFI,w,h)?e:0:0; }
void gfx_size(int*w,int*h){ int g=mode!=TEXT&&mode!=NONE; *w=g?W:0; *h=g?H:0; }
int gfx_get(struct gfx*g){ g->fb=fb; g->w=W; g->h=H; return mode==TEXT?0:mode==NONE?-1:1; } void gfx_push(int x,int y,int w,int h){ if(w>0&&h>0) push(x,y,w,h); } const u8*gfx_glyph(int c){ return glyph[c>32&&c<127?c-32:0]; }
void gfx_redraw(void){ if(mode!=TEXT&&mode!=NONE){ memset(fb,0,(u64)W*H*4); push(0,0,W,H); } memset(shown,0,(u64)cols*rows*2); curshown=-1; }
// ioctl of /dev/display. 0x4c01: size, 0x4c02: copy a rectangle to the screen, 0x4c03: size of the window
i64 gfx_ioctl(u64 c,u64 u){
  int w,h; gfx_size(&w,&h); if(!w) return -ENODEV; if(c==0x4c01){ int v[2]={w,h}; return copy_to_user(u,v,8); } if(c==0x4c03){ int v[2]; int e=gfx_hint(v,v+1); return e?e:copy_to_user(u,v,8); } if(c!=0x4c02) return -ENOTTY;
  static int top=-1; struct { u64 buf; int stride,x,y,w,h,more; } b; if(copy_from_user(&b,u,sizeof b)) return -EFAULT; if(b.x<0||b.y<0||b.w<=0||b.h<=0||b.stride<b.w||b.x>=w||b.y>=h) return -EINVAL; b.w=MIN(b.w,w-b.x); b.h=MIN(b.h,h-b.y);
  for(int y=0;y<b.h;y++) if(copy_from_user(fb+(u64)(b.y+y)*W+b.x,b.buf+(u64)y*b.stride*4,b.w*4)) return -EFAULT;
  if(top<0||top>b.y) top=b.y; if(!b.more) push(b.x,top,b.w,b.y+b.h-top),top=-1; if(splash_on) splash_end(); return 0; }
int gfx_info(char*b,int n){ const char*nm[]={"vga-text",vbox_dev==~0u?"bochs-display":pr(vbox_dev,0)==0x01001b36?"qxl":"vbox","virtio-gpu","vmware-svga","cirrus","uefi","none"}; return mode==TEXT||mode==NONE?ksnprintf(b,n,"%s %dx%d chars\n",nm[mode],cols,rows):ksnprintf(b,n,"%s %dx%d (%dx%d chars)\n",nm[mode],W,H,cols,rows); }
void gfx_init(void){
  for(int c=0;c<95;c++) for(int x=0;x<5;x++) for(int y=0;y<8;y++) if(font5[c][x]>>y&1) glyph[c][y*2]|=0x40>>x,glyph[c][y*2+1]|=0x40>>x;
  for(int c=0;c<95;c++) for(int y=0;y<16;y++){ u8 g=glyph[c][y]; glyph[c][y]=g|(g>>1&~(g<<1)); }   // Make the lines thicker, but do not close the gaps
  for(u32 d=0,top=0;d<=(top<<5|31);d++) for(u32 f=0;f<8;f++){ u32 k=d<<3|f,id=pr(k,0); if((id&0xffff)==0xffff){ if(!f) break; continue; } u32 cl=pr(k,8)>>16;   // top: the highest bus behind a bridge so far
    if((pr(k,14)&0x7f)==1) top=MAX(top,pr(k,0x1a)&255); if(pr(k,8)>>8==0x010601&&ahci_n<4) ahci_pcis[ahci_n++]=k; if(pr(k,8)>>8==0x010802&&nvme_n<8) nvme_pcis[nvme_n++]=k; if(pr(k,8)>>8==0x0c0330&&usb_npci<4) usb_pcis[usb_npci++]=k; if((pr(k,8)>>8==0x0c0300||pr(k,8)>>8==0x0c0320)&&usb2_n<16) usb2_pcis[usb2_n++]=k; if(cl==0x200&&nic_pci==~0u&&nic_id(id)) nic_pci=k; if(cl==0x300) vga_pci=1; if(id==0x11111234) bochs_dev=k; if(id==0x00b81013) cir_dev=k; if(cl==0x300&&id==0x01001b36) vbox_dev=k; if(id==0x10501af4) vg_dev=k; if(id==0xbeef80ee||id==0x040515ad) vbox_dev=k; if(id==0x040515ad) sv_dev=k; if(id==0xcafe80ee) vmm_dev=k; if(!f&&!(pr(k,14)&0x80)) break; }
  for(int i=0;i<2000;i++) cells[i]=0x720;
  if(BOOT->flags&BF_EFI&&BOOT->fb&&!setmode(UEFI,MIN(BOOT->w,MAXW)&~7u,MIN(BOOT->h,MAXH))) vga_pci=0; else if(vga_pci){ mode=TEXT; if(!vt_prepare(80,25)) vt_commit(); } else if(gfx_mode(800,600)&&bochs_dev!=~0u) setmode(BOCHS,800,600);
  if(vga_pci&&vg_dev!=~0u) vgpu_init();
  if(vbox_dev!=~0u&&!bochs_init()) vmm_init(); }
