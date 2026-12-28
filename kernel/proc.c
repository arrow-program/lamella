// Processes: scheduler / fork, clone / exec (ELF, #!, MZ) / wait / signals
#include "k.h"
struct task *current,*tasks; u64 ticks; int poll_chan,resched; static int next_pid=1; static struct task *reap,*init_task;
static struct task boot_task;
void switch_stack(u64*,u64); void ret_from_fork(void); void syscall_entry(void);
void cpu_msrs(int c){ wrmsr(MSR_KGS,(u64)&cpus[c]); wrmsr(0xc0000081,0x08ULL<<32); wrmsr(0xc0000082,(u64)syscall_entry); wrmsr(0xc0000084,0x47700); }   // Clears IF,DF,TF,AC,NT and so on
int fpu_n=512;
void fpu_init(void){   // Turn on AVX if the CPU has it. AVX-512 stays off: it would make every switch slower
  u32 a=1,b,c=0,d; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d)); if((c>>26&5)!=5) return; u64 r; __asm__ volatile("mov %%cr4,%0; or $0x40000,%0; mov %0,%%cr4":"=r"(r)); __asm__ volatile("xsetbv"::"a"(7),"d"(0),"c"(0));
  a=13; c=0; __asm__ volatile("cpuid":"+a"(a),"=b"(b),"+c"(c),"=d"(d)); if(b>832||b<=512){ __asm__ volatile("xsetbv"::"a"(3),"d"(0),"c"(0)); return; } fpu_n=b; }
void fpu_reset(void){ u8*f=FPU(current); memset(f,0,832); *(u16*)f=0x37f; *(u32*)(f+24)=0x1f80; fpu_load(f); }   // As a program expects it when it starts
void sched_init(void){
  fpu_init(); current=&boot_task; boot_task.state=RUN; fpu_reset();
  cpus[0].cur=current; cpu_msrs(0);
}
struct task *find_task(int pid){ for(struct task*t=tasks;t;t=t->next) if(t->pid==pid) return t; return NULL; }
static void rq_del(struct task*t); static void task_free(struct task*t){ for(struct task**p=&tasks;*p;p=&(*p)->next) if(*p==t){ *p=t->next; break; } rq_del(t); kfree((void*)t->kstack); kfree(t); }
void finish_switch(void){ if(reap&&reap!=current){ struct task*t=reap; reap=NULL; task_free(t); } }
// Run what was just woken (hot) first. After using a whole tick it is normal again, and at every tick (sched_fair) all are treated the same, so nothing else ever stops
// The list of those that can run. Someone who stopped running may still be in it, and is taken out when it is seen
static struct task*rh,*rt;
static void rq_del(struct task*t){ if(!t->rq) return; t->rq=0; if(t->rp) t->rp->rn=t->rn; else rh=t->rn; if(t->rn) t->rn->rp=t->rp; else rt=t->rp; }
static void rq_add(struct task*t){ if(t->rq) return; t->rq=1; t->rn=NULL; t->rp=rt; if(rt) rt->rn=t; else rh=t; rt=t; }
void set_run(struct task*t){ t->state=RUN; rq_add(t); }
static struct task*pick(struct task*p,int hot){ for(struct task*t=rh,*n;t;t=n){ n=t->rn; if(t->state!=RUN){ rq_del(t); continue; } if((!hot||t->hot)&&(!t->on||t==p)) return t; } return NULL; }
static void sched(int hot){
  struct task*p=current,*n,*id=cpus[cpu].idlet; resched=0; if(p->rq){ rq_del(p); rq_add(p); } n=hot||p==id?pick(p,1):NULL; if(!n) n=pick(p,0); if(!n||cpu>=nrun) n=id; if(n==p) return;
  if(p!=id) fpu_save(FPU(p)); if(n!=id) fpu_load(FPU(n)); p->on=0; n->on=n==id?0:cpu+1; n->last=cpu; current=cpus[cpu].cur=n; if(ncpu>1&&(p==id||n==id)) core_tick(n!=id);
  if(n!=id){ if(n->mm!=cpus[cpu].mm||!n->mm) mm_switch(n->mm); wrmsr(MSR_FS,n->fs); wrmsr(MSR_GS,n->gs); }   // With nothing to do, the memory stays visible: often the same program goes on
  cpus[cpu].kstack=n->kstack+(PGSZ<<KSTK); set_kstack(cpus[cpu].kstack); switch_stack(&p->rsp,n->rsp); finish_switch();
}
void sched_idle(void){ sched(1); }
void schedule(void){ sched(1); }
void sched_fair(void){ current->hot=0; sched(0); }
static void up(struct task*t){ set_run(t); t->chan=NULL; t->hot=1; resched=1; smp_kick(t); }
// Those who sleep are in a list for what they wait for, so that waking does not have to look at everybody. They go in and out by themselves
static struct { struct task*h,*t; } wq[256]; struct task*timed; static int wslot(void*c){ return (u64)c*0x9e3779b97f4a7c15ULL>>56; }
static void park(void*c){
  struct task*t=current; int w=t->wq=wslot(c); t->wn=NULL; t->wp=wq[w].t; if(t->wp) t->wp->wn=t; else wq[w].h=t; wq[w].t=t; if(t->wns){ t->tp=NULL; t->tn=timed; if(timed) timed->tp=t; timed=t; timer_arm(); }
  u64 timer=t->wns; schedule();
  if(t->wp) t->wp->wn=t->wn; else wq[w].h=t->wn; if(t->wn) t->wn->wp=t->wp; else wq[w].t=t->wp; if(timer){ if(t->tp) t->tp->tn=t->tn; else timed=t->tn; if(t->tn) t->tn->tp=t->tp; } }
