// Tools for waiting: epoll, eventfd, timerfd, memfd
#include "k.h"
u32 poll_gen; u64 poll_next;   // poll_gen: goes up whenever something happens  poll_next: time of the earliest timerfd among those checked (0=none)
enum { EP=1, EV, TM, NL, IN, ET=1u<<31, ONESHOT=1<<30, NB=04000, CX=02000000 };
struct item { struct item*next; int fd; struct file*f; u32 want,last,gen; u64 data; };
struct ev { struct ev*next; int kind,sem,clk; u64 n,at,every; struct item*it; u8*b; u32 bl,br; };   // b,bl,br: answers of a netlink socket, how much there is and how much was read
static struct ev*eps,*nls; static int depth;
static i64 mk(int kind,int fl,struct ev**o){ struct ev*e=kmalloc(sizeof*e); struct file*f=file_new(); struct inode*i=inode_new(T_CHR,0600); if(!e||!f||!i){ kfree(e); kfree(f); iput(i); return -ENOMEM; } e->kind=kind; i->dev=DEV_EVENT; f->ino=i; f->ev=e; f->flags=2|(fl&NB); if(kind==EP){ e->next=eps; eps=e; } int fd=fd_alloc(f,!!(fl&CX)); if(fd<0){ file_put(f); return fd; } *o=e; return fd; }
void ev_close(struct ev*e){ for(struct ev**p=&nls;*p;p=&(*p)->next) if(*p==e){ *p=e->next; break; } for(struct ev**p=&eps;*p;p=&(*p)->next) if(*p==e){ *p=e->next; break; } while(e->it){ struct item*x=e->it; e->it=x->next; x->f->watched--; kfree(x); } kfree(e->b); kfree(e); }
void ev_forget(struct file*f){ for(struct ev*e=eps;e;e=e->next) for(struct item**p=&e->it;*p;) if((*p)->f==f){ struct item*x=*p; *p=x->next; kfree(x); } else p=&(*p)->next; }   // Stop watching a file that was closed
i64 ev_fd(u32 n,int fl){ if(fl&~(1|NB|CX)) return -EINVAL; struct ev*e; i64 r=mk(EV,fl,&e); if(r>=0){ e->n=n; e->sem=fl&1; } return r; }
i64 ev_mem(int fl){ if(fl&~27) return -EINVAL; struct file*f=file_new(); struct inode*i=inode_new(T_REG,0777); if(!f||!i){ kfree(f); iput(i); return -ENOMEM; } i->vol=1; i->nlink=0; i->seal=!(fl&2); f->ino=i; f->flags=2; int fd=fd_alloc(f,fl&1); if(fd<0) file_put(f); return fd; }
static u64 rings(struct ev*e){ u64 t=now_ns(),k=0; if(e->at&&t>=e->at){ k=1; if(e->every){ k+=(t-e->at)/e->every; e->at+=k*e->every; } else e->at=0; e->n+=k; } return e->n; }
int ev_poll(struct ev*e){
  poll_keys|=poll_key(e);
  if(e->kind==NL) return (e->br<e->bl?1:0)|4; if(e->kind==IN) return 0;
  if(e->kind==EV) return (e->n?1:0)|(e->n<~0ULL-1?4:0); if(e->kind==TM){ if(rings(e)) return 1; if(e->at&&(!poll_next||e->at<poll_next)) poll_next=e->at; return 0; }
  if(depth>4) return 0; depth++; int r=0; for(struct item*x=e->it;x;x=x->next){ u32 g=x->want?file_poll(x->f)&(x->want|0x18):0; if(g&&(!(x->want&ET)||(g&~x->last)||x->gen!=poll_gen)) r=1; } depth--; return r; }
