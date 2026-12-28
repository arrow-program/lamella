// Devices: VGA text screen (with ANSI escapes) / serial / keyboard / TTY / ATA disks
#include "k.h"
#include "vt.h"
#define COM 0x3f8
enum { ICRNL=0x100, INLCR=0x40, IGNCR=0x80, OPOST=1, ONLCR=4, ISIG=1, ICANON=2, ECHO=8, ECHOE=0x10, ECHOK=0x20, ECHONL=0x40, ECHOCTL=0x200, IEXTEN=0x8000, TOSTOP=0x100 };
#define TIO0 {ICRNL,OPOST|ONLCR,0xbf,ISIG|ICANON|ECHO|ECHOE|ECHOK|ECHOCTL|IEXTEN,0,{3,28,127,21,4,0,1,0,17,19,26,0,18,15,23,22}}
static struct tty con;
static void vcur(void){ con_flush(cy*cols+cx,0); }
void con_tick(void){ int w,h; in_tick(0); splash_tick(); if(EVERY(2)&&gfx_want(&w,&h)) con_mode(w,h); if(con_pending()) con_flush(cy*cols+cx,1); }
static int have_serial;
static void sputc(u8 c){ if(!have_serial) return; for(int i=0;i<100000&&!(inb(COM+5)&0x20);i++); outb(COM,c); }
int ser_key(void){ return have_serial&&(inb(COM+5)&1)?inb(COM):-1; } void ser_puts(const char*s){ while(*s) sputc(*s++); }
static void conc(u8 c){ vputc(c); sputc(c); }
void con_write(const char*s,u64 n){ while(n--){ if(*s=='\n') conc('\r'); conc(*s++); } vcur(); }
void con_init(void){
  outb(COM+1,0); outb(COM+3,0x80); outb(COM,1); outb(COM+1,0); outb(COM+3,3); outb(COM+2,0xc7); outb(COM+4,0x0b);
  outb(COM+7,0x5a); have_serial=inb(COM+7)==0x5a; if(have_serial) outb(COM+1,1);
  con.tio=(struct termios)TIO0; con.refs=1; gfx_init(); con.winr=rows; con.winc=cols; vcur();
}
// Change the screen resolution (a write to /dev/display)
int con_mode(int w,int h){ int e=gfx_mode(w,h); if(e) return e; con.winr=rows; con.winc=cols; splash_redraw(); vcur(); if(con.fgpg) kill_group(con.fgpg,SIGWINCH); gfx_size(&w,&h); in_push(IE_SIZE,0,w,h); return 0; }
void con_redraw(void){ gfx_redraw(); con_flush(cy*cols+cx,1); }

