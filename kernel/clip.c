// The clipboard: one text (UTF-8) for the whole system, in /dev/clip. A write replaces it, a read gives it, poll tells that somebody else changed it.
// In VirtualBox it is shared with the host, if that is allowed in the settings of the VM. Only "there is a text" is told in advance. The text itself is fetched when it is pasted, so what is copied on the host stays there until then.
// The host is spoken to with requests (HGCM) that it answers later by setting a bit in them, and the clock looks for that bit. On the way the text is UTF-16 with CR LF and a zero at the end.
#include "k.h"
enum { MAXTEXT=1<<20, WIDE=(MAXTEXT+1)*2, ASYNC=2903 };
enum { OFF, CONNECT, ON, DEAD };
static u8*txt; static u32 len,seq=1; static int host,shared,st;   // host: the newest text is on the host and not here yet  shared: what is here came from the host
static u16*wide; static u32 wlen; static int tell;                 // Our text for the host (bytes)  tell: it has to hear that there is one
static u8*rbuf; static u32 rcap;                                   // Where the host puts its text
struct hg { u32 size,ver,type; int rc; u32 r1,r2,flags; int result; u32 a[56]; };   // One request (256 bytes)
static u64 first;   // Until then the host may still say for the first time what it has
static struct hg*q; static int busy[4]; enum { WAIT, READ, SEND, TELL }; static u32 id; static u16 port;
static void submit(int k,u32 type,u32 n){ struct hg*h=&q[k]; h->size=32+n; h->ver=0x10001; h->type=type; h->rc=-1; h->r1=h->r2=h->flags=0; h->result=0; busy[k]=1; __asm__ volatile("":::"memory"); outl(port,V2P(h)); __asm__ volatile("":::"memory"); }
static int done(int k){ struct hg*h=&q[k]; if(!busy[k]||(*(volatile int*)&h->rc==ASYNC&&!(*(volatile u32*)&h->flags&1))) return 0; busy[k]=0; if(h->rc<0) h->result=h->rc; return 1; }
static u32*call(int k,u32 fn,int n){ struct hg*h=&q[k]; memset(h,0,sizeof*h); h->a[0]=id; h->a[1]=fn; h->a[2]=n; return h->a+3; }   // n values of 4 words: type (1 = number, 5 = memory it reads, 6 = memory it writes), size, address
static void mem(u32*p,int type,void*b,u32 n){ p[0]=type; p[1]=n; *(u64*)(p+2)=(u64)b; }
static void changed(void){ seq++; poll_wake_on(&seq); wakeup(&seq); }
static void hear(void){ u32*p=call(WAIT,1,2); p[0]=p[4]=1; submit(WAIT,63,12+32); }
static void drop(void){ kfree(txt); txt=NULL; len=0; }
void clip_tick(void){   // Every 10ms
  static u64 again; if(st==OFF||st==DEAD) return;
  if(st==CONNECT){ if(!done(WAIT)) return; if(q[WAIT].result<0){ st=DEAD; return; } id=q[WAIT].a[33]; st=ON; hear(); return; }
  if(done(WAIT)){ u32 m=q[WAIT].a[4],f=q[WAIT].a[8]; if(q[WAIT].result<0){ again=ticks+HZ; } else {
      if(m==1){ st=DEAD; return; }
      if(m==3){ first=0; host=f&1; tell=0; shared=1; len=0; changed(); }          // Something was copied on the host. txt is freed at the next read or write, not here in the interrupt
      if(m==2&&!busy[SEND]){ u32*p=call(SEND,4,2); p[0]=1; p[1]=1; static u16 none; mem(p+4,5,wide&&!shared?wide:&none,wide&&!shared?wlen:2); submit(SEND,63,12+32); }
      hear(); } }
  if(again&&ticks>=again&&!busy[WAIT]) again=0,hear();
  done(SEND); done(TELL); if(tell&&!busy[TELL]){ tell=0; u32*p=call(TELL,2,1); p[0]=1; p[1]=1; submit(TELL,63,12+16); }
  if(busy[READ]&&(q[READ].rc!=ASYNC||(*(volatile u32*)&q[READ].flags&1))) wakeup(&rbuf); }
void clip_open(struct file*f){ f->wr=seq; if(st!=OFF||!(port=vbox_port())) return; u64 p=alloc_page(); if(!p) return; q=P2V(p); memset(q,0,4096); st=CONNECT; first=ticks+HZ/2; q[WAIT].a[0]=2; strcpy((char*)&q[WAIT].a[1],"VBoxSharedClipboard"); submit(WAIT,60,136); }
static u32 narrow(const u16*w,u32 n,u8*o){   // UTF-16 to UTF-8 (only counts if o is NULL). CR LF becomes LF
  u32 k=0; for(u32 i=0;i<n&&w[i];i++){ u32 c=w[i]; if(c==0xfeff&&!i) continue; if(c=='\r'&&i+1<n&&w[i+1]=='\n') continue; if(c>=0xd800&&c<0xe000) c=c<0xdc00&&i+1<n&&w[i+1]>=0xdc00&&w[i+1]<0xe000?0x10000+((c-0xd800)<<10)+(w[++i]-0xdc00):0xfffd;
    int m=c<0x80?1:c<0x800?2:c<0x10000?3:4; if(o){ if(m==1) o[k]=c; else { for(int j=m-1;j;j--) o[k+j]=0x80|(c&63),c>>=6; o[k]=(0xf00>>m)|c; } } k+=m; } return k; }
