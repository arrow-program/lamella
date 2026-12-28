// Exceptions, interrupts, timer, clock, start
#include "k.h"
extern struct regs*fault; extern u64 isr_table[VECS]; extern char copy_user_insn[],copy_user_fail[]; i64 syscall(struct regs*);
static u64 gdts[MAXCPU][7]; static const u64 gdt0[7]={0,0x00af9a000000ffffULL,0x00cf92000000ffffULL,0x00cff2000000ffffULL,0x00affa000000ffffULL,0,0};
static struct { u16 lo,sel; u8 ist,type; u16 mid; u32 hi,z; } __attribute__((packed)) idt[256];
static struct { u32 r; u64 rsp[3],r1,ist[7],r2; u16 r3,iomap; } __attribute__((packed)) tss[MAXCPU];
static u8 dfstack[4096] __attribute__((aligned(16)));                                     // For all cores: after this nothing goes on anyway
#define INCOPY(r) ((r)->rip>=(u64)copy_user_insn&&(r)->rip<(u64)copy_user_fail)
struct dtr { u16 l; u64 b; } __attribute__((packed));
void set_kstack(u64 s){ tss[cpu].rsp[0]=s; }
// The interrupt controller inside the CPU. Used to let the old one (PIC) through after UEFI, and as the timer on PCs where the PIT has been turned off
static int x2,lap; void cpu_msrs(int c); static u32 lhz; static volatile u32*const LA=(void*)P2V(0xfee00000);   // lhz: speed of its timer, 0 = the PIT is used
static u32 lr(int o){ return x2?(u32)rdmsr(0x800+(o>>4)):LA[o/4]; } static void lw(int o,u32 v){ if(x2) wrmsr(0x800+(o>>4),v); else LA[o/4]=v; }
static u32 pit_now(void){ outb(0x43,0); u32 v=inb(0x40); return v|inb(0x40)<<8; }
int lapic_x2(void){ return x2; } u32 lapic_r(int o){ return lr(o); } void lapic_w(int o,u32 v){ lw(o,v); } u32 lapic_id(void){ return x2?lr(0x20):lr(0x20)>>24; } u32 lapic_timer(void){ return lhz; }
static void lapic_init(void){
  u64 m=rdmsr(0x1b); if(!(m&0x800)) return; x2=m>>10&1; if(!x2&&(m&0xffffff000ULL)!=0xfee00000) return; lap=1; lw(0x80,0); lw(0xf0,0x100|IPI_SPUR); lw(0x320,0x10000); lw(0x350,0x700); lw(0x360,0x400); lw(0x370,0x10000); for(int i=0;i<16;i++) lw(0xb0,0); }
// first: the core that started. The others take no interrupts from devices
int lapic_on(int first){ if(first){ if(!lap) lapic_init(); return lap; } u64 m=rdmsr(0x1b); wrmsr(0x1b,m|0x800|(x2?0x400:0)); lw(0x80,0); lw(0xf0,0x100|IPI_SPUR); lw(0x320,0x10000); lw(0x350,0x10000); lw(0x360,0x400); lw(0x370,0x10000); return 1; }
static void timer_find(void){   // Does the PIT count
  u32 a=pit_now(); u64 t=rdtsc(); while(rdtsc()-t<50000000) if(pit_now()!=a) return; if(!lap) lapic_init(); u64 c; if(!lap||!pm_port){ kprintf("clock: no timer was found\n"); return; }
  lw(0x3e0,3); lw(0x380,~0u); if(acpi_us(20000,&c)) return; u32 n=~0u-lr(0x390); lhz=n*50; lw(0x320,0x20000|32); lw(0x380,lhz/HZ); }
static void tables(int c){
  u64 b=(u64)&tss[c],*gdt=gdts[c]; memcpy(gdt,gdt0,56); gdt[5]=(sizeof tss[0]-1)|(b&0xffffff)<<16|0x89ULL<<40|((b>>24)&0xff)<<56; gdt[6]=b>>32; tss[c].iomap=sizeof tss[0]; tss[c].ist[0]=(u64)dfstack+4096;
  struct dtr g={55,(u64)gdt}; __asm__ volatile("lgdt %0; pushq $8; lea 1f(%%rip),%%rax; push %%rax; lretq; 1: mov $0x10,%%eax; mov %%eax,%%ds; mov %%eax,%%es; mov %%eax,%%ss; xor %%eax,%%eax; mov %%eax,%%fs; mov %%eax,%%gs; mov $0x28,%%eax; ltr %%ax"::"m"(g):"rax");
  struct dtr d={sizeof idt-1,(u64)idt}; __asm__ volatile("lidt %0"::"m"(d)); }
