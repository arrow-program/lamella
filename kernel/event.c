// Tools for waiting: epoll, eventfd, timerfd, memfd
#include "k.h"
u32 poll_gen; u64 poll_next;   // poll_gen: goes up whenever something happens  poll_next: time of the earliest timerfd among those checked (0=none)
enum { EP=1, EV, TM, ET=1u<<31, ONESHOT=1<<30, NB=04000, CX=02000000 };
struct item { struct item*next; int fd; struct file*f; u32 want,last,gen; u64 data; };
struct ev { struct ev*next; int kind,sem,clk; u64 n,at,every; struct item*it; };
static struct ev*eps; static int depth;
static i64 mk(int kind,int fl,struct ev**o){ struct ev*e=kmalloc(sizeof*e); struct file*f=file_new(); struct inode*i=inode_new(T_CHR,0600); if(!e||!f||!i){ kfree(e); kfree(f); iput(i); return -ENOMEM; } e->kind=kind; i->dev=DEV_EVENT; f->ino=i; f->ev=e; f->flags=2|(fl&NB); if(kind==EP){ e->next=eps; eps=e; } int fd=fd_alloc(f,!!(fl&CX)); if(fd<0){ file_put(f); return fd; } *o=e; return fd; }
void ev_close(struct ev*e){ for(struct ev**p=&eps;*p;p=&(*p)->next) if(*p==e){ *p=e->next; break; } while(e->it){ struct item*x=e->it; e->it=x->next; x->f->watched--; kfree(x); } kfree(e); }
void ev_forget(struct file*f){ for(struct ev*e=eps;e;e=e->next) for(struct item**p=&e->it;*p;) if((*p)->f==f){ struct item*x=*p; *p=x->next; kfree(x); } else p=&(*p)->next; }   // Stop watching a file that was closed
i64 ev_fd(u32 n,int fl){ struct ev*e; i64 r=mk(EV,fl,&e); if(r>=0){ e->n=n; e->sem=fl&1; } return r; }
i64 ev_mem(int fl){ struct file*f=file_new(); struct inode*i=inode_new(T_REG,0777); if(!f||!i){ kfree(f); iput(i); return -ENOMEM; } i->vol=1; i->nlink=0; f->ino=i; f->flags=2; int fd=fd_alloc(f,fl&1); if(fd<0) file_put(f); return fd; }
static u64 rings(struct ev*e){ u64 t=now_ns(),k=0; if(e->at&&t>=e->at){ k=1; if(e->every){ k+=(t-e->at)/e->every; e->at+=k*e->every; } else e->at=0; e->n+=k; } return e->n; }
int ev_poll(struct ev*e){
  if(e->kind==EV) return (e->n?1:0)|(e->n<~0ULL-1?4:0); if(e->kind==TM){ if(rings(e)) return 1; if(e->at&&(!poll_next||e->at<poll_next)) poll_next=e->at; return 0; }
  if(depth>4) return 0; depth++; int r=0; for(struct item*x=e->it;x&&!r;x=x->next){ u32 g=x->want?file_poll(x->f)&(x->want|0x18):0; if(g&&(!(x->want&ET)||(g&~x->last)||x->gen!=poll_gen)) r=1; } depth--; return r; }