i64 ev_read(struct ev*e,u64 u,u64 n,int nb){ if(e->kind==EP||e->kind==NL) return -EINVAL; if(e->kind==IN){ if(nb) return -EAGAIN; for(;;) if(sleep_on(e,0)==-EINTR) return -ERESTART; } if(n<8) return -EINVAL; for(;;){ if(e->kind==TM) rings(e); if(e->n) break; if(nb) return -EAGAIN; if(sleep_ns(e,e->kind==TM?e->at:0)==-EINTR) return -ERESTART; } u64 v=e->sem?1:e->n; e->n-=v; if(copy_to_user(u,&v,8)) return -EFAULT; if(e->kind==EV){ wakeup(e); poll_wake_on(e); } return 8; }
i64 ev_write(struct ev*e,u64 u,u64 n,int nb){ u64 v; if(e->kind!=EV||n<8) return -EINVAL; if(copy_from_user(&v,u,8)) return -EFAULT; if(v==~0ULL) return -EINVAL; while(e->n>~0ULL-1-v){ if(nb) return -EAGAIN; if(sleep_on(e,0)==-EINTR) return -ERESTART; } e->n+=v; if(v){ wakeup(e); poll_wake_on(e); } return 8; }
i64 tm_new(int clk,int fl){ struct ev*e; if(clk!=0&&clk!=1&&clk!=7&&clk!=8&&clk!=9) return -EINVAL; i64 r=mk(TM,fl,&e); if(r>=0) e->clk=clk==0||clk==8; return r; }
static int tm_out(struct ev*e,u64 u){ u64 t=e->at?MAX((i64)(e->at-now_ns()),1):0,v[4]={e->every/1000000000,e->every%1000000000,t/1000000000,t%1000000000}; return copy_to_user(u,v,32); }
i64 tm_set(struct ev*e,int fl,u64 u,u64 old){ u64 v[4]; if(!e||e->kind!=TM) return -EINVAL; if(copy_from_user(v,u,32)) return -EFAULT; if(v[1]>=1000000000||v[3]>=1000000000) return -EINVAL; rings(e); if(old&&tm_out(e,old)) return -EFAULT; u64 t=v[2]*1000000000+v[3]; e->n=0; e->every=v[0]*1000000000+v[1]; if(t){ if(!(fl&1)) t+=now_ns(); else if(e->clk){ t-=wall_ns()-now_ns(); if((i64)t<=0) t=1; } } e->at=t; wakeup(e); poll_poke(e); return 0; }
i64 tm_get(struct ev*e,u64 u){ if(!e||e->kind!=TM) return -EINVAL; rings(e); return tm_out(e,u)?-EFAULT:0; }
i64 ep_new(int fl){ struct ev*e; return mk(EP,fl&CX,&e); }
i64 ep_ctl(struct ev*e,int op,int fd,u64 u){
  struct { u32 ev; u64 data; } __attribute__((packed)) v={0,0}; if(!e||e->kind!=EP) return -EINVAL; struct file*f=(u32)fd<(u32)current->files->n?current->files->fd[fd]:NULL; if(!f) return -EBADF; if(f->ev==e) return -EINVAL; if(op!=2&&copy_from_user(&v,u,12)) return -EFAULT; if(f->ino&&(f->ino->type==T_REG||f->ino->type==T_DIR)&&!f->pipe) return -EPERM;
  struct item**p=&e->it; while(*p&&!((*p)->fd==fd&&(*p)->f==f)) p=&(*p)->next; struct item*x=*p; if(op==1){ if(x) return -EEXIST; if(!(x=kmalloc(sizeof*x))) return -ENOMEM; x->fd=fd; x->f=f; f->watched++; x->next=NULL; *p=x; } else if(!x) return -ENOENT; else if(op==2){ *p=x->next; f->watched--; kfree(x); return 0; } else if(op!=3) return -EINVAL; x->want=v.ev; x->data=v.data; x->last=0; x->gen=poll_gen-1; poll_poke(e); return 0; }
i64 ep_wait(struct ev*e,u64 u,int max,i64 ns){
  if(!e||e->kind!=EP||max<=0) return -EINVAL; u64 dl=ns>0?now_ns()+ns:0; for(;;){ int c=0; poll_next=0; poll_keys=poll_key(e); struct item*end=NULL; for(struct item*x=e->it;x&&c<max;x=x->next){ if(!(x->want&~(ET|ONESHOT))&&!x->want) continue; u32 g=file_poll(x->f)&((x->want&0xffff)|0x18); if((x->want&0x40)&&(g&1)) g|=0x40; if((x->want&0x100)&&(g&4)) g|=0x100; if((x->want&0x2000)&&(g&16)) g|=0x2000;
      int go=g&&(!(x->want&ET)||(g&~x->last)||x->gen!=poll_gen); x->last=g; if(!go) continue; x->gen=poll_gen; struct { u32 ev; u64 data; } __attribute__((packed)) v={g,x->data}; if(copy_to_user(u+c*12,&v,12)) return c?c:-EFAULT; if(x->want&ONESHOT) x->want=0; c++; end=x; }
    if(c==max&&end&&end->next){ struct item*t=end->next,*l=t; end->next=NULL; while(l->next) l=l->next; l->next=e->it; e->it=t; }   // The rest is looked at first next time
    if(c||ns==0||(dl&&now_ns()>=dl)) return c; u64 w=poll_next&&(!dl||poll_next<dl)?poll_next:dl; if(poll_sleep(w)==-EINTR) return -EINTR; } }