void cpu_setup(int c){ tables(c); cpu_msrs(c); fpu_init(); }
void trap_init(void){
  for(int i=0;i<VECS;i++){ u64 a=isr_table[i]; idt[i].lo=a; idt[i].mid=a>>16; idt[i].hi=a>>32; idt[i].sel=8; idt[i].type=i==3?0xee:0x8e; idt[i].ist=i==8?1:0; }
  tables(0);
  outb(0x20,0x11); outb(0xa0,0x11); outb(0x21,32); outb(0xa1,40); outb(0x21,4); outb(0xa1,2); outb(0x21,1); outb(0xa1,1); outb(0x21,0xe8); outb(0xa1,0xff);  // timer, kbd, COM1
  u32 dv=1193182/HZ; outb(0x43,0x34); outb(0x40,dv); outb(0x40,dv>>8);
  acpi_init(); if(BOOT->flags&BF_EFI) lapic_init(); timer_find();
}
static u64 tsc0,ns0,khz=1000000,wall0; static int cal;
static u8 cmos(int r){ outb(0x70,r); return inb(0x71); }
// PIT channel 2 and the TSC at the same moment. A virtual machine may be stopped at any time, so the best of a few reads (the one that took the shortest time) is used
static u32 both(u64*t){ u64 best=~0ULL; u32 c=0; for(int i=0;i<4;i++){ u64 a=rdtsc(); outb(0x43,0x80); u32 v=inb(0x42); v|=inb(0x42)<<8; u64 b=rdtsc(); if(b-a<best) best=b-a,c=v,*t=a+(b-a)/2; } return c; }
void time_init(void){
  // The speed of the TSC: how far it goes while PIT channel 2 counts 15ms. The middle of 3 results, more if they do not agree
  u64 k[9]; int n=0,again=0; if(lhz){ u64 c; for(int i=0;i<3;i++) if(!acpi_us(15000,&c)) khz=n++?MIN(khz,c/15):c/15; n=9; } else outb(0x61,(inb(0x61)&~2)|1);
  while(n<9){ u64 a,b,lim=rdtsc(); outb(0x43,0xb0); outb(0x42,255); outb(0x42,255); u32 c,d; do c=both(&a); while(c>0xfff0&&rdtsc()-lim<4000000000ULL); do d=both(&b); while(c-d<17898&&d<=c&&rdtsc()-lim<4000000000ULL); u64 v=d<c?(b-a)*1193182/(c-d)/1000:0; int i=n++; for(;i&&k[i-1]>v;i--) k[i]=k[i-1]; k[i]=v; if((n==3||n==5||n==7)&&k[n/2+n/4]-k[n/2-n/4]<k[n/2]/200) n+=100; if(n<9) continue; if(n>100) n-=100; khz=k[n/2]; if(khz<700000&&again++<40){ n=0; continue; } break; }   // There is no 64-bit CPU this slow: VirtualBox lets the PIT run far too fast while it makes up for time lost at the start
  if(!khz) khz=1000000; tsc0=rdtsc(); cal=1;
  while(cmos(10)&0x80); int s=cmos(0),m=cmos(2),h=cmos(4),d=cmos(7),mo=cmos(8),y=cmos(9);
#define BCD(x) x=(x&15)+(x>>4)*10
  if(!(cmos(11)&4)){ BCD(s); BCD(m); BCD(h); BCD(d); BCD(mo); BCD(y); } y+=2000;
  if(mo<=2) y--,mo+=12; u64 days=365ULL*y+y/4-y/100+y/400+(153*(mo-3)+2)/5+d-719469; wall0=((days*24+h)*60+m)*60+s;
}
u64 tsc_khz(void){ return khz; } int tsc_ok(void){ return cal; } u64 tsc_us(u64 d){ return d/khz*1000+d%khz*1000/khz; }
static volatile u32 tseq;   // Odd while the clock is being changed
u64 now_ns(void){ static u64 last; u64 d=rdtsc()-tsc0,n=ns0+d/khz*1000000+d%khz*1000000/khz; if(ncpu<2) return n; u64 l=last; if(n<l&&l-n<1000000000) return l; last=n; return n; }   // The clocks of the cores may differ a little, but time never goes back
// Compares the TSC with the seconds of the clock chip, first over 4 seconds and later over 32. It is changed only when two results in a row agree (the chip jumps when a virtual machine was paused)
static void clock_check(void){
  static int st,s0,len=2; static u64 t0,due,prev; if(ticks<due||(cmos(10)&0x80)) return; int s=cmos(0); if(!(cmos(11)&4)) s=(s&15)+(s>>4)*10; u64 t=rdtsc();
  if(st==0||st==2){ s0=s; if(st==0) st=1; else st=3; return; } if(s==s0) return; static int e0; if(st==1){ e0=s; t0=t; st=2; due=ticks+(len-1)*HZ+HZ/2; return; }   // The moment when the second changed
  int el=(s-e0+60)%60; u64 k=el?(t-t0)/1000/el:0; e0=s; t0=t; st=2; due=ticks+(len-1)*HZ+HZ/2; if(!k) return; u64 df=k>prev?k-prev:prev-k; int same=prev&&df<k/100; prev=k; if(!same) return; df=k>khz?k-khz:khz-k; if(df>khz/(len==2?100:1000)){ u64 n=now_ns(); tseq++; __asm__ volatile("":::"memory"); tsc0=rdtsc(); ns0=n; khz=k; __asm__ volatile("":::"memory"); tseq++; } len=32; }