// ---- TTY ----
static struct tty*ptys[33]; void pts_node(int n,int add);
static void pout(struct tty*t,const u8*b,u64 n,int nl){ for(;n--;b++){ if(nl&&*b=='\n'&&t->ow-t->or<OUTSZ) t->out[t->ow++%OUTSZ]='\r'; if(t->ow-t->or<OUTSZ) t->out[t->ow++%OUTSZ]=*b; } wakeup(&t->out); poll_wake(); }
static void tout(struct tty*t,const char*b,u64 n){ if(t->id) pout(t,(const u8*)b,n,1); else con_write(b,n); }
static void rpush(struct tty*t,int c){ if(t->rw-t->rr<4096){ t->rb[t->rw++%4096]=c; if(c=='\n'||c==0x100) t->lines++; } }
static void echo(struct tty*t,int c){ if(!(t->tio.l&ECHO)) return; if(c<32&&c!='\n'&&c!='\t'&&(t->tio.l&ECHOCTL)){ char b[2]={'^',c+64}; tout(t,b,2); } else tout(t,(char[]){c},1); }
static void rub(struct tty*t){ int c=t->lb[--t->ln]; while((c&0xc0)==0x80&&t->ln) c=t->lb[--t->ln]; if(t->tio.l&ECHO){ tout(t,"\b \b",3); if(c<32) tout(t,"\b \b",3); } }
static void wake(struct tty*t){ wakeup(t); poll_wake(); }
static void tinput(struct tty*t,int c){
  struct termios*o=&t->tio; u8*lb=t->lb;
  if(c=='\r'){ if(o->i&IGNCR) return; if(o->i&ICRNL) c='\n'; } else if(c=='\n'&&(o->i&INLCR)) c='\r';
  if((o->l&ISIG)&&c){
    int s= c==o->cc[0]?SIGINT: c==o->cc[1]?SIGQUIT: c==o->cc[10]?SIGTSTP:0;
    if(s){ echo(t,c); t->ln=0; t->rr=t->rw; t->lines=0; if(t->fgpg) kill_group(t->fgpg,s); return; }
  }
  if(o->l&ICANON){
    if(c==o->cc[2]||c=='\b'){ if(t->ln) rub(t); return; }
    if(c==o->cc[3]){ while(t->ln) rub(t); return; }
    if(c==o->cc[14]){ while(t->ln&&lb[t->ln-1]==' ') rub(t); while(t->ln&&lb[t->ln-1]!=' ') rub(t); return; }
    if(c==o->cc[4]||c=='\n'){ if(c=='\n'&&(o->l&(ECHO|ECHONL))) tout(t,"\n",1); for(int i=0;i<t->ln;i++) rpush(t,lb[i]); t->ln=0; rpush(t,c=='\n'?'\n':0x100); wake(t); return; }
    if(t->ln<1000){ lb[t->ln++]=c; echo(t,c); } return;
  }
  echo(t,c); rpush(t,c); wake(t);
}
void tty_input(int c){ tinput(&con,c); }
static int tready(struct tty*t){ return (t->tio.l&ICANON)?t->lines>0:t->rw!=t->rr; }
int tty_poll(struct tty*t){ return t->dead?17:(!t->id||OUTSZ-(t->ow-t->or)>=1024?4:0)|(tready(t)?1:0); }
i64 tty_read(struct tty*t,u64 u,u64 n,int nb){
  if(!t->id) fs_good(),splash_end();
  if(!n) return 0; struct termios*o=&t->tio;
  while(current->tty==t->id&&current->pgid!=t->fgpg&&t->fgpg){           // Stop a background process that tries to read
    if(current->sig->a[SIGTTIN].handler==1||(current->blocked&SIGBIT(SIGTTIN))) return -EIO;
    kill_group(current->pgid,SIGTTIN); return -ERESTART;
  }
  int timed=!(o->l&ICANON)&&o->cc[6]==0; u64 dl=timed?ticks+o->cc[5]*(HZ/10):0;
  while(!tready(t)){
    if(t->dead) return 0; if(nb) return -EAGAIN; if(timed&&ticks>=dl) return 0;
    int r=sleep_on(t,dl); if(r==-EINTR) return -ERESTART;
  }
  u64 k=0;
  while(k<n&&t->rr!=t->rw){
    int c=t->rb[t->rr++%4096]; if(c=='\n'||c==0x100) t->lines--;
    if(c==0x100){ if(!(o->l&ICANON)) continue; break; }
    u8 b=c; if(copy_to_user(u+k,&b,1)) return -EFAULT; k++;
    if(c=='\n'&&(o->l&ICANON)) break;
  }
  return k;
}
i64 tty_write(struct tty*t,u64 u,u64 n,int nb){
  char b[256]; u64 k=0; int nl=(t->tio.o&OPOST)&&(t->tio.o&ONLCR);
  while(k<n){ u64 m=MIN(n-k,256);
    if(t->id){ if(t->dead) return -EIO; if(OUTSZ-(t->ow-t->or)<512){ if(nb) return k?(i64)k:-EAGAIN; if(sleep_on(&t->ow,0)==-EINTR) return k?(i64)k:-ERESTART; continue; } }
    if(copy_from_user(b,u+k,m)) return k?(i64)k:-EFAULT;
    if(t->id) pout(t,(u8*)b,m,nl); else if(nl) con_write(b,m); else { for(u64 i=0;i<m;i++) conc(b[i]); vcur(); }
    k+=m; }
  return n;
}
i64 tty_ioctl(struct tty*t,u64 cmd,u64 a){
  int v;
  switch(cmd){
  case 0x5401: return copy_to_user(a,&t->tio,36);
  case 0x5404: t->rr=t->rw; t->lines=0; t->ln=0; /* fallthrough */
  case 0x5402: case 0x5403: { int was=t->tio.l&ICANON; if(copy_from_user(&t->tio,a,36)) return -EFAULT;
    if(was&&!(t->tio.l&ICANON)){ for(int i=0;i<t->ln;i++) rpush(t,t->lb[i]); t->ln=0; } wake(t); return 0; }
  case 0x540b: t->rr=t->rw; t->lines=0; t->ln=0; return 0;
  case 0x540e: current->tty=t->id; t->fgpg=current->pgid; return 0;
  case 0x540f: v=t->fgpg; return copy_to_user(a,&v,4);
  case 0x5410: if(copy_from_user(&v,a,4)) return -EFAULT; t->fgpg=v; return 0;
  case 0x5413: { u16 w[4]={t->winr,t->winc,0,0}; return copy_to_user(a,w,8); }
  case 0x5414: { u16 w[4]; if(copy_from_user(w,a,8)) return -EFAULT; int d=t->winr!=w[0]||t->winc!=w[1]; t->winr=w[0]; t->winc=w[1]; if(d&&t->id&&t->fgpg) kill_group(t->fgpg,SIGWINCH); return 0; }
  case 0x541b: v=t->rw-t->rr; return copy_to_user(a,&v,4);
  case 0x5422: current->tty=-1; return 0;
  case 0x5429: v=current->sid; return copy_to_user(a,&v,4);
  case 0x80045430: if(!t->id) return -ENOTTY; v=t->id-1; return copy_to_user(a,&v,4);
  case 0x40045431: return t->id?0:-ENOTTY;
  }
  return -ENOTTY;
}
void serial_irq(void){ while(inb(COM+5)&1) tty_input(inb(COM)); }