// ---- netlink: only enough to ask which network cards and addresses there are, and to hear when they change ----
int ev_netlink(struct ev*e){ return e->kind==NL; }
i64 nl_new(int type,int proto){ if(proto) return -EPROTONOSUPPORT; struct ev*e; i64 r=mk(NL,type,&e); if(r>=0) e->next=nls,nls=e; return r; }
static u8*nl_attr(u8*p,int t,const void*d,int n){ *(u16*)p=n+4; *(u16*)(p+2)=t; memcpy(p+4,d,n); return p+((n+7)&~3); }
static u8*nl_head(u8*p,int t,const u32*q){ u32*h=(u32*)p; h[1]=t|2<<16; h[2]=q[2]; h[3]=q[3]; return p+16; }
static u8*nl_item(u8*p,int t,int i,u32 ip,int len,const u8*mac,int run,const u32*q){   // One message about card i (1=lo 2=eth0). t: 16/17 a card is there / gone, 20/21 an address
  u8*s=p; u32 mtu=i==1?65536:1500; const char*n=i==1?"lo":"eth0"; p=nl_head(p,t,q);
  if(t<18){ memset(p,0,16); *(u16*)(p+2)=i==1?772:1; *(u32*)(p+4)=i; *(u32*)(p+8)=i==1?0x10049:run?0x11043:0x1003; p=nl_attr(p+16,3,n,strlen(n)+1); p=nl_attr(p,4,&mtu,4); if(i==2) p=nl_attr(p,1,mac,6); }
  else { p[0]=2; p[1]=len; p[2]=0x80; p[3]=i==1?254:0; *(u32*)(p+4)=i; p=nl_attr(p+8,1,&ip,4); p=nl_attr(p,2,&ip,4); p=nl_attr(p,3,n,strlen(n)+1); } *(u32*)s=p-s; return p; }
void nl_tick(void){   // Tells whoever listens that the address came or went
  static u32 old[2]; static int was; u32 a[2]; u8 m[6]; int up=net_addr(a,m); if(up==was&&(!up||a[0]==old[0])) return; u32 q[4]={0}; for(struct ev*e=nls;e;e=e->next) if(e->sem){ if(!e->b&&!(e->b=kmalloc(1024))) continue; if(e->br==e->bl) e->br=e->bl=0; if(e->bl>600) continue; u8*p=e->b+e->bl; if(was) p=nl_item(p,21,2,old[0],old[1],m,0,q); p=nl_item(p,16,2,0,0,m,up,q); if(up) p=nl_item(p,20,2,a[0],a[1],m,1,q); e->bl=p-e->b; }
  was=up; old[0]=a[0]; old[1]=a[1]; poll_wake(); }
static void nl_ask(struct ev*e,const u32*q){   // q: the header of the request (length, type and flags, number, sender)
  u8 mac[6],*s,*p; u32 a[2]; int t=q[1]&0xffff,up=net_addr(a,mac); if(!e->b&&!(e->b=kmalloc(1024))) return; p=e->b; e->br=0; if(t!=18&&t!=22){ p=nl_head(p,2,q); *(i32*)p=t==26?0:-EOPNOTSUPP; memcpy(p+4,q,16); *(u32*)e->b=e->bl=36; return; }
  for(int i=1;i<=(up?2:1);i++) p=nl_item(p,t==18?16:20,i,i==1?0x0100007f:a[0],i==1?8:a[1],mac,1,q);
  s=p; p=nl_head(p,3,q); *(u32*)p=0; *(u32*)s=20; e->bl=p+4-e->b; poll_wake(); }