// Asked for thousands of times a second, so it is answered without the lock
static int clock_fast(struct regs*r){
  if(!smp_on||r->rax!=228||(r->rdi!=1&&r->rdi!=4&&r->rdi!=6&&r->rdi!=7)) return 0; u32 q=tseq; __asm__ volatile("":::"memory"); u64 n=now_ns(),t[2]={n/1000000000,n%1000000000}; __asm__ volatile("":::"memory"); if((q&1)||q!=tseq) return 0; r->rax=copy_to_user(r->rsi,t,16); return 1; }
i64 wall_adj; u64 wall_ns(void){ return wall0*1000000000ULL+now_ns()+wall_adj; }
// ---- Short waits ----
// Ticks stay at 10ms. Only when someone wants to wake up earlier, one tick is made shorter to match. There are no more interrupts than before while quiet
u64 ticks_was; static i64 owed; static u64 next_tick,armed; static int shot;   // armed: when the shortened tick comes
// With several cores, each has its own timer for short waits and the first one keeps its steady ticks. Setting the old timer takes 0.2 ms inside some virtual machines, and all cores would wait for that
static void core_arm(void){
  struct cpu*c=&cpus[cpu]; u64 n=now_ns(),m=c->tick?c->tick:~0ULL; for(struct task*t=timed;t;t=t->tn) if(t->state==SLEEP&&t->wns&&t->wns<m) m=t->wns; if(in_poll&&in_poll<m) m=in_poll; if(net_next&&net_next<m&&(net_cpu==cpu||ncpu<2)) m=net_next; if(m==~0ULL||(c->armed>n&&c->armed<=m+20000)) return;
  c->armed=m; u64 d=m>n?MIN(m-n,1000000000/HZ):0; lw(0x380,MAX(MAX(d,10000)*smp_rate()/1000000000,1)); }
void core_tick(int on){ struct cpu*c=&cpus[cpu]; if(!cpu) return; c->tick=on?now_ns()+1000000000/HZ:0; if(on) core_arm(); }   // The other cores need ticks only while they run something. One that is already on its way does no harm
static int core_timer(void){ struct cpu*c=&cpus[cpu]; u64 n=now_ns(); c->armed=0; int full=c->tick&&n+50000>=c->tick; if(full) c->tick=n+1000000000/HZ;
  for(struct task*t=timed;t;t=t->tn) if(t->state==SLEEP&&t->wns&&n>=t->wns){ t->timedout=1; set_run(t); t->hot=1; resched=1; smp_kick(t); } if(in_poll&&n>=in_poll) in_tick(0); if(net_next&&n>=net_next) net_poll(); core_arm(); return full; }