i64 ev_read(struct ev*e,u64 u,u64 n,int nb){ if(e->kind==EP) return -EINVAL; if(n<8) return -EINVAL; for(;;){ if(e->kind==TM) rings(e); if(e->n) break; if(nb) return -EAGAIN; if(sleep_ns(e->kind==EV?(void*)e:&poll_chan,e->kind==TM?e->at:0)==-EINTR) return -ERESTART; } u64 v=e->sem?1:e->n; e->n-=v; if(copy_to_user(u,&v,8)) return -EFAULT; if(e->kind==EV){ wakeup(e); poll_wake(); } return 8; }
i64 ev_write(struct ev*e,u64 u,u64 n,int nb){ u64 v; if(e->kind!=EV||n<8) return -EINVAL; if(copy_from_user(&v,u,8)) return -EFAULT; if(v==~0ULL) return -EINVAL; while(e->n>~0ULL-1-v){ if(nb) return -EAGAIN; if(sleep_on(e,0)==-EINTR) return -ERESTART; } e->n+=v; if(v){ wakeup(e); poll_wake(); } return 8; }
i64 tm_new(int clk,int fl){ struct ev*e; if(clk!=0&&clk!=1&&clk!=7&&clk!=8&&clk!=9) return -EINVAL; i64 r=mk(TM,fl,&e); if(r>=0) e->clk=clk==0||clk==8; return r; }
static int tm_out(struct ev*e,u64 u){ u64 t=e->at?MAX((i64)(e->at-now_ns()),1):0,v[4]={e->every/1000000000,e->every%1000000000,t/1000000000,t%1000000000}; return copy_to_user(u,v,32); }
i64 tm_set(struct ev*e,int fl,u64 u,u64 old){ u64 v[4]; if(!e||e->kind!=TM) return -EINVAL; if(copy_from_user(v,u,32)) return -EFAULT; if(v[1]>=1000000000||v[3]>=1000000000) return -EINVAL; rings(e); if(old&&tm_out(e,old)) return -EFAULT; u64 t=v[2]*1000000000+v[3]; e->n=0; e->every=v[0]*1000000000+v[1]; if(t){ if(!(fl&1)) t+=now_ns(); else if(e->clk){ t-=wall_ns()-now_ns(); if((i64)t<=0) t=1; } } e->at=t; wakeup(&poll_chan); return 0; }
i64 tm_get(struct ev*e,u64 u){ if(!e||e->kind!=TM) return -EINVAL; rings(e); return tm_out(e,u)?-EFAULT:0; }
i64 ep_new(int fl){ struct ev*e; return mk(EP,fl&CX,&e); }
i64 ep_ctl(struct ev*e,int op,int fd,u64 u){
  struct { u32 ev; u64 data; } __attribute__((packed)) v={0,0}; if(!e||e->kind!=EP) return -EINVAL; struct file*f=(u32)fd<NFD?current->files->fd[fd]:NULL; if(!f) return -EBADF; if(f->ev==e) return -EINVAL; if(op!=2&&copy_from_user(&v,u,12)) return -EFAULT; if(f->ino&&(f->ino->type==T_REG||f->ino->type==T_DIR)&&!f->pipe) return -EPERM;
  struct item**p=&e->it; while(*p&&!((*p)->fd==fd&&(*p)->f==f)) p=&(*p)->next; struct item*x=*p; if(op==1){ if(x) return -EEXIST; if(!(x=kmalloc(sizeof*x))) return -ENOMEM; x->fd=fd; x->f=f; f->watched++; x->next=NULL; *p=x; } else if(!x) return -ENOENT; else if(op==2){ *p=x->next; f->watched--; kfree(x); return 0; } else if(op!=3) return -EINVAL; x->want=v.ev; x->data=v.data; x->last=0; x->gen=poll_gen-1; wakeup(&poll_chan); return 0; }
i64 ep_wait(struct ev*e,u64 u,int max,i64 ns){
  if(!e||e->kind!=EP||max<=0) return -EINVAL; u64 dl=ns>0?now_ns()+ns:0; for(;;){ int c=0; poll_next=0; struct item*end=NULL; for(struct item*x=e->it;x&&c<max;x=x->next){ if(!(x->want&~(ET|ONESHOT))&&!x->want) continue; u32 g=file_poll(x->f)&((x->want&0xffff)|0x18); if((x->want&0x40)&&(g&1)) g|=0x40; if((x->want&0x100)&&(g&4)) g|=0x100; if((x->want&0x2000)&&(g&16)) g|=0x2000;
      int go=g&&(!(x->want&ET)||(g&~x->last)||x->gen!=poll_gen); x->last=g; if(!go) continue; x->gen=poll_gen; struct { u32 ev; u64 data; } __attribute__((packed)) v={g,x->data}; if(copy_to_user(u+c*12,&v,12)) return c?c:-EFAULT; if(x->want&ONESHOT) x->want=0; c++; end=x; }
    if(c==max&&end&&end->next){ struct item*t=end->next,*l=t; end->next=NULL; while(l->next) l=l->next; l->next=e->it; e->it=t; }   // The rest is looked at first next time
    if(c||ns==0||(dl&&now_ns()>=dl)) return c; u64 w=poll_next&&(!dl||poll_next<dl)?poll_next:dl; if(sleep_ns(&poll_chan,w)==-EINTR) return -EINTR; } }