static int nap(void*c,u64 dl,u64 ns){
  if(sig_pending()) return -EINTR;
  struct task*t=current; t->chan=c; t->wake=dl; t->wns=ns; t->timedout=0; t->state=SLEEP; park(c); t->chan=NULL; t->wake=t->wns=0;
  if(t->timedout) return -ETIMEDOUT;
  return sig_pending()?-EINTR:0;
}
int sleep_on(void*c,u64 dl){ return nap(c,dl,0); }        // dl: time in ticks (10ms each)
int sleep_ns(void*c,u64 ns){ return nap(c,0,ns); }        // ns: time of now_ns. Short waits wake up exactly
int wakeup_n(void*c,int n){ int k=0; for(struct task*t=wq[wslot(c)].h;t&&k<n;t=t->wn) if(t->state==SLEEP&&t->chan==c){ up(t); k++; } return k; }
void wakeup(void*c){ wakeup_n(c,1<<30); }
u64 poll_keys; int poll_sleep(u64 ns){ current->keys=poll_keys; int r=sleep_ns(&poll_chan,ns); current->keys=0; return r; }   // file_poll has put together poll_keys
void poll_wake(void){ poll_gen++; wakeup(&poll_chan); }                              // Something happened, no matter to what
void poll_poke(const void*o){ u64 k=poll_key(o); for(struct task*t=wq[wslot(&poll_chan)].h;t;t=t->wn) if(t->state==SLEEP&&t->chan==&poll_chan&&(!t->keys||(t->keys&k))) up(t); }
void poll_wake_on(const void*o){ poll_gen++; poll_poke(o); }                         // Something happened to o

// ---- Signals ----
static int dfl_ignore(int s){ return s==SIGCHLD||s==SIGURG||s==SIGWINCH||s==SIGCONT; }
static int is_stop(int s){ return s==SIGSTOP||s==SIGTSTP||s==SIGTTIN||s==SIGTTOU; }
int sig_pending(void){ return current->killed||(current->pending&~current->blocked); }
void send_sig(struct task*t,int s){
  if(!s||t->state==ZOMBIE||(t==init_task&&(s==SIGKILL||s==SIGSTOP))) return;   // Without init nothing works, so it cannot be killed
  if(s==SIGCONT||s==SIGKILL){ for(struct task*q=tasks;q;q=q->next) if(q->tgid==t->tgid&&q->state==STOPPED){ set_run(q); q->stopsig=0; smp_kick(q); } }
  u64 h=t->sig->a[s].handler; if(s!=SIGKILL&&s!=SIGSTOP){ if((h==1||(h==0&&dfl_ignore(s)))&&!(t->blocked&SIGBIT(s))) return; if(t==init_task&&h==0) return; }
  t->pending|=SIGBIT(s); if(t->state==SLEEP&&(s==SIGKILL||!(t->blocked&SIGBIT(s)))) up(t); else if(t->on&&t!=current) smp_kick(t);
}
void send_proc(struct task*l,int s){ // To a thread of the group that can take it
  for(struct task*t=tasks;t;t=t->next) if(t->tgid==l->tgid&&t->state!=ZOMBIE&&!(t->blocked&SIGBIT(s))){ send_sig(t,s); return; }
  for(struct task*t=tasks;t;t=t->next) if(t->tgid==l->tgid&&t->state!=ZOMBIE){ send_sig(t,s); return; }
}
int kill_group(int pg_,int s){ int n=0; for(struct task*t=tasks;t;t=t->next) if(t->leader==t&&t->pgid==pg_&&t->state!=ZOMBIE){ if(s) send_proc(t,s); n++; } return n?0:-ESRCH; }
int can_signal(struct task*t){ struct task*c=current; return !c->euid||c->euid==t->suid||c->euid==t->uid||c->uid==t->suid||c->uid==t->uid; }
i64 do_kill(int pid,int s){
  if(s<0||s>64) return -EINVAL; if(pid<=0){ int g=pid<-1?-pid:current->pgid,n=0,k=0; for(struct task*t=tasks;t;t=t->next) if(t->leader==t&&t->state!=ZOMBIE&&(pid==-1?t->pid>1&&t->tgid!=current->tgid:t->pgid==g)){ n++; if(!can_signal(t)) continue; k++; if(s) send_proc(t,s); } return k||pid==-1?0:n?-EPERM:-ESRCH; }
  struct task*t=find_task(pid); if(!t) return -ESRCH; if(!can_signal(t)) return -EPERM; if(s) send_proc(t,s); return 0;
}
void force_sig(int s){ current->blocked&=~SIGBIT(s); if(current->sig->a[s].handler==1) current->sig->a[s].handler=0; current->pending|=SIGBIT(s); if(current==init_task&&!current->sig->a[s].handler) panic("init received signal %d",s); }
static u64 fault_addr; void set_fault_addr(u64 a){ fault_addr=a; }