static void pit(u32 n){ if(lhz){ lw(0x380,MAX((u64)n*lhz/1193182,1)); return; } outb(0x43,0x34); outb(0x40,n); outb(0x40,n>>8); }
void timer_arm(void){
  if(ncpu>1&&(cpu||!lhz)){ core_arm(); return; }
  u64 m=next_tick; for(struct task*t=timed;t;t=t->tn) if(t->state==SLEEP&&t->wns&&t->wns<m) m=t->wns; if(in_poll&&in_poll<m) m=in_poll; if(net_next&&net_next<m&&(net_cpu==cpu||ncpu<2)) m=net_next; if(m==next_tick&&!shot) return;
  u64 n=now_ns(); if(shot&&armed>n&&armed<=m+20000) return;            // It comes early enough already. Setting it again is slow inside a virtual machine
  armed=m; u64 d=m>n?MIN(m-n,1000000000/HZ):0; pit(MAX(d,20000)*1193182/1000000000+1); shot=1; }
// 1=a 10ms tick 0=an interrupt for a short wait
#ifdef PROF   // For finding out what is slow: LAMELLA_PROF=1 python build.py, then echo prof > /dev/bootlog twice. Shows where the time between them went
static struct pr { u32 n; char nm[16]; u64 at; } prs[512]; static u32 prn;
static void prof_hit(struct regs*r){ int u=(r->cs&3)!=0; u64 at=u?0:r->rip; char nm[32]; if(!u) sym_name(r->rip,nm,32); prn++; for(int i=0;i<512;i++){ struct pr*p=&prs[i]; if(!p->n){ p->at=at; if(u) memcpy(p->nm,current->name,16); else memcpy(p->nm,nm,16); p->nm[15]=0; } if(u?!p->at&&!memcmp(p->nm,current->name,15):p->at&&!strncmp(p->nm,nm,15)){ p->n++; return; } } }
void prof_dump(void){ kprintf("prof: %u samples\n",prn); for(int k=0;k<30;k++){ int b=-1; for(int i=0;i<512;i++) if(prs[i].n&&(b<0||prs[i].n>prs[b].n)) b=i; if(b<0) break; kprintf("  %u.%u%% %s %s\n",prs[b].n*100/prn,prs[b].n*1000/prn%10,prs[b].at?"kernel":"program",prs[b].nm); prs[b].n=0; } memset(prs,0,sizeof prs); prn=0; }
#endif
static int timer(struct regs*r){
#ifdef PROF
  prof_hit(r);
#endif
  u64 n=now_ns(); armed=0; int full=!shot||n+50000>=next_tick; if(full){ next_tick=n+1000000000/HZ; if(shot) pit(1193182/HZ),shot=0; }
  for(struct task*t=timed;t;t=t->tn) if(t->state==SLEEP&&t->wns&&n>=t->wns){ t->timedout=1; set_run(t); t->hot=1; resched=1; smp_kick(t); }
  if(!full){ if(in_poll&&n>=in_poll) in_tick(0); if(net_next&&n>=net_next) net_poll(); timer_arm(); return 0; }
  // A busy PC does not give a virtual machine all of its interrupts. What the clock of the CPU says was missed is added here, or everything that counts ticks (saving, repeating keys) would be late
  static u64 last,part; ticks_was=ticks; ticks++; if(cal&&last&&n>last){ part+=n-last; u64 k=part/(1000000000/HZ); part%=1000000000/HZ; owed+=(i64)k-1; if(owed>100) owed=100; if(owed<-2) owed=-2; if(owed>0) ticks+=owed,owed=0; } last=n;
  rand_mix(ticks); clock_check(); con_tick(); clip_tick(); if(EVERY(50)) usb_tick(); usb_poll(); if(!current) return 1; net_tick(); nl_tick(); if(r->cs&3) current->utime++,cpus[0].ut++;
  for(struct task*t=tasks;t;t=t->next){
    if(t->alarm&&ticks>=t->alarm){ t->alarm=0; send_sig(t,SIGALRM); }
    if(t->state==SLEEP&&t->wake&&ticks>=t->wake){ t->timedout=1; set_run(t); t->hot=1; smp_kick(t); }
  }
  smp_balance(); timer_arm(); return 1;
}
static void trap_(struct regs*r);
void trap(struct regs*r){ if(smp_probe&&r->vec==IPI_TICK){ smp_probe++; lw(0xb0,0); return; } if(smp_on&&smp_irq(r->vec)) return; int m=klock(); trap_(r); if(m) kunlock(); }
static void trap_(struct regs*r){
  int u=r->cs&3;
  if(r->vec>=32){
    if(lhz&&r->vec==32) lw(0xb0,0);
    if(boot_irq){ if(r->vec>=40) outb(0xa0,0x20); outb(0x20,0x20); if(r->vec==32){ ticks++; boot_tick(r); } return; }   // No processes yet
    if(r->vec==IPI_SPUR) return; if(r->vec==IPI_RUN||r->vec==IPI_TICK){ lw(0xb0,0); int full=r->vec==IPI_TICK&&core_timer(); if(!u) return; if(full){ current->utime++; cpus[cpu].ut++; sched_fair(); } else if(resched) schedule(); while(current->state==STOPPED) schedule(); sig_deliver(r,0); return; }   // From another core, or the tick of this one
    int irq=r->vec-32,full=0; if(irq==0) full=timer(r); else if(irq==1||irq==12) rand_mix(irq),kbd_irq(); else if(irq==4) serial_irq(); if(irq>=8) outb(0xa0,0x20); outb(0x20,0x20);
    if(!u) return; if(full){ fs_tick(0); sched_fair(); } else if(resched) schedule(); while(current->state==STOPPED) schedule(); sig_deliver(r,0); return;   // Run what was woken by input or time without waiting for the next tick
  }
  u64 cr2; __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
  if(r->vec==14){
    if(cr2<UTOP&&current&&current->mm&&(u||INCOPY(r))){ if(mem_low()) mm_swap(0); int e=mm_fault(current->mm,cr2,!!(r->err&2),!!(r->err&16),0); if(e==-ENOMEM){ if(!mm_swap(1)) e=mm_fault(current->mm,cr2,!!(r->err&2),!!(r->err&16),0); if(e==-ENOMEM){ int me=mm_full(); if(u){ if(!me) schedule(); e=0; } else e=me?-ENOMEM:mm_fault(current->mm,cr2,!!(r->err&2),!!(r->err&16),1); } }   // A program tries again by itself. Inside the kernel, take from what is kept back
      if(!e){ if(u) sig_deliver(r,0); return; } }
    if(!u&&INCOPY(r)){ r->rip=(u64)copy_user_fail; return; }
  }
  if(!u&&r->vec==13&&INCOPY(r)){ r->rip=(u64)copy_user_fail; return; }
  if(!u){ fault=r; panic("exception %d err=%lx rip=%lx cr2=%lx rsp=%lx pid=%d (%s)",(int)r->vec,r->err,r->rip,cr2,r->rsp,current?current->pid:0,current?current->name:"start"); }
  static const u8 sg[32]={SIGFPE,SIGTRAP,0,SIGTRAP,SIGSEGV,SIGSEGV,SIGILL,SIGSEGV,0,0,SIGSEGV,SIGBUS,SIGBUS,SIGSEGV,SIGSEGV,0,SIGFPE,SIGBUS,0,SIGFPE};
  int s=sg[r->vec]?sg[r->vec]:SIGSEGV; set_fault_addr(r->vec==14?cr2:0);
  if(current->sig->a[s].handler<2) kprintf("[%s pid %d: exception %d at rip=%lx addr=%lx err=%lx rsp=%lx]\n",current->name,current->pid,(int)r->vec,r->rip,cr2,r->err,r->rsp);
#ifdef TRACE
  void trace_dump(int,int); trace_dump(current->pid,25);
#endif
  force_sig(s); sig_deliver(r,0);
}
#ifdef TRACE   // For finding out why a program gives up: LAMELLA_TRACE=1 python build.py. When it dies of an exception, its last system calls are shown
static struct tr { int pid,nr; u64 a[5]; i64 r; char s[48]; } trs[16384]; static u32 trn;
void trace_dump(int pid,int k){ u32 i=trn; int c=0; while(i&&trn-i<16384&&c<k){ i--; if(trs[i%16384].pid==pid) c++; } for(;i<trn;i++){ struct tr*t=&trs[i%16384]; if(t->pid==pid) kprintf("  %d(%lx,%lx,%lx,%lx,%lx)=%ld %s\n",t->nr,t->a[0],t->a[1],t->a[2],t->a[3],t->a[4],t->r,t->s); } }
void syscall_trap(struct regs*r){
  u32 n=trn++; struct tr*t=&trs[n%16384]; int nr=r->rax; *t=(struct tr){current->pid,nr,{r->rdi,r->rsi,r->rdx,r->r10,r->r8},-9999,{0}}; int p=nr==2||nr==4||nr==6||nr==21||nr==59||nr==89||nr==87||nr==80; int q=nr==257||nr==262||nr==267||nr==269||nr==439||nr==1; if(p||q){ if(copy_from_user(t->s,p?r->rdi:r->rsi,47)) t->s[0]=0; if(nr==1&&r->rdx<47) t->s[r->rdx]=0; }
  r->rax=syscall(r); if(t->pid==current->pid&&t->nr==nr) t->r=r->rax; sig_deliver(r,1); }
