// /dev/input: input for the display server. While it is open, keyboard and mouse go here and the text screen is not drawn. Everything returns when it is closed (or the server crashes)
#include "k.h"
struct iev { u16 type,code,mods,btn; i32 x,y; };
static struct iev q[256]; static u32 qr,qw; int in_open,kmods;
static int mx,my,btn,absm,pk[4],pn,psz=3; enum { REL, VMMOUSE, VBOX };
void in_push(int type,int code,int x,int y){
  if(!in_open) return; struct iev*l=&q[(qw-1)%256]; if(type==IE_MOVE&&qw!=qr&&l->type==IE_MOVE){ l->x=x; l->y=y; return; }   // Of the moves nobody has read, keep only the last position
  if(qw-qr>=256) return; q[qw++%256]=(struct iev){type,code,kmods,btn,x,y}; wakeup(q); poll_wake(); }
int in_ready(void){ return qr!=qw; }
i64 in_read(u64 u,u64 n,int nb){
  u64 k=0; while(qr==qw){ if(nb) return -EAGAIN; if(sleep_on(q,0)==-EINTR) return -ERESTART; }
  while(k+sizeof*q<=n&&qr!=qw){ if(copy_to_user(u+k,&q[qr%256],sizeof*q)) return -EFAULT; qr++; k+=sizeof*q; } return k?(i64)k:-EINVAL; }
static void move(int x,int y){ int w,h; gfx_size(&w,&h); x=MAX(0,MIN(x,w-1)); y=MAX(0,MIN(y,h-1)); if(x==mx&&y==my) return; mx=x; my=y; in_push(IE_MOVE,0,x,y); }
// How far the pointer goes for a mouse or touchpad that only tells how much it moved, in percent. What is left after rounding is kept for the next time
static int speed=100,rx,ry; i64 in_speed(u64 p){ if(p<10||p>1000) return -EINVAL; speed=p; rx=ry=0; return 0; }
static void moverel(int x,int y){ rx+=x*speed; ry+=y*speed; x=rx/100; y=ry/100; rx-=x*100; ry-=y*100; if(x||y) move(mx+x,my+y); }
static void moveabs(u32 x,u32 y){ int w,h; gfx_size(&w,&h); move((u64)(x&0xffff)*w>>16,(u64)(y&0xffff)*h>>16); }
static void buttons(int b){ int d=b^btn; btn=b; for(int i=1;i<8;i<<=1) if(d&i) in_push(IE_BTN,i,mx,my); }

// ---- Absolute coordinates in the VMware style (built into QEMU). The position in the window arrives as it is ----
static u32 vmw(u32 cmd,u32 b,u32*x,u32*y,u32*z){ u32 a=0x564d5868,c=cmd,d=0x5658; __asm__ volatile("inl %%dx,%%eax":"+a"(a),"+b"(b),"+c"(c),"+d"(d)::"rsi","rdi"); if(x) *x=b,*y=c,*z=d; return a; }
static int vmm_start(void){
  u32 v,c,d; vmw(10,~0u,&v,&c,&d); if(v!=0x564d5868) return 0; vmw(41,0x45414552,0,0,0); u32 s=vmw(40,0,0,0,0); if((s&0xffff)==0||s>>16==0xffff) return 0;
  if(vmw(39,1,0,0,0)!=0x3442554a) return 0; vmw(41,0x53424152,0,0,0); return 1; }
static void vmm_drain(void){ for(int i=0;i<64;i++){ u32 s=vmw(40,0,0,0,0); if(s>>16==0xffff||(s&0xffff)<4) return; u32 x,y,z,f=vmw(39,4,&x,&y,&z); moveabs(x,y); buttons((f&0x20?1:0)|(f&0x10?2:0)|(f&8?4:0)); if((i8)z) in_push(IE_WHEEL,0,(i8)z,0); } }

// ---- PS/2 mouse ----
static int w8(int bit,int want){ for(int i=0;i<20000;i++) if(!!(inb(0x64)&bit)==want) return 1; return 0; }
static void cmd(u8 c){ w8(2,0); outb(0x64,c); } static int rd(void){ return w8(1,1)?inb(0x60):-1; }
static int aux(u8 c){ cmd(0xd4); w8(2,0); outb(0x60,c); for(int i=0;i<8;i++){ int s=w8(1,1)?inb(0x64):-1; if(s<0) return -1; int b=inb(0x60); if(s&0x20) return b; } return -1; }
static void ps2_start(void){
  static int done; if(done||inb(0x64)==0xff) return; done=1; cmd(0xad); while(inb(0x64)&1) inb(0x60); cmd(0xa8); cmd(0x20); int c=rd(); if(c>=0){ cmd(0x60); w8(2,0); outb(0x60,(c|3)&~0x30); }
  if(aux(0xf6)==0xfa){ static const u8 k[]={0xf3,200,0xf3,100,0xf3,80}; for(int i=0;i<6;i++) aux(k[i]); aux(0xf2); if(rd()==3) psz=4; aux(0xf3); aux(200); aux(0xf4); }   // Changing the rate in a fixed order turns the wheel on
  cmd(0xae); outb(0xa1,inb(0xa1)&~0x10); }
void mouse_byte(u8 b){
  if(!in_open) return; if(!pn&&!(b&8)) return; pk[pn++]=b; if(pn<psz) return; pn=0; if(absm==VMMOUSE){ vmm_drain(); return; }
  if(absm==REL&&!(pk[0]&0xc0)){ int dx=pk[1]-(pk[0]&0x10?256:0),dy=pk[2]-(pk[0]&0x20?256:0); if(dx||dy) moverel(dx,-dy); } else if(absm==VBOX) in_tick(1);
  buttons(pk[0]&7); if(psz==4){ int z=(i8)(pk[3]<<4)>>4; if(z) in_push(IE_WHEEL,0,z,0); } }
// The position in VirtualBox is known only when asked. Ask every 2ms, but only while the mouse is moving (0.2 seconds from the last move)
u64 in_poll; void in_tick(int force){ static u64 till; u32 x,y; if(!in_open||absm!=VBOX){ in_poll=0; return; } u64 n=now_ns(); if(vbox_mouse(&x,&y,force)) moveabs(x,y),till=n+200000000; in_poll=n<till?n+2000000:0; }

// USB mouse (moves by x,y) and tablet (abs: 0..32767 across the screen). z: wheel, away from you is positive
void in_mouse(int abs,int b,int x,int y,int z){ if(!in_open) return; if(abs) moveabs(x*2,y*2); else if(x||y) moverel(x,y); buttons(b&7); if(z) in_push(IE_WHEEL,0,-z,0); }

int in_start(void){
  fs_good();
  if(in_open) return -EBUSY; int w,h; gfx_size(&w,&h); if(!w) return -ENODEV; in_open=1; speed=100; rx=ry=0; qr=qw; pn=0; btn=0; mx=w/2; my=h/2; ps2_start(); absm=vbox_mouse_on(1)?VBOX:vmm_start()?VMMOUSE:REL; in_push(IE_MOVE,0,mx,my); return 0; }
void in_stop(void){ if(!in_open) return; if(absm==VBOX) vbox_mouse_on(0); if(absm==VMMOUSE) vmw(41,0xf5,0,0,0); in_open=0; con_redraw(); }