struct sigframe { u64 ret; struct { u64 flags,link,sp; u32 sf,p; u64 ssz; u64 g[23]; u64 fp; u64 rsv[8]; u64 mask; } uc; u8 info[128]; };
static int push_frame(struct regs*r,int s){
  struct sigact*a=&current->sig->a[s]; struct sigframe*f=kmalloc(sizeof*f); if(!f) return -1; u64 sp=r->rsp-128;
  if((a->flags&0x08000000)&&current->alt_size&&!(r->rsp>current->alt_sp&&r->rsp<=current->alt_sp+current->alt_size)) sp=current->alt_sp+current->alt_size;
  u64 fp=(sp-fpu_n-8)&~63ULL; fpu_save(FPU(current)); if(copy_to_user(fp,FPU(current),fpu_n)) goto bad;
  if(fpu_n>512){ struct { u32 m,ext; u64 feat; u32 n,p[7]; } w={0x46505853,fpu_n+4,7,fpu_n,{0}}; u32 end=0x46505845; if(copy_to_user(fp+464,&w,48)||copy_to_user(fp+fpu_n,&end,4)) goto bad; f->uc.flags=1; }   // Same marks as in Linux
  sp=((fp-sizeof*f)&~15ULL)-8;
  f->ret=a->restorer; f->uc.sp=current->alt_sp; f->uc.sf=current->alt_size?0:2; f->uc.ssz=current->alt_size;
  u64 g[23]={r->r8,r->r9,r->r10,r->r11,r->r12,r->r13,r->r14,r->r15,r->rdi,r->rsi,r->rbp,r->rbx,r->rdx,r->rax,r->rcx,r->rsp,r->rip,r->rflags,r->cs|((u64)r->ss<<48),r->err,r->vec,0,fault_addr};
  memcpy(f->uc.g,g,sizeof g); f->uc.fp=fp; f->uc.mask=current->has_saved?current->saved_mask:current->blocked; current->has_saved=0;
  *(int*)f->info=s; if(s==SIGSEGV||s==SIGBUS||s==SIGFPE||s==SIGILL){ *(int*)(f->info+8)=1; *(u64*)(f->info+16)=s==SIGSEGV||s==SIGBUS?fault_addr:r->rip; }
  if(copy_to_user(sp,f,sizeof*f)) goto bad;
  r->rdi=s; r->rsi=sp+__builtin_offsetof(struct sigframe,info); r->rdx=sp+8; r->rax=0; r->rsp=sp; r->rip=a->handler; r->rflags&=~0x500ULL;
  current->blocked|=a->mask|((a->flags&0x40000000)?0:SIGBIT(s)); current->blocked&=~(SIGBIT(SIGKILL)|SIGBIT(SIGSTOP));
  if(a->flags&0x80000000) a->handler=0;
  kfree(f); return 0;
bad: kfree(f); return -1;
}
i64 sig_return(struct regs*r){
  struct sigframe*f=kmalloc(sizeof*f); if(!f||copy_from_user(f,r->rsp-8,sizeof*f)){ kfree(f); do_exit_group(SIGSEGV); } u64*g=f->uc.g;
  r->r8=g[0]; r->r9=g[1]; r->r10=g[2]; r->r11=g[3]; r->r12=g[4]; r->r13=g[5]; r->r14=g[6]; r->r15=g[7]; r->rdi=g[8]; r->rsi=g[9]; r->rbp=g[10]; r->rbx=g[11]; r->rdx=g[12]; r->rax=g[13]; r->rcx=g[14]; r->rsp=g[15]; r->rip=g[16];
  r->rflags=(g[17]&0xcd5)|0x202; r->cs=0x23; r->ss=0x1b; if(r->rip>=UTOP) r->rip=0;
  current->blocked=f->uc.mask&~(SIGBIT(SIGKILL)|SIGBIT(SIGSTOP));
  u8*x=FPU(current); if(f->uc.fp){ if(copy_from_user(x,f->uc.fp,512)) memset(x,0,832),*(u16*)x=0x37f,*(u32*)(x+24)=0x1f80; u64 have=*(u32*)(x+464)==0x46505853&&fpu_n>512&&!copy_from_user(x+512,f->uc.fp+512,fpu_n-512)?*(u64*)(x+512)&7:3; memset(x+512,0,64); *(u64*)(x+512)=have; *(u32*)(x+24)&=0xffff; fpu_load(x); }   // Nothing the program put there may make the kernel stop
  kfree(f); return r->rax;
}
static void notify_parent(struct task*t){ if(t->parent){ send_proc(t->parent,SIGCHLD); wakeup(t->parent); } }
void sig_deliver(struct regs*r,int sc){
  struct task*t=current; int restart= sc&&(i64)r->rax==-ERESTART;
  for(;;){
    if(t->killed) do_exit(t->group_code);
    u64 p=t->pending&~t->blocked; if(!p) break; int s=__builtin_ctzll(p)+1; t->pending&=~SIGBIT(s); u64 h=t->sig->a[s].handler;
    if(s==SIGKILL) do_exit_group(s);
    if(h==1||(h==0&&dfl_ignore(s))) continue;
    if(h==0){
      if(is_stop(s)){ t->stopsig=s; t->stop_reported=0; t->state=STOPPED; for(struct task*q=tasks;q;q=q->next) if(q!=t&&q->tgid==t->tgid&&q->state!=ZOMBIE){ q->state=STOPPED; q->stopsig=s; if(q->on) smp_kick(q); } t->leader->stopsig=s; t->leader->stop_reported=0; notify_parent(t->leader); schedule(); continue; }
      do_exit_group(s);
    }
    if(restart){ if(t->sig->a[s].flags&0x10000000){ r->rax=r->err; r->rip-=2; } else r->rax=-EINTR; restart=0; }
    if(push_frame(r,s)) do_exit_group(SIGSEGV);
    return;
  }
  if(restart){ r->rax=r->err; r->rip-=2; }
  if(t->has_saved){ t->blocked=t->saved_mask; t->has_saved=0; }
}