#else
void syscall_trap(struct regs*r){ if(clock_fast(r)) return; klock(); u64 nr=r->rax; i64 e=syscall(r); for(int k=0;k<4&&(nr>=56&&nr<=59?e==-ENOMEM||e==-EAGAIN:e==-ENOMEM&&mem_low());k++){ mm_swap(1); r->rax=nr; e=syscall(r); } r->rax=e; if(mem_low()) mm_swap(0);   // Make room and try again
  while(current->state==STOPPED) schedule(); sig_deliver(r,1); kunlock(); }
#endif

void kmain(void){
  // During the start, take only timer interrupts, for the watchdog (boot_irq. Ends at start_init)
  boot_early("K1 Memory"); trap_init(); outb(0x21,0xfe); boot_irq=1; __asm__ volatile("sti"); mm_init(); u64 m=rdtsc(); boot_early("K2 Display"); con_init(); splash_start(m); step(1,"K3 Clock"); sched_init(); time_init(); step_note("%lu MHz%s",(tsc_khz()+500)/1000,lhz?", APIC":"");
  kprintf("\x1b[1;36mLamella\x1b[0m %s (x86_64)  memory: %lu MB free\n",VERSION,free_pages_count/256);
  step(1,"K4 Disk"); sd_scan(); int disk=fs_boot_disk(); if(disk) boot_mark_on(); if(hda_secs) step_note("%u MB, %s",hda_secs/2048,disk_kind()); else step_note(BOOT->flags&BF_LIVE?"from the CD":"no disk"); step(1,"K5 System files"); fs_init(); step_note("%d files",fs_load_tar(P2V(BOOT->initrd),BOOT->initrd_size,disk?BOOT->slot_lba[BOOT->slot]+1+BOOTHDR->ksecs:0)); fs_built();
  if(disk) for(u64 p=BOOT->initrd;p<PGUP(BOOT->initrd+BOOT->initrd_size);p+=PGSZ){ total_pages_count++; free_pages(p); }   // From now on only what is needed is read from the disk, so give back what was loaded for the start
  step(1,"K6 Your files"); fs_mount(); vmap_init(); swap_init(); rand_mix(wall_ns()); { u64 t=0,f=fs_free(&t); if(t) step_note("%lu of %lu MB free",f/256,t/256); else step_note("not saved"); } step(1,"K7 Network card"); net_init(); step_note("%s",nic_name); if(nic_pci!=~0u) step_bg("K8 Network address"); if(usb_npci||usb2_n){ char b[64]; step(1,"K9 USB"); usb_start(b,64); step_note("%s",b); }
  smp_first(); smp_start(); if(ncpu>1){ i64 m=0; for(int i=1;i<ncpu;i++) { i64 d=cpus[i].toff; m=MAX(m,d<0?-d:d); } kprintf("cpu: %d cores, clocks within %lu us\n",ncpu,tsc_us(m)); }
  ((u64*)P2V(0x70000))[0]=0; setcr3(0x70000);
  start_init();
}