i64 nl_call(struct ev*e,int nr,u64 a1,u64 a2,u64 a3,u64 a4,u64 a5,int nb){
  struct msg m; u64 v[2]={a1,a2}; u32 q[4],at[3]={16,current->tgid,0},l=12; int fl=a3; memset(&m,0,sizeof m); if(nr==46||nr==47){ if(copy_from_user(&m,a1,sizeof m)||!m.niov||copy_from_user(v,m.iov,16)) return -EFAULT; fl=a2; }
  if(nr==44||nr==46){ if(v[1]<16||copy_from_user(q,v[0],16)) return -EINVAL; q[3]=current->tgid; nl_ask(e,q); return v[1]; }
  if(nr==45||nr==47){ while(e->br>=e->bl){ if(nb||(fl&0x40)) return -EAGAIN; if(sleep_on(&poll_chan,0)==-EINTR) return -ERESTART; } u32 n=e->bl-e->br,k=MIN(n,v[1]); if(copy_to_user(v[0],e->b+e->br,k)) return -EFAULT; at[1]=0; if(!(fl&2)) e->br=e->bl;
    if(nr==47){ if(m.name) copy_to_user(m.name,at,12); m.nlen=12; m.cl=0; m.fl=k<n?0x20:0; copy_to_user(a1+8,&m.nlen,4); copy_to_user(a1+40,&m.cl,8); copy_to_user(a1+48,&m.fl,4); } else if(a4){ copy_to_user(a4,at,12); copy_to_user(a5,&l,4); } return fl&0x20?n:k; }
  if(nr==49){ if(a2<12||copy_from_user(at,a1,12)) return -EINVAL; e->sem=at[2]!=0; return 0; } if(nr==54&&a1==270&&a2==1){ e->sem=1; return 0; }   // Listens to changes (sem)
  if(nr==51) return copy_to_user(a1,at,12)||copy_to_user(a2,&l,4)?-EFAULT:0; return nr==54||nr==42?0:-EOPNOTSUPP; }
// The older way to ask the same, with ioctl on any socket. Chromium needs the name of a card (0x8910), or it takes the card for absent and itself for offline
i64 if_ioctl(u64 c,u64 u){
  static const char*nm[]={"","lo","eth0"}; u8 r[40],mac[6]; u32 a[2]; int up=net_addr(a,mac),n=mac[0]|mac[1]|mac[2]|mac[3]|mac[4]|mac[5]?2:1,i=0;
  if(c==0x8912){ struct { int len,pad; u64 b; } l; if(copy_from_user(&l,u,16)) return -EFAULT; int k=0,m=up?2:1; if(l.b) for(i=1;i<=m&&k+40<=l.len;i++,k+=40){ memset(r,0,40); strcpy((char*)r,nm[i]); r[16]=2; *(u32*)(r+20)=i==1?0x0100007f:a[0]; if(copy_to_user(l.b+k,r,40)) return -EFAULT; } l.len=l.b?k:m*40; return copy_to_user(u,&l,4)?-EFAULT:0; }   // All that have an address
  if(copy_from_user(r,u,40)) return -EFAULT; r[15]=0; if(c==0x8910){ i=*(int*)(r+16); if(i<1||i>n) return -ENODEV; memset(r,0,16); strcpy((char*)r,nm[i]); return copy_to_user(u,r,16)?-EFAULT:0; }
  for(int k=1;k<=n;k++) if(!strcmp((char*)r,nm[k])) i=k; if(!i) return -ENODEV; u64 data=*(u64*)(r+16); u32 ip=i==1?0x0100007f:a[0],mask=i==1?255:a[1]?__builtin_bswap32(~0u<<(32-a[1])):0; memset(r+16,0,24);
  switch(c){
    case 0x8913: *(u16*)(r+16)=i==1?0x49:up?0x1043:0x1003; break;                             // Flags
    case 0x8915: case 0x8919: case 0x891b: if(i==2&&!up) return -EADDRNOTAVAIL; r[16]=2; *(u32*)(r+20)=c==0x891b?mask:c==0x8919?(i==1?0:ip|~mask):ip; break;   // Address, broadcast, mask
    case 0x8921: *(int*)(r+16)=i==1?65536:1500; break;
    case 0x8927: *(u16*)(r+16)=i==1?772:1; if(i==2) memcpy(r+18,mac,6); break;
    case 0x8933: *(int*)(r+16)=i; break;
    case 0x8946: { u32 q; u8 e[44]={0}; if(copy_from_user(&q,data,4)) return -EFAULT; if(q!=1||i==1) return -EOPNOTSUPP; *(u32*)e=1; *(u16*)(e+12)=1000; e[14]=1; e[18]=1; return copy_to_user(data,e,44)?-EFAULT:0; }   // ethtool: a cable, both ways at once
    default: return -ENOTTY; }
  return copy_to_user(u,r,40)?-EFAULT:0; }
// inotify: accepted, but changes to files are not reported yet
i64 in_new(int fl){ struct ev*e; return mk(IN,fl,&e); }
i64 in_add(struct ev*e){ return !e||e->kind!=IN?-EINVAL:(i64)++e->n; }