// ---- Exit and wait ----
static void files_put(struct files*f){ if(--f->refs) return; for(int i=0;i<f->n;i++) if(f->fd[i]){ struct file*x=f->fd[i]; f->fd[i]=NULL; file_put(x); } iput(f->cwd); kfree(f->fd); kfree(f); }
i64 do_futex(u64 u,int op,u32 v,u64 ts,u32 v3); 
static void vfork_done(struct task*t){ if(t->vforked){ t->vforked=0; wakeup(&t->vforked); } }
void do_exit(int code){
  struct task*t=current,*l=t->leader; if(t==init_task) panic("init exited (status %x)",code);
  if(t->clear_tid&&t->mm){ int z=0; copy_to_user(t->clear_tid,&z,4); do_futex(t->clear_tid,1,1<<30,0,0); }
  files_put(t->files); t->files=NULL; struct mm*m=t->mm; t->mm=NULL; mm_switch(NULL); mm_put(m); shm_sweep(); vfork_done(t);
  if(!l->in_group_exit) l->code=code; if(t!=l){ l->utime+=t->utime; l->stime+=t->stime; }
  if(!--t->sig->refs) kfree(t->sig); static struct sighand nosig; t->sig=&nosig; t->state=ZOMBIE; l->live--;
  if(!l->live){
    for(struct task*c=tasks;c;c=c->next) if(c->leader==c&&c->parent&&c->parent->tgid==l->tgid){ c->parent=init_task; if(c->state==ZOMBIE&&!c->live) notify_parent(c); }
    if(l->parent->sig->a[SIGCHLD].handler==1){ l->parent=init_task; } notify_parent(l);
  }
  if(t!=l){ reap=t; } schedule(); panic("zombie scheduled"); for(;;);
}
void do_exit_group(int code){
  struct task*l=current->leader; if(!l->in_group_exit){ l->in_group_exit=1; l->code=code; }
  for(struct task*t=tasks;t;t=t->next) if(t!=current&&t->tgid==l->tgid&&t->state!=ZOMBIE){ t->killed=1; t->group_code=code; set_run(t); t->chan=NULL; smp_kick(t); }
  do_exit(code);
}
i64 do_wait(int pid,u64 us,int opt,u64 ru){
  for(int intr=0;;){
    int have=0;
    for(struct task*c=tasks;c;c=c->next){
      if(c->leader!=c||!c->parent||c->parent->tgid!=current->tgid||c==current) continue;
      if(pid>0&&c->pid!=pid) continue; if(pid==0&&c->pgid!=current->pgid) continue; if(pid<-1&&c->pgid!=-pid) continue;
      have=1; int st;
      if(c->state==ZOMBIE&&!c->live){
        st=c->code; if(us&&copy_to_user(us,&st,4)) return -EFAULT; if(ru){ u64 z[18]={c->utime/HZ,c->utime%HZ*10000,c->stime/HZ,c->stime%HZ*10000}; copy_to_user(ru,z,sizeof z); }
        int p=c->pid; current->leader->cutime+=c->utime+c->stime+c->cutime; task_free(c); return p;
      }
      if((opt&2)&&c->state==STOPPED&&c->stopsig&&!c->stop_reported){ c->stop_reported=1; st=c->stopsig<<8|0x7f; if(us&&copy_to_user(us,&st,4)) return -EFAULT; return c->pid; }
    }
    if(!have) return -ECHILD; if(opt&1) return 0; if(intr) return -ERESTART;
    intr=sleep_on(current->leader,0)==-EINTR;
  }
}