static u32 widen(const u8*s,u32 n,u16*o){   // UTF-8 to UTF-16, in units. LF becomes CR LF. What is not UTF-8 becomes the sign for it
  u32 k=0; for(u32 i=0;i<n;){ u32 c=s[i++]; int m=c<0x80?0:c>=0xc2&&c<0xe0?1:c>=0xe0&&c<0xf0?2:c>=0xf0&&c<0xf5?3:-1; if(m>0){ u32 v=c&(63>>m); int j=0; while(j<m&&i+j<n&&(s[i+j]&0xc0)==0x80) v=v<<6|(s[i+j++]&63); if(j<m||(m==2&&(v<0x800||(v>=0xd800&&v<0xe000)))||(m==3&&(v<0x10000||v>0x10ffff))) c=0xfffd; else c=v,i+=m; } else if(m<0) c=0xfffd;
    if(!c) continue; if(c=='\n'&&!(i>1&&s[i-2]=='\r')){ if(o) o[k]='\r'; k++; } if(c>=0x10000){ if(o) o[k]=0xd800+((c-0x10000)>>10),o[k+1]=0xdc00+(c&1023); k+=2; } else { if(o) o[k]=c; k++; } } if(o) o[k]=0; return k+1; }
static int fetch(void){   // Gets the text from the host. Several programs may wait here at the same time
  u64 end=ticks+3*HZ; while(host){ if(st!=ON) return -EIO; if(!busy[READ]){ if(!rbuf&&!(rbuf=kbig(rcap=65536))) return -ENOMEM; u32*p=call(READ,3,3); p[0]=1; p[1]=1; mem(p+4,6,rbuf,rcap); p[8]=1; submit(READ,63,12+48); }
    u32 s=seq; while(!done(READ)){ if(ticks>=end) return -ETIMEDOUT; if(sleep_on(&rbuf,ticks+2)==-EINTR) return -ERESTART; if(!busy[READ]) break; }
    if(seq!=s||!host) continue; if(q[READ].result<0) return -EIO; u32 n=q[READ].a[12];                   // Copied anew in the meantime: once more
    if(n>rcap){ if(n>WIDE*2) return -EFBIG; kfree(rbuf); if(!(rbuf=kbig(rcap=PGUP(n)))) return -ENOMEM; continue; }
    u32 k=narrow((u16*)rbuf,n/2,NULL); drop(); if(k>MAXTEXT*2) return -EFBIG; if(k&&!(txt=kbig(k))) return -ENOMEM; narrow((u16*)rbuf,n/2,txt); len=k; host=0; shared=1; if(rcap>65536) kfree(rbuf),rbuf=NULL; wakeup(&rbuf); }
  return 0; }
i64 clip_read(struct file*f,u64 u,u64 n){ while(!f->pos&&!host&&!len&&ticks<first&&(st==CONNECT||st==ON)) if(sleep_on(&seq,ticks+2)==-EINTR) return -ERESTART;
  if(!f->pos||host){ int e=fetch(); if(e) return e; } if(f->pos>=len) return 0; n=MIN(n,len-f->pos); if(copy_to_user(u,txt+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
i64 clip_write(struct file*f,u64 u,u64 n){   // One write is one text
  if(n>MAXTEXT) return -EFBIG; u8*t=n?kbig(n):NULL; if(n&&!t) return -ENOMEM; if(n&&copy_from_user(t,u,n)){ kfree(t); return -EFAULT; } u16*w=NULL; u32 k=0; if(vbox_port()&&n){ k=widen(t,n,NULL); w=kbig(k*2); if(!w){ kfree(t); return -ENOMEM; } widen(t,n,w); }
  while(busy[SEND]&&st==ON&&!done(SEND)) if(sleep_on(&busy[SEND],ticks+1)==-EINTR){ kfree(t); kfree(w); return -ERESTART; }   // The host is just reading the old one
  drop(); kfree(wide); txt=t; len=n; wide=w; wlen=k*2; host=shared=0; tell=n>0; changed(); f->wr=seq; return n; }
// 0x4c20: which text it is (number, 0 = nothing 1 = made here 2 = from the host), and poll waits for the next one  0x4c21: forget it, because somebody else signs in. The host can still offer its own
i64 clip_ioctl(struct file*f,u64 c,u64 a){ if(c==0x4c20){ int v[2]={seq,host||(len&&shared)?2:len?1:0}; f->wr=seq; return copy_to_user(a,v,8)?-EFAULT:0; } if(c==0x4c21){ if(busy[SEND]&&st==ON&&!done(SEND)) return -EAGAIN; int h=host||(shared&&len); drop(); kfree(wide); wide=NULL; wlen=0; tell=0; host=h; shared=h; changed(); return 0; } return -ENOTTY; }
int clip_poll(struct file*f){ poll_keys|=poll_key(&seq); return 4|(f->wr!=(int)seq?1:0); }
