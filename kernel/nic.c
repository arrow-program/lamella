// Network cards: Intel e1000 family (VirtualBox / QEMU / older real machines), virtio-net and Realtek RTL8139 (the standard one of UTM). No interrupts. nic_poll hands over what has arrived
#include "k.h"
u32 nic_pci=~0u,nic_rx,nic_tx,nic_drop; u8 nic_mac[6]; const char*nic_name="none";
#define NR 64          // Number of receive buffers (2KB each)
#define NT 32
static int kind,ri,ti; static u8*rb,*tb;   // kind: 1=e1000 2=virtio 3=rtl8139
static u8*pages_of(u64 bytes){ u64 p=alloc_range(PGUP(bytes)>>12); return p?P2V(p):NULL; }
#define FENCE __asm__ volatile("mfence":::"memory")
int nic_id(u32 id){ u32 v=id&0xffff,d=id>>16; if(v==0x1af4) return d==0x1000||d==0x1041; if(v==0x10ec) return d==0x8139||d==0x8138; return v==0x8086&&(d==0x100e||d==0x100f||d==0x1004||d==0x10d3); }

// ---- e1000 ----
struct ed { u64 a; u16 len; u16 x; u8 st,err; u16 sp; };   // Receiving. When sending, low half of x=0, high half=command
static volatile u32*er; static volatile struct ed*rd,*td;
#define E(o) er[(o)/4]
static int e1000_init(void){
  if(!(er=pci_map(pci_bar(nic_pci,0),131072))) return -EIO; pci_w(nic_pci,4,(pci_r(nic_pci,4)&0xffff)|6); E(0xd8)=~0u; E(0x100)=0; E(0x400)=0; E(0)|=1u<<26; u64 e=now_ns()+20000000; while(now_ns()<e) __asm__ volatile("pause"); for(int i=0;i<1000000&&(E(0)&1u<<26);i++); E(0xd8)=~0u; (void)E(0xc0);
  u32 l=E(0x5400),h=E(0x5404); if(!(l|(h&0xffff))||(l&1)) return -EIO; for(int i=0;i<4;i++) nic_mac[i]=l>>i*8; nic_mac[4]=h; nic_mac[5]=h>>8; E(0x5400)=l; E(0x5404)=(h&0xffff)|1u<<31;
  u8*q=pages_of(4096); if(!q) return -ENOMEM; rd=(void*)q; td=(void*)(q+2048); for(int i=0;i<NR;i++) rd[i].a=V2P(rb+i*2048); for(int i=0;i<NT;i++) td[i].a=V2P(tb+i*2048),td[i].st=1; FENCE;
  E(0)=(E(0)|1<<6|1<<5)&~(1u<<3|1u<<31|1u<<7); for(int i=0;i<128;i++) E(0x5200+i*4)=0;
  E(0x2800)=V2P(rd); E(0x2804)=V2P(rd)>>32; E(0x2808)=NR*16; E(0x2810)=0; E(0x2818)=NR-1; E(0x100)=1<<1|1<<15|1<<26;
  E(0x3800)=V2P(td); E(0x3804)=V2P(td)>>32; E(0x3808)=NT*16; E(0x3810)=0; E(0x3818)=0; E(0x410)=0x0060200a; E(0x400)=1<<1|1<<3|0x0f<<4|0x40<<12; nic_name="e1000"; return kind=1; }

// ---- virtio-net (1.0) ----
struct vd { u64 a; u32 l; u16 f,n; }; struct vq { struct vd*d; u16*av; volatile u16*us; volatile u16*no; u16 seen; } Q[2];
static int virtio_init(void){
  volatile u8*c=NULL,*dc=NULL; u8*nb=NULL; u32 mul=0; pci_w(nic_pci,4,(pci_r(nic_pci,4)&0xffff)|6);
  for(int o=pci_r(nic_pci,0x34)&0xfc,k=0;o&&k<48;o=pci_r(nic_pci,o+1)&0xfc,k++){ if((pci_r(nic_pci,o)&255)!=9) continue; int t=pci_r(nic_pci,o+3)&255,b=pci_r(nic_pci,o+4)&255; if((t!=1&&t!=2&&t!=4)||b>5) continue; u8*m=pci_map(pci_bar(nic_pci,b)+pci_r(nic_pci,o+8),pci_r(nic_pci,o+12)); if(!pci_bar(nic_pci,b)||!m) return -EIO; if(t==1&&!c) c=m; if(t==4&&!dc) dc=m; if(t==2&&!nb) nb=m,mul=pci_r(nic_pci,o+16); }
  if(!c||!dc||!nb) return -EIO;   // Devices with only the old layout (0.9) cannot be used
#define C8(o) (*(volatile u8*)(c+(o)))
#define C16(o) (*(volatile u16*)(c+(o)))
#define C32(o) (*(volatile u32*)(c+(o)))
  C8(20)=0; for(int i=0;i<1000000&&C8(20);i++); C8(20)=1; C8(20)=3; C32(0)=0; u32 f=C32(4); C32(0)=1; if(!(C32(4)&1)||!(f&1<<5)) return -EIO; C32(8)=0; C32(12)=1<<5; C32(8)=1; C32(12)=1; C8(20)=11; if(!(C8(20)&8)) return -EIO; for(int i=0;i<6;i++) nic_mac[i]=dc[i];
  for(int q=0;q<2;q++){ int n=q?NT:NR; C16(22)=q; if(C16(24)<n) return -EIO; C16(24)=n; u8*m=pages_of(4096); if(!m) return -ENOMEM; struct vq*v=&Q[q]; v->d=(void*)m; v->av=(u16*)(m+1024); v->us=(void*)(m+2048); u64 p=V2P(m); C32(32)=p; C32(36)=p>>32; C32(40)=p+1024; C32(44)=p>>32; C32(48)=p+2048; C32(52)=p>>32; C16(26)=0xffff; v->no=(void*)(nb+C16(30)*mul); v->av[0]=1;
    for(int i=0;i<n;i++){ v->d[i]=(struct vd){V2P((q?tb:rb)+i*2048),2048,q?0:2,0}; v->av[2+i]=i; } if(!q) v->av[1]=n; C16(28)=1; }
  C8(20)=15; FENCE; *Q[0].no=0; nic_name="virtio-net"; return kind=2; }