// ---- fork / clone ----
i64 do_clone(struct regs*r,u64 fl,u64 stack,u64 ptid,u64 ctid,u64 tls){
  struct task*p=current,*t=kmalloc(sizeof*t); if(!t) return -ENOMEM; void*k=kbig(PGSZ<<KSTK); if(!k){ kfree(t); return -EAGAIN; }
  fpu_save(FPU(p)); *t=*p; memcpy(FPU(t),FPU(p),fpu_n);
  t->next=NULL; t->kstack=(u64)k; t->pid=next_pid++; t->pending=0; t->chan=NULL; t->alarm=0; t->utime=t->stime=t->cutime=0; t->start=ticks; t->killed=0; t->in_group_exit=0; t->clear_tid=0; t->has_saved=0; t->vforked=0; t->stopsig=0; t->on=0; t->rq=0; t->keys=0; t->wns=0;
  if(fl&0x100){ t->mm=p->mm; t->mm->refs++; } else { t->mm=mm_fork(p->mm); if(!t->mm){ kfree(k); kfree(t); return -ENOMEM; } }
  if(fl&0x400){ t->files->refs++; } else { struct files*f=files_new(p->files); if(!f){ mm_put(t->mm); kfree(k); kfree(t); return -ENOMEM; } t->files=f; }
  if(fl&0x800) t->sig->refs++; else { struct sighand*s=kmalloc(sizeof*s); if(!s){ files_put(t->files); mm_put(t->mm); kfree(k); kfree(t); return -ENOMEM; } *s=*p->sig; s->refs=1; t->sig=s; }
  if(fl&0x10000){ t->tgid=p->tgid; t->leader=p->leader; t->leader->live++; t->live=0; } else { t->tgid=t->pid; t->leader=t; t->parent=p->leader; t->live=1; }
  if(!(fl&0x100)||(fl&0x4000)){} else t->alt_size=0;
  if(fl&0x80000) t->fs=tls; if(fl&0x100000) copy_to_user(ptid,&t->pid,4); if(fl&0x200000) t->clear_tid=ctid;
  if(fl&0x1000000){ if(fl&0x100) copy_to_user(ctid,&t->pid,4); else { mm_switch(t->mm); struct mm*o=current->mm; current->mm=t->mm; copy_to_user(ctid,&t->pid,4); current->mm=o; mm_switch(o); } }
  struct regs*c=(void*)(t->kstack+(PGSZ<<KSTK)-sizeof*c); *c=*r; c->rax=0; if(stack) c->rsp=stack;
  u64*sp=(u64*)c; *--sp=(u64)ret_from_fork; sp-=8; t->rsp=(u64)sp;
  int pid=t->pid; struct task**e=&tasks; while(*e) e=&(*e)->next; *e=t; set_run(t); if(!(fl&0x4000)) smp_kick(t);   // With vfork the parent waits anyway, so the child takes over its core
  if(fl&0x4000){ t->vforked=1; while(find_task(pid)==t&&t->vforked){ current->state=SLEEP; current->chan=&t->vforked; park(&t->vforked); } }
  return pid;
}