// ---- Virtual terminals: opening /dev/ptmx makes /dev/pts/N ----
struct tty*tty_of(struct file*f){ int d=f->ino?f->ino->dev:0,n=current->tty; if(f->tty) return f->tty; if(d==DEV_CONS||(d==DEV_TTY&&n==0)) return &con; return d==DEV_TTY&&n>0?ptys[n]:NULL; }
void tty_put(struct tty*t){ if(!t->id||--t->refs) return; ptys[t->id]=NULL; kfree(t->out); kfree(t); }
int ptmx_open(struct file*f){
  int n=1; while(n<33&&ptys[n]) n++; if(n==33) return -EAGAIN; struct tty*t=kmalloc(sizeof*t); if(!t) return -ENOMEM; t->out=kbig(OUTSZ); if(!t->out){ kfree(t); return -ENOMEM; }
  t->id=n; t->refs=1; t->winr=25; t->winc=80; t->tio=(struct termios)TIO0; ptys[n]=f->tty=t; pts_node(n-1,1); return 0; }
int pts_open(struct file*f,int noctty){ struct tty*t=ptys[f->ino->pid+1]; if(!t||t->dead) return -EIO; t->refs++; t->slaves++; t->opened=1; f->tty=t; if(!noctty&&current->sid==current->pid&&current->tty<0){ current->tty=t->id; t->fgpg=current->pgid; } return 0; }
void pts_close(struct tty*t){ t->slaves--; wakeup(&t->out); poll_wake(); tty_put(t); }
void ptmx_close(struct tty*t){   // The window was closed: tell the programs inside
  t->dead=1; pts_node(t->id-1,0); for(struct task*k=tasks;k;k=k->next) if(k->tty==t->id&&k->leader==k&&k->state!=ZOMBIE){ send_sig(k,SIGHUP); send_sig(k,SIGCONT); } wake(t); wakeup(&t->ow); tty_put(t); }
