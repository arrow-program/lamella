// Keyboards, mice and tablets on USB: what their reports mean. The same for every kind of controller (usb.c, usb2.c)
#include "k.h"
static const u8 h2s[]={   // HID key number (from 4) to scan code set 1. Top bit: with e0 in front
  0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c,2,3,4,5,6,7,8,9,10,11,0x1c,1,0x0e,0x0f,0x39,0x0c,0x0d,0x1a,0x1b,0x2b,0x2b,0x27,0x28,0x29,0x33,0x34,0x35,0x3a,
  0x3b,0x3c,0x3d,0x3e,0x3f,0x40,0x41,0x42,0x43,0x44,0x57,0x58,0,0x46,0,0xd2,0xc7,0xc9,0xd3,0xcf,0xd1,0xcd,0xcb,0xd0,0xc8,0x45,0xb5,0x37,0x4a,0x4e,0x9c,0x4f,0x50,0x51,0x4b,0x4c,0x4d,0x47,0x48,0x49,0x52,0x53,0x56,0xdd },mods[8]={0x1d,0x2a,0x38,0xdb,0x9d,0x36,0xb8,0xdc};
static int rep; static u64 rept;   // The key that repeats while held, and when it does so next
static int code_of(int k){ if(k>=4&&k-4<(int)sizeof h2s) return h2s[k-4]; return k==0x87?0x73:k==0x88?0x70:k==0x89?0x7d:k==0x8a?0x79:k==0x8b?0x7b:0; }
static void send(int c,int up){ if(!c) return; if(c&0x80) kbd_scan(0xe0); kbd_scan((c&0x7f)|(up?0x80:0)); }
static int in6(const u8*r,u8 k){ for(int i=2;i<8;i++) if(r[i]==k) return 1; return 0; }
// l: the last report of this keyboard (8 bytes)
void hid_report(int kind,u8*l,const u8*b,int n){
  if(kind==HID_KBD){ if(n<8||b[2]==1) return;   // 1: too many keys at once
    for(int i=2;i<8;i++) if(l[i]&&!in6(b,l[i])){ int c=code_of(l[i]); send(c,1); if(c==rep) rep=0; } for(int i=0;i<8;i++) if((b[0]^l[0])>>i&1) send(mods[i],!(b[0]>>i&1));
    for(int i=2;i<8;i++) if(b[i]&&!in6(l,b[i])){ int c=code_of(b[i]); send(c,0); rep=c==0x3a?0:c; rept=ticks+45; } memcpy(l,b,8); return; }
  if(kind==HID_TABLET){ if(n>=5) in_mouse(1,b[0],b[1]|b[2]<<8,b[3]|b[4]<<8,n>5?(i8)b[5]:0); } else if(kind==HID_MOUSE&&n>=3) in_mouse(0,b[0],(i8)b[1],(i8)b[2],n>3?(i8)b[3]:0); }
// It was pulled out: let go of the keys that were held
void hid_gone(int kind,u8*l){ static const u8 none[8]; if(kind==HID_KBD) hid_report(kind,l,none,8); }
void hid_tick(void){ if(rep&&ticks>=rept){ send(rep,0); rept=ticks+4; } }
// Reads a configuration descriptor. The first keyboard, mouse, tablet or hub in it, or a stick
int usb_parse(const u8*d,int n,struct usbif*u){
  memset(u,0,sizeof*u); int k=0; for(int i=0;i+2<=n&&d[i]>=2;i+=d[i]){
    if(d[i+1]==4&&i+9<=n){ if(u->kind) break; k=0; if(d[i+3]) continue; int c=d[i+5],s=d[i+6],p=d[i+7]; k=c==9?USB_HUB:c==8&&s==6&&p==0x50?USB_STICK:c!=3?0:s==1?(p==1?HID_KBD:p==2?HID_MOUSE:0):HID_TABLET; u->ifn=d[i+2]; }
    if(d[i+1]==5&&i+7<=n&&k){ int a=d[i+2],t=d[i+3]&3,w=(d[i+4]|d[i+5]<<8)&0x7ff; if(k==USB_STICK){ if(t!=2) continue; if(a&0x80) u->in=a,u->min=w; else u->out=a,u->mout=w; if(u->in&&u->out) u->kind=k; } else if(t==3&&a&0x80&&w){ u->in=a; u->min=w; u->iv=d[i+6]; u->kind=k; } } }
  return u->kind; }
// Only the tablet of QEMU: other devices that are not simple keyboards or mice need their report descriptor read. d: device descriptor
int hid_tablet_ok(const u8*d){ return d[8]==0x27&&d[9]==6&&d[10]==1&&!d[11]; }