// ---- exec ----
struct ehdr { u8 id[16]; u16 type,mach; u32 ver; u64 entry,phoff,shoff; u32 flags; u16 ehsize,phentsize,phnum,x[3]; };
struct phdr { u32 type,flags; u64 off,va,pa,filesz,memsz,align; };
#define ARGMAX (128*1024)
struct args { char*b; int n,argc,envc; };

static int arg_user(struct args*a,u64 v,int*cnt){ for(;v;v+=8){ u64 p; if(copy_from_user(&p,v,8)) return -EFAULT; if(!p) break; i64 l=str_from_user(a->b+a->n,p,ARGMAX-a->n); if(l<0) return l==-ENAMETOOLONG?-E2BIG:l; a->n+=l+1; ++*cnt; } return 0; }
static int arg_prepend(struct args*a,const char*s){ int l=strlen(s)+1; if(a->n+l>ARGMAX) return -E2BIG; memmove(a->b+l,a->b,a->n); memcpy(a->b,s,l); a->n+=l; a->argc++; return 0; }
static int arg_shift(struct args*a){ if(!a->argc) return 0; int l=strlen(a->b)+1; memmove(a->b,a->b+l,a->n-l); a->n-=l; a->argc--; return 0; }
static i64 load_elf(struct mm*m,struct inode*i,struct ehdr*h,u64 want,u64*phva,u64*endp,char*interp){
  if(memcmp(h->id,"\177ELF\2\1",6)||h->mach!=62||h->phentsize!=56||h->phnum>64||(h->type!=2&&h->type!=3)) return -ENOEXEC;
  struct phdr ph[64]; if(inode_read(i,ph,h->phoff,h->phnum*56)!=h->phnum*56) return -ENOEXEC; u64 lo=~0ULL,hi=0;
  for(int k=0;k<h->phnum;k++) if(ph[k].type==1){ if(ph[k].va+ph[k].memsz<ph[k].va||ph[k].va+ph[k].memsz>UTOP) return -ENOEXEC; lo=MIN(lo,PGDN(ph[k].va)); hi=MAX(hi,PGUP(ph[k].va+ph[k].memsz)); }
  if(!hi) return -ENOEXEC; u64 bias=0;
  if(h->type==3){ i64 b=mm_map(m,want,hi-lo,0,MAP_PRIVATE,NULL,0,0); if(b<0) return b; bias=b-lo; }
  for(int k=0;k<h->phnum;k++){
    if(ph[k].type==3&&interp&&ph[k].filesz<256){ inode_read(i,interp,ph[k].off,ph[k].filesz); interp[ph[k].filesz]=0; }
    if(ph[k].type!=1||!ph[k].memsz) continue; if((ph[k].va-ph[k].off)&4095) return -ENOEXEC;
    u64 s=PGDN(ph[k].va)+bias,o=ph[k].va&4095; int pr=((ph[k].flags&4)?1:0)|((ph[k].flags&2)?2:0)|((ph[k].flags&1)?4:0);
    i64 e=mm_map(m,s,o+ph[k].memsz,pr,MAP_PRIVATE|MAP_FIXED,i,ph[k].off-o,ph[k].va+bias+ph[k].filesz); if(e<0) return e;
    if(ph[k].off<=h->phoff&&h->phoff<ph[k].off+ph[k].filesz&&phva) *phva=h->phoff-ph[k].off+ph[k].va+bias;
  }
  if(endp) *endp=hi+bias; return bias;
}
i64 do_execve(struct regs*r,const char*upath,u64 uav,u64 uev){
  struct args a={kbig(ARGMAX),0,0,0}; char path[512],interp[256]; struct inode*i=NULL,*li=NULL; struct mm*m=NULL; int e; if(!a.b) return -ENOMEM; if(strlen(upath)>=512){ e=-ENAMETOOLONG; goto fail; } strcpy(path,upath);
  if((e=arg_user(&a,uav,&a.argc))||(e=arg_user(&a,uev,&a.envc))) goto fail; if(!a.argc) arg_prepend(&a,path);
  struct ehdr h; int depth=0;
again:
  if((e=namei(current->files->cwd,path,1,&i))) goto fail;
  memset(&h,0,sizeof h); if(i->type==T_REG) inode_read(i,&h,0,sizeof h);
  int mz=h.id[0]=='M'&&h.id[1]=='Z';        // Windows has no execute bit, so MZ files are not checked
  if(i->type!=T_REG||perm(i,mz?4:1)){ e=-EACCES; goto fail; }
  if(h.id[0]=='#'&&h.id[1]=='!'){
    char l[256]={0},*p=l+2,*x,*arg=NULL; if(++depth>4){ e=-ELOOP; goto fail; } inode_read(i,l,0,255); while(*p==' ') p++; x=p; while(*p&&*p!='\n'&&*p!=' ') p++;
    if(*p==' '){ *p++=0; while(*p==' ') p++; if(*p&&*p!='\n') arg=p; while(*p&&*p!='\n') p++; } *p=0;
    if(!strcmp(x,"/bin/sh")&&!strncmp(path,"/usr/",5)){ struct inode*d; if(!namei(root,"/usr/bin/dash",1,&d)){ iput(d); x="/usr/bin/dash"; } }   // Scripts of Debian are written for the original sh
    arg_shift(&a); if((e=arg_prepend(&a,path))||(arg&&(e=arg_prepend(&a,arg)))||(e=arg_prepend(&a,x))) goto fail; strcpy(path,x); iput(i); i=NULL; goto again;
  }
  if(mz){           // Windows programs are passed to the compatibility layer
    if(++depth>4){ e=-ENOEXEC; goto fail; } arg_shift(&a); if((e=arg_prepend(&a,path))||(e=arg_prepend(&a,"winrun"))) goto fail; strcpy(path,"/bin/winrun"); iput(i); i=NULL; goto again;
  }
  m=mm_new(); if(!m){ e=-ENOMEM; goto fail; } u64 phva=0,end=0; interp[0]=0; i64 bias=load_elf(m,i,&h,0x555555554000ULL,&phva,&end,interp); if(bias<0){ e=bias; goto fail; }
  u64 entry=h.entry+bias,start=entry,ibase=0;
  if(interp[0]){ struct ehdr lh; memset(&lh,0,sizeof lh); if((e=namei(root,interp,1,&li))) goto fail; inode_read(li,&lh,0,sizeof lh); i64 b=load_elf(m,li,&lh,0x7f0000000000ULL,NULL,NULL,NULL); if(b<0){ e=b; goto fail; } ibase=b; start=lh.entry+b; }
  m->brk0=m->brk=end; u64 top=UTOP-0x1000; i64 q=mm_map(m,top-0x800000,0x800000,PROT_R|PROT_W,MAP_PRIVATE|MAP_FIXED,NULL,0,0); if(q<0){ e=q; goto fail; }
  // No way back from here: stop the other threads and move to a new address space
  for(struct task*t=tasks;t;t=t->next) if(t!=current&&t->tgid==current->tgid&&t->state!=ZOMBIE){ t->killed=1; set_run(t); t->chan=NULL; smp_kick(t); }
  while(current->leader==current&&current->live>1){ set_run(current); sched_fair(); krelax(); }
  struct mm*old=current->mm; current->mm=m; mm_switch(m); if(old) mm_put(old); m=NULL; vfork_done(current); current->clear_tid=0;
  if(current->files->refs>1){ struct files*n=files_new(current->files); if(!n) do_exit_group(SIGKILL); files_put(current->files); current->files=n; }   // A setuid program must not share its open files with whoever started it
  if(!current->nnp&&(i->mode&04000)) current->euid=i->uid; if(!current->nnp&&(i->mode&02010)==02010) current->egid=i->gid; current->suid=current->fsuid=current->euid; current->sgid=current->fsgid=current->egid;   // setuid programs. 23 (AT_SECURE) tells the loader to distrust the environment
  u64 sp=top-a.n; sp&=~15ULL; u64 str=sp; e=copy_to_user(str,a.b,a.n); u64 rn[2]={rdtsc()*0x9E3779B97F4A7C15ULL,rdtsc()^0x5DEECE66DULL}; sp-=16; u64 rp=sp; e|=copy_to_user(rp,rn,16); sp-=512; e|=copy_to_user(sp,path,strlen(path)+1); u64 fn=sp; sp-=16; u64 plat=sp; e|=copy_to_user(plat,"x86_64",7);
  u64 av[]={3,phva,4,56,5,h.phnum,6,4096,7,ibase,8,0,9,entry,11,current->uid,12,current->euid,13,current->gid,14,current->egid,16,0x078bfbff,17,100,23,current->uid!=current->euid||current->gid!=current->egid,25,rp,31,fn,15,plat,0,0};
  int words=1+a.argc+1+a.envc+1+sizeof av/8; sp-=words*8; sp&=~15ULL; u64 w=sp,v=a.argc; e|=copy_to_user(w,&v,8); w+=8; char*s=a.b;
  for(int k=0;k<a.argc+a.envc;k++){ if(k==a.argc){ v=0; e|=copy_to_user(w,&v,8); w+=8; } v=str+(s-a.b); e|=copy_to_user(w,&v,8); w+=8; s+=strlen(s)+1; }
  if(!a.envc){ v=0; e|=copy_to_user(w,&v,8); w+=8; } v=0; e|=copy_to_user(w,&v,8); w+=8; e|=copy_to_user(w,av,sizeof av);
  if(e) do_exit_group(SIGSEGV);
  if(!strcmp(path,"/proc/self/exe")) strcpy(path,current->exe); else if(*path=='/') strcpy(current->exe,path);
  else { char t[512]; int n=inode_path(current->files->cwd,t,256); if(n<=0) n=1; char*q=path; while(q[0]=='.'&&q[1]=='/') q+=2; if(n>2) t[n-1]='/',t[n]=0; ksnprintf(current->exe,sizeof current->exe,"%s%s",t,q); } char*bn=path; for(char*c=path;*c;c++) if(*c=='/') bn=c+1; if(!strcmp(bn,"winrun")&&a.argc>1){ char*c=a.b+strlen(a.b)+1; bn=c; for(;*c;c++) if(*c=='/') bn=c+1; } ksnprintf(current->name,16,"%s",bn);
  int al=0; s=a.b; for(int k=0;k<a.argc;k++) al+=strlen(a.b+al)+1; current->cmdlen=MIN(al,255); memcpy(current->cmd,a.b,current->cmdlen); current->cmd[255]=0;
  for(int k=0;k<current->files->n;k++) if(current->files->fd[k]&&current->files->cloexec[k]){ struct file*f=current->files->fd[k]; current->files->fd[k]=NULL; current->files->cloexec[k]=0; file_put(f); }
  if(current->sig->refs>1){ struct sighand*n=NULL; for(int k=0;k<8&&!(n=kmalloc(sizeof*n));k++) mm_swap(1); if(!n) panic("exec: out of memory"); *n=*current->sig; n->refs=1; current->sig->refs--; current->sig=n; }
  for(int k=1;k<65;k++) if(current->sig->a[k].handler!=1) memset(&current->sig->a[k],0,sizeof(struct sigact)); current->alt_size=0; current->fs=current->gs=0; wrmsr(MSR_FS,0); wrmsr(MSR_GS,0);
  fpu_reset();
  memset(r,0,sizeof*r); r->rip=start; r->cs=0x23; r->ss=0x1b; r->rflags=0x202; r->rsp=sp; kfree(a.b); iput(i); iput(li); return 0;
fail: kfree(a.b); iput(i); iput(li); mm_put(m); return e;
}
void start_init(void){
  struct task*t=kmalloc(sizeof*t); u64 k=alloc_pages(KSTK); t->kstack=(u64)P2V(k); t->pid=t->tgid=t->pgid=t->sid=next_pid++; t->leader=t; t->live=1; set_run(t); t->start=ticks; init_task=t; tasks=t; t->on=1;
  t->files=files_new(NULL); t->sig=kmalloc(sizeof*t->sig); t->sig->refs=1; current=cpus[0].cur=t; cpus[0].kstack=t->kstack+(PGSZ<<KSTK); set_kstack(cpus[0].kstack);
  for(int i=0;i<3;i++) if(sys_open(root,"/dev/console",2,0)!=i) panic("no console");
  struct regs*r=(void*)(cpus[0].kstack-sizeof*r); int e=do_execve(r,"/bin/init",0,0); if(e) panic("cannot start /bin/init: error %d",-e);
  u64*sp=(u64*)r; *--sp=(u64)ret_from_fork; sp-=8; static u64 junk; __asm__ volatile("cli"); boot_irq=0; outb(0x21,0xe8); switch_stack(&junk,(u64)sp);
}