i64 ptmx_read(struct tty*t,u64 u,u64 n,int nb){
  while(t->or==t->ow){ if(t->opened&&!t->slaves) return -EIO; if(nb) return -EAGAIN; if(sleep_on(&t->out,0)==-EINTR) return -ERESTART; }
  u64 k=0; while(k<n&&t->or!=t->ow){ u32 o=t->or%OUTSZ; u64 m=MIN(MIN(n-k,t->ow-t->or),OUTSZ-o); if(copy_to_user(u+k,t->out+o,m)) return -EFAULT; t->or+=m; k+=m; } wakeup(&t->ow); poll_wake(); return k; }
// While the program does not read, what does not fit has to wait, or the middle of a long pasted text would be lost. Ctrl+C and the like always get through
static int troom(struct tty*t){ return t->rw-t->rr+((t->tio.l&ICANON)?t->ln+2:1)<=4096||!tready(t); }
i64 ptmx_write(struct tty*t,u64 u,u64 n,int nb){ for(u64 k=0;k<n;k++){ u8 c; if(copy_from_user(&c,u+k,1)) return k?(i64)k:-EFAULT; while(!troom(t)&&!((t->tio.l&ISIG)&&(c==3||c==26||c==28))){ if(k) return k; if(nb) return -EAGAIN; if(sleep_on(&t->rr,ticks+2)==-EINTR) return -ERESTART; } tinput(t,c); } return n; }
int ptmx_poll(struct tty*t){ if(!troom(t)&&(!poll_next||poll_next>now_ns()+20000000)) poll_next=now_ns()+20000000; return (troom(t)?4:0)|(t->or!=t->ow?1:0)|(t->opened&&!t->slaves?16:0); }

// ---- Keyboard (scan code set 1, JIS / US layout) ----
int keymap_jp=1;
static const char us0[]="\0\0331234567890-=\177\tqwertyuiop[]\r\0asdfghjkl;'`\0\\zxcvbnm,./\0*\0 ";
static const char us1[]="\0\033!@#$%^&*()_+\177\tQWERTYUIOP{}\r\0ASDFGHJKL:\"~\0|ZXCVBNM<>?\0*\0 ";
static const char jp0[]="\0\0331234567890-^\177\tqwertyuiop@[\r\0asdfghjkl;:`\0]zxcvbnm,./\0*\0 ";
static const char jp1[]="\0\033!\"#$%&'()\0=~\177\tQWERTYUIOP`{\r\0ASDFGHJKL+*~\0}ZXCVBNM<>?\0*\0 ";
static int keyc,kx; static void keys(const char*s){ if(in_open) in_push(IE_KEY,0x100+keyc,keyc|kx<<8,0); else while(*s) tty_input(*s++); }
static void kput(int c){ if(in_open) in_push(IE_KEY,c,keyc|kx<<8,0); else tty_input(c); }
void kbd_irq(void){ int st; while((st=inb(0x64))&1&&st!=0xff){ u8 c=inb(0x60); if(st&0x20) mouse_byte(c); else kbd_scan(c); } }
// One byte of scan code. USB keyboards are translated to these too (kernel/usb.c)
void kbd_scan(u8 c){
  static int shift,ctrl,alt,win,caps,e0;
  do { if(c==0xe0){ e0=1; continue; }
    int up=c&0x80,x=e0; c&=0x7f; e0=0; keyc=c; kx=x;
    if(!x&&(c==0x2a||c==0x36)){ shift=!up; continue; } if(x&&c==0x2a) continue;
    if(c==0x1d){ ctrl=!up; continue; } if(c==0x38){ alt=!up; kmods=shift|ctrl<<1|alt<<2; continue; } if(x&&(c==0x5b||c==0x5c)) win=!up; kmods=shift|ctrl<<1|alt<<2|win<<3; if(up){ if(in_open&&!(x&&c==0x2a)) in_push(IE_UP,0,c|x<<8,0); continue; } if(c==1&&splash_on){ splash_key(); continue; } if(in_open&&((c>=0x3b&&c<=0x44)||c==0x57||c==0x58)){ in_push(IE_KEY,0x100+c,c,0); continue; }
    if(c==0x3a){ caps^=1; continue; }
    if(x||(c>=0x47&&c<=0x53)){
      switch(c){ case 0x48: keys("\033[A"); break; case 0x50: keys("\033[B"); break; case 0x4d: keys("\033[C"); break; case 0x4b: keys("\033[D"); break;
      case 0x47: keys("\033[H"); break; case 0x4f: keys("\033[F"); break; case 0x49: keys("\033[5~"); break; case 0x51: keys("\033[6~"); break;
      case 0x53: keys("\033[3~"); break; case 0x52: keys("\033[2~"); break; case 0x1c: kput('\r'); break; case 0x35: kput('/'); break; case 0x5b: case 0x5c: if(in_open) in_push(IE_KEY,0x15b,0x15b,0); break; }
      continue;
    }
    int k=0; if(c<0x3a) k=(keymap_jp?(shift?jp1:jp0):(shift?us1:us0))[c];
    else if(c==0x73) k=shift?'_':'\\'; else if(c==0x7d) k=shift?'|':'\\'; else if(c==0x56) k=shift?'_':'\\';
    if(!k) continue;
    if(caps&&((k>='a'&&k<='z')||(k>='A'&&k<='Z'))) k^=32;
    if(ctrl){ if(k==' ') k=0; else k&=0x1f; }
    if(in_open) in_push(IE_KEY,k&255,c,0); else { if(alt) tty_input(27); tty_input(k); }
  } while(0);
}