// ---- RTL8139 ----
static u16 rio; static u32 rpos;   // I/O ports, and the place in the ring that is read next. rb is one ring of 32 KB here, where a packet at the end may stick out
static void rtl_start(void){
  outb(rio+0x37,0x10); for(int i=0;i<1000000&&(inb(rio+0x37)&0x10);i++); outw(rio+0x3c,0); outl(rio+0x30,V2P(rb)); rpos=0; ti=0; outb(rio+0x37,0x0c); outl(rio+0x40,0x03000700); outl(rio+0x44,0x0000f78e); outw(rio+0x38,0xfff0); outl(rio+8,~0u); outl(rio+12,~0u); outw(rio+0x3e,0xffff); }
static int rtl_init(void){
  rio=pci_r(nic_pci,0x10)&0xfffc; if(!rio) return -EIO; pci_w(nic_pci,4,(pci_r(nic_pci,4)&0xffff)|5); outb(rio+0x52,0); int s=0; for(int i=0;i<6;i++) s|=nic_mac[i]=inb(rio+i); if(!s||nic_mac[0]&1) return -EIO; rtl_start(); nic_name="rtl8139"; return kind=3; }
static void rtl_poll(void(*in)(u8*,u32)){
  for(int k=0;k<NR&&!(inb(rio+0x37)&1);k++){ __asm__ volatile("lfence":::"memory"); volatile u16*h=(void*)(rb+rpos); u32 st=h[0],n=h[1]; if(n==0xfff0) break;   // Still arriving
    if(!(st&1)||n<8||n>1522){ nic_drop++; rtl_start(); return; } nic_rx++; in(rb+rpos+4,n-4); rpos=((rpos+n+4+3)&~3u)%32768; outw(rio+0x38,rpos-16); }
  u16 s=inw(rio+0x3e); if(s) outw(rio+0x3e,s); }

int nic_init(void){ if(kind) return 0; if(nic_pci==~0u) return -ENODEV; rb=pages_of(NR*2048); tb=pages_of(NT*2048); if(!rb||!tb) return -ENOMEM; int v=pci_r(nic_pci,0)&0xffff,e=v==0x1af4?virtio_init():v==0x10ec?rtl_init():e1000_init(); if(e<0){ free_range(V2P(rb),NR/2); free_range(V2P(tb),NT/2); nic_pci=~0u; return e; } return 0; }
int nic_link(void){ return kind==1?!!(E(8)&2):kind==3?!(inb(rio+0x58)&4):kind==2; }
// Send one. Dropped if all send buffers are in use (TCP sends it again)
void nic_send(const void*p,u32 n){
  if(!kind||n>1514) return; u8*b=tb+ti*2048; u32 l=MAX(n,60);
  if(kind==1){ volatile struct ed*d=&td[ti]; if(!(d->st&1)){ nic_drop++; return; } memcpy(b,p,n); memset(b+n,0,l-n); d->len=l; d->st=0; d->x=0x0b<<8; FENCE; ti=(ti+1)%NT; E(0x3818)=ti; }
  else if(kind==3){ u16 r=rio+0x10+ti*4; if(!(inl(r)&0x2000)){ nic_drop++; return; } memcpy(b,p,n); memset(b+n,0,l-n); FENCE; outl(rio+0x20+ti*4,V2P(b)); outl(r,l|48u<<16); ti=(ti+1)%4; }   // Only 4 places for sending
  else { struct vq*v=&Q[1]; if((u16)(v->av[1]-v->us[1])>=NT){ nic_drop++; return; } memset(b,0,12); memcpy(b+12,p,n); memset(b+12+n,0,l-n); v->d[ti].l=12+l; v->av[2+ti]=ti; FENCE; v->av[1]++; FENCE; *v->no=1; ti=(ti+1)%NT; }
  nic_tx++; }
void nic_poll(void(*in)(u8*,u32)){
  if(kind==1){ int last=-1; for(int k=0;k<NR&&(rd[ri].st&1);k++){ __asm__ volatile("lfence":::"memory"); u32 n=rd[ri].len; if((rd[ri].st&2)&&!rd[ri].err&&n<=2048){ nic_rx++; in(rb+ri*2048,n); } rd[ri].st=0; last=ri; ri=(ri+1)%NR; } if(last>=0){ FENCE; E(0x2818)=last; } }
  else if(kind==3) rtl_poll(in);
  else if(kind==2){ struct vq*v=&Q[0]; int k=0; for(;k<NR&&v->seen!=v->us[1];k++){ __asm__ volatile("lfence":::"memory"); volatile u32*u=(volatile u32*)(v->us+2)+(v->seen%NR)*2; u32 id=u[0],n=u[1]; v->seen++; if(id<NR){ if(n>12&&n<=2048){ nic_rx++; in(rb+id*2048+12,n-12); } v->av[2+v->av[1]%NR]=id; FENCE; v->av[1]++; } } if(k){ FENCE; *v->no=0; } } }