// ---- ATA PIO (LBA28). unit: 0 = primary master, 1 = primary slave, 2 and 3 = secondary ----
static int sel[2]={-1,-1};   // The unit each cable talks to now
static int ata_wait(u16 p,int drq){ for(int i=0;i<10000000;i++){ u8 s=inb(p+7); if(s==0xff) return -EIO; if(s&0x80) continue; if(s&0x21) return -EIO; if(!drq||(s&8)) return 0; } return -EIO; }
// DMA: the IDE controller copies to and from memory by itself. Faster than PIO, which moves one word at a time, above all where every instruction is imitated. Falls back to PIO
static int dma=-1; static u16 bm; static u32*prd;
static void dma_init(void){
  dma=0; for(u32 d=0;d<256;d++){ u32 c=pci_r(d,8),b; if(c>>16!=0x0101||!(c&0x8000)) continue; b=pci_r(d,32); if(!(b&1)||!(b&0xfff0)) continue; if(!(prd=kmalloc(64))) return; pci_w(d,4,(pci_r(d,4)&0xffff)|5); bm=b&0xfff0; dma=1; return; } }
static int ata_dma(int unit,u32 lba,void*buf,u32 n,int wr){   // n up to 128. 0=done 1=try again with PIO
  u64 v=(u64)buf; if(dma<0) dma_init(); if(!dma||v<PHYS||v>=PHYS+0xffff0000ULL||(v&1)) return 1; u32 pa=V2P(v),by=n*512,k=0,c=MIN(by,65536-(pa&65535)); u16 p=unit&2?0x170:0x1f0,ct=p+0x206,q=bm+(unit&2?8:0);
  prd[k++]=pa; prd[k++]=(c&65535)|(c==by?1u<<31:0); if(c<by){ prd[k++]=pa+c; prd[k++]=(by-c)|1u<<31; }
  outb(q,0); outb(q+2,inb(q+2)|6); u32 t=V2P(prd); __asm__ volatile("outl %0,%1"::"a"(t),"Nd"((u16)(q+4))); outb(q,wr?0:8);
  outb(p+2,n); outb(p+3,lba); outb(p+4,lba>>8); outb(p+5,lba>>16); outb(p+7,wr?0xca:0xc8); for(int i=0;i<4;i++) inb(ct); outb(q,(wr?0:8)|1);
  for(u64 e=now_ns()+5000000000ULL;;){ u8 b=inb(q+2),s=inb(ct); if(b&2) break; if(!(s&0x80)&&(s&0x21)) break; if(!(b&1)&&!(s&0x88)){ outb(q,0); inb(p+7); return 0; } if(now_ns()>e) break; }
  outb(q,0); outb(q+2,6); inb(p+7); dma=0; kprintf("disk: DMA does not work here, using PIO\n"); outb(ct,6); for(int i=0;i<100;i++) inb(ct); outb(ct,2); sel[unit>>1]=-1; ata_wait(p,0); return 1; }   // The reset goes back to the master
// Talk to this unit from now on. The state of the other one on the cable does not matter: a CD drive that was asked if it is a disk keeps its error mark
static int ata_pick(int unit,u32 lba){
  u16 p=unit&2?0x170:0x1f0; int ch=unit>>1,same=sel[ch]==unit; if(same){ if(ata_wait(p,0)) return -EIO; } else for(int i=0;i<10000000&&(inb(p+7)&0x80);i++);
  outb(p+0x206,2); outb(p+6,0xe0|(unit&1)<<4|((lba>>24)&15)); if(same) return 0; for(int i=0;i<4;i++) inb(p+0x206); sel[ch]=unit; return ata_wait(p,0); }
static int ata_rw(int unit,u32 lba,void*buf,u32 n,int wr){
  u16*b=buf; u16 p=unit&2?0x170:0x1f0,ct=p+0x206;
  while(n){
    u32 k=MIN(n,128); if(ata_pick(unit,lba)) return -EIO;
    if(!ata_dma(unit,lba,b,k,wr)){ b+=k*256; goto done; } if(sel[unit>>1]!=unit&&ata_pick(unit,lba)) return -EIO; outb(p+2,k); outb(p+3,lba); outb(p+4,lba>>8); outb(p+5,lba>>16); outb(p+7,wr?0x30:0x20);
    for(int i=0;i<4;i++) inb(ct);
    for(u32 s=0;s<k;s++,b+=256){ if(ata_wait(p,1)) return -EIO; u16*q=b; u64 c=256;
      if(wr) __asm__ volatile("rep outsw":"+S"(q),"+c"(c):"d"(p):"memory"); else __asm__ volatile("rep insw":"+D"(q),"+c"(c):"d"(p):"memory"); }
done:
    if(wr){ if(ata_wait(p,0)) return -EIO; if(wr==1){ outb(p+7,0xe7); if(ata_wait(p,0)) return -EIO; } }
    lba+=k; n-=k;
  }
  return 0;
}
static int hda=-1; int disk_busy; static int unit_rw(int u,u32 lba,void*buf,u32 n,int wr){ disk_flush_end(); return u<4?ata_rw(u,lba,buf,n,wr):sd_rw(u-4,lba,buf,n,wr); }
int disk_rw(u32 lba,void*buf,u32 n,int wr){ disk_busy++; int e=unit_rw(MAX(hda,0),lba,buf,n,wr); disk_busy--; if(!e) boot_alive(); return e; }
// "Really store everything now" can take long. So: start it, look now and then, and get the result. Anyone else who needs a disk meanwhile waits for it first
static int fl_u,fl_r; static u64 fl_end;
void disk_flush_go(void){ disk_flush_end(); int u=MAX(hda,0); fl_end=now_ns()+30000000000ULL; if(u>3) fl_r=sd_flush_go(u-4); else { u16 p=u&2?0x170:0x1f0; if(!(fl_r=ata_pick(u,0))){ outb(p+7,0xe7); for(int i=0;i<4;i++) inb(p+0x206); } } if(!fl_r) fl_u=u+1; }
int disk_flush_done(void){ if(!fl_u||now_ns()>fl_end) return 1; int u=fl_u-1; return u>3?sd_flush_done(u-4):!(inb(u&2?0x376:0x3f6)&0x80); }
int disk_flush_end(void){ if(fl_u){ int u=fl_u-1; fl_u=0; fl_r=u>3?sd_flush_end(u-4):ata_wait(u&2?0x170:0x1f0,0); } return fl_r; }
static char ata_model[41]; static u32 ata_id(int u){   // Size in sectors. 0 for no disk, CD drives and so on
  u32 n=0; u16*b=kmalloc(512),p=u&2?0x170:0x1f0,ct=p+0x206; if(!b) return 0; if(inb(p+7)==0xff) goto out; outb(ct,2); outb(p+6,0xa0|(u&1)<<4); sel[u>>1]=u; for(int i=0;i<8;i++) inb(ct); u8 s=inb(p+7); if(!s||s==0xff) goto out;
  outb(p+7,0xec); for(int i=0;i<4;i++) inb(ct); if(!inb(p+7)||ata_wait(p,1)) goto out; u16*q=b; u64 c=256; __asm__ volatile("rep insw":"+D"(q),"+c"(c):"d"(p):"memory"); n=b[60]|(u32)b[61]<<16; int k=0; for(int i=0;i<40;i++){ u8 h=((u8*)(b+27))[i^1]; if(h>32&&h<127) ata_model[k++]=h; else if(k&&ata_model[k-1]!=' ') ata_model[k++]=' '; } while(k&&ata_model[k-1]==' ') k--; ata_model[k]=0;
out: kfree(b); return n; }
// hda: the disk Lamella is on, or while trying from a CD, the first disk (CDs are skipped). hdb: the first one after that (read only), looked for at every open
// Units: 0-3 the places of the IDE cables, from 4 SATA and NVMe disks (kernel/sd.c)
#define UNITS (4+sd_n)
static int hdb; u32 hdb_secs,hda_secs; static u32 unit_id(int u){ sd_scan(); return u<4?ata_id(u):sd_size(u-4); }
int hdb_find(void){ hdb_secs=0; for(int u=0;u<UNITS&&!hdb_secs;u++) if(u!=hda&&(hdb_secs=unit_id(u))) hdb=u; return hdb_secs?0:-ENXIO; }
int hda_find(void){ if(hda>=0&&(hda_secs=unit_id(hda))) return 0; for(int u=0;u<UNITS;u++) if((hda_secs=unit_id(u))){ hda=u; return 0; } return -ENXIO; }
// Find the disk that has this at the given place. That is the one we started from
int hda_match(u32 lba,const void*want,void*b){ sd_scan(); for(int u=0;u<UNITS;u++) if((hda_secs=unit_id(u))>lba&&!unit_rw(u,lba,b,1,0)&&!memcmp(b,want,512)){ hda=u; return 0; } hda=-1; hda_secs=0; return -ENXIO; } int hda_unit(void){ return hda; }
// The n-th disk, for the list of the installer. pick: /dev/hda is this one from now on (only while started from a CD)
int disk_nth(int n,struct dinfo*d,int pick){ sd_scan(); for(int u=0;u<UNITS;u++){ u32 z=unit_id(u); if(!z||n--) continue; if(pick){ hda=u; hda_secs=z; return 0; } memset(d,0,sizeof*d); d->unit=u; d->secs=z; if(u<4){ static const char*const at[]={"primary master","primary slave","secondary master","secondary slave"}; ksnprintf(d->where,24,"IDE %s",at[u]); strcpy(d->model,ata_model); } else sd_name(u-4,d->where,24,d->model,41); return 0; } return -ENXIO; }
int hda_read(u32 lba,void*b,u32 n){ return disk_rw(lba,b,n,0); }
int hdb_read(u32 lba,void*b,u32 n){ return unit_rw(hdb,lba,b,n,0); }
void poweroff(void){ sd_stop(); acpi_off(); outw(0x604,0x2000); outw(0xb004,0x2000); outw(0x4004,0x3400); kprintf("\nIt is now safe to turn off your computer.\n"); for(;;) __asm__ volatile("cli; hlt"); }
const char*disk_kind(void){ return hda>3?sd_kind(hda-4):dma>0?"DMA":"PIO"; }
void reboot(void){ sd_stop(); wrmsr(0x10,0);   // Set the clock back to 0 so that the next start can measure the BIOS time
  for(int i=0;i<100000&&(inb(0x64)&2);i++); outb(0x64,0xfe); struct { u16 l; u64 b; } __attribute__((packed)) z={0,0}; __asm__ volatile("lidt %0; int3"::"m"(z)); for(;;); }
