// Exceptions, interrupts, timer, clock, start
#include "k.h"
extern struct regs*fault; extern u64 isr_table[48]; extern char copy_user_insn[],copy_user_fail[]; i64 syscall(struct regs*);
static u64 gdt[7]={0,0x00af9a000000ffffULL,0x00cf92000000ffffULL,0x00cff2000000ffffULL,0x00affa000000ffffULL,0,0};
static struct { u16 lo,sel; u8 ist,type; u16 mid; u32 hi,z; } __attribute__((packed)) idt[256];
static struct { u32 r; u64 rsp[3],r1,ist[7],r2; u16 r3,iomap; } __attribute__((packed)) tss;
static u8 dfstack[4096] __attribute__((aligned(16)));
#define INCOPY(r) ((r)->rip>=(u64)copy_user_insn&&(r)->rip<(u64)copy_user_fail)
struct dtr { u16 l; u64 b; } __attribute__((packed));
void set_kstack(u64 s){ tss.rsp[0]=s; }
void trap_init(void){
  u64 b=(u64)&tss; gdt[5]=(sizeof tss-1)|(b&0xffffff)<<16|0x89ULL<<40|((b>>24)&0xff)<<56; gdt[6]=b>>32; tss.iomap=sizeof tss; tss.ist[0]=(u64)dfstack+4096;
  struct dtr g={sizeof gdt-1,(u64)gdt}; __asm__ volatile("lgdt %0; pushq $8; lea 1f(%%rip),%%rax; push %%rax; lretq; 1: mov $0x10,%%eax; mov %%eax,%%ds; mov %%eax,%%es; mov %%eax,%%ss; xor %%eax,%%eax; mov %%eax,%%fs; mov %%eax,%%gs; mov $0x28,%%eax; ltr %%ax"::"m"(g):"rax");
  for(int i=0;i<48;i++){ u64 a=isr_table[i]; idt[i].lo=a; idt[i].mid=a>>16; idt[i].hi=a>>32; idt[i].sel=8; idt[i].type=i==3?0xee:0x8e; idt[i].ist=i==8?1:0; }
  struct dtr d={sizeof idt-1,(u64)idt}; __asm__ volatile("lidt %0"::"m"(d));
  outb(0x20,0x11); outb(0xa0,0x11); outb(0x21,32); outb(0xa1,40); outb(0x21,4); outb(0xa1,2); outb(0x21,1); outb(0xa1,1); outb(0x21,0xe8); outb(0xa1,0xff);  // timer, kbd, COM1
  u32 dv=1193182/HZ; outb(0x43,0x34); outb(0x40,dv); outb(0x40,dv>>8);
}
static u64 tsc0,khz=1000000,wall0; static int cal;
static u8 cmos(int r){ outb(0x70,r); return inb(0x71); }
void time_init(void){
  // Measures 50ms with PIT channel 2 to find the speed of the TSC
  outb(0x61,(inb(0x61)&~2)|1); outb(0x43,0xb0); u32 n=1193182/20; outb(0x42,n); outb(0x42,n>>8); u64 a=rdtsc(); while(!(inb(0x61)&0x20)); u64 b=rdtsc(); khz=(b-a)/50; if(!khz) khz=1; tsc0=b; cal=1;
  while(cmos(10)&0x80); int s=cmos(0),m=cmos(2),h=cmos(4),d=cmos(7),mo=cmos(8),y=cmos(9);
#define BCD(x) x=(x&15)+(x>>4)*10
  if(!(cmos(11)&4)){ BCD(s); BCD(m); BCD(h); BCD(d); BCD(mo); BCD(y); } y+=2000;
  if(mo<=2) y--,mo+=12; u64 days=365ULL*y+y/4-y/100+y/400+(153*(mo-3)+2)/5+d-719469; wall0=((days*24+h)*60+m)*60+s;
}
u64 tsc_khz(void){ return khz; } int tsc_ok(void){ return cal; } u64 tsc_us(u64 d){ return d/khz*1000+d%khz*1000/khz; }
u64 now_ns(void){ u64 d=rdtsc()-tsc0; return d/khz*1000000+d%khz*1000000/khz; }
i64 wall_adj; u64 wall_ns(void){ return wall0*1000000000ULL+now_ns()+wall_adj; }
// ---- Short waits ----
// Ticks stay at 10ms. Only when someone wants to wake up earlier, one tick is made shorter to match. There are no more interrupts than before while quiet
static u64 next_tick; static int shot;
static void pit(u32 n){ outb(0x43,0x34); outb(0x40,n); outb(0x40,n>>8); }
void timer_arm(void){
  u64 m=next_tick; for(struct task*t=tasks;t;t=t->next) if(t->state==SLEEP&&t->wns&&t->wns<m) m=t->wns; if(in_poll&&in_poll<m) m=in_poll; if(m==next_tick&&!shot) return;
  u64 n=now_ns(),d=m>n?MIN(m-n,1000000000/HZ):0; pit(MAX(d,20000)*1193182/1000000000+1); shot=1; }
// 1=a 10ms tick 0=an interrupt for a short wait
static int timer(struct regs*r){
  u64 n=now_ns(); int full=!shot||n+50000>=next_tick; if(full){ next_tick=n+1000000000/HZ; if(shot) pit(1193182/HZ),shot=0; }
  for(struct task*t=tasks;t;t=t->next) if(t->state==SLEEP&&t->wns&&n>=t->wns){ t->timedout=1; t->state=RUN; t->hot=1; resched=1; }
  if(!full){ if(in_poll&&n>=in_poll) in_tick(0); timer_arm(); return 0; }
  ticks++; rand_mix(ticks); con_tick(); if(ticks%50==0) usb_tick(); usb_poll(); if(!current) return 1; net_tick(); if(r->cs&3) current->utime++;
  for(struct task*t=tasks;t;t=t->next){
    if(t->alarm&&ticks>=t->alarm){ t->alarm=0; send_sig(t,SIGALRM); }
    if(t->state==SLEEP&&t->wake&&ticks>=t->wake){ t->timedout=1; t->state=RUN; t->hot=1; }
  }
  timer_arm(); return 1;
}
void trap(struct regs*r){
  int u=r->cs&3;
  if(r->vec>=32){
    if(boot_irq){ if(r->vec>=40) outb(0xa0,0x20); outb(0x20,0x20); if(r->vec==32){ ticks++; boot_tick(r); } return; }   // No processes yet
    int irq=r->vec-32,full=0; if(irq==0) full=timer(r); else if(irq==1||irq==12) rand_mix(irq),kbd_irq(); else if(irq==4) serial_irq(); if(irq>=8) outb(0xa0,0x20); outb(0x20,0x20);
    if(!u) return; if(full){ fs_tick(0); sched_fair(); } else if(resched) schedule(); sig_deliver(r,0); return;   // Run what was woken by input or time without waiting for the next tick
  }
  u64 cr2; __asm__ volatile("mov %%cr2,%0":"=r"(cr2));
  if(r->vec==14){
    if(cr2<UTOP&&current&&current->mm&&(u||INCOPY(r))){ if(!mm_fault(current->mm,cr2,!!(r->err&2),!!(r->err&16))){ if(u) sig_deliver(r,0); return; } }
    if(!u&&INCOPY(r)){ r->rip=(u64)copy_user_fail; return; }
  }
  if(!u&&r->vec==13&&INCOPY(r)){ r->rip=(u64)copy_user_fail; return; }
  if(!u){ fault=r; panic("exception %d err=%lx rip=%lx cr2=%lx rsp=%lx pid=%d (%s)",(int)r->vec,r->err,r->rip,cr2,r->rsp,current?current->pid:0,current?current->name:"start"); }
  static const u8 sg[32]={SIGFPE,SIGTRAP,0,SIGTRAP,SIGSEGV,SIGSEGV,SIGILL,SIGSEGV,0,0,SIGSEGV,SIGBUS,SIGBUS,SIGSEGV,SIGSEGV,0,SIGFPE,SIGBUS,0,SIGFPE};
  int s=sg[r->vec]?sg[r->vec]:SIGSEGV; set_fault_addr(r->vec==14?cr2:0);
  if(current->sig->a[s].handler<2) kprintf("[%s pid %d: exception %d at rip=%lx addr=%lx err=%lx rsp=%lx]\n",current->name,current->pid,(int)r->vec,r->rip,cr2,r->err,r->rsp);
  force_sig(s); sig_deliver(r,0);
}
void syscall_trap(struct regs*r){ r->rax=syscall(r); sig_deliver(r,1); }

void kmain(void){
  // During the start, take only timer interrupts, for the watchdog (boot_irq. Ends at start_init)
  boot_early("K1 Memory"); trap_init(); outb(0x21,0xfe); boot_irq=1; __asm__ volatile("sti"); mm_init(); u64 m=rdtsc(); boot_early("K2 Display"); con_init(); splash_start(m); step(1,"K3 Clock"); sched_init(); time_init(); step_note("%lu MHz",(tsc_khz()+500)/1000);
  kprintf("\x1b[1;36mLamella\x1b[0m %s (x86_64)  memory: %lu MB free\n",VERSION,free_pages_count/256);
  step(1,"K4 Disk"); int disk=fs_boot_disk(); if(disk) boot_mark_on(); if(hda_secs) step_note("%u MB, %s",hda_secs/2048,disk_dma()?"DMA":"PIO"); else step_note("no IDE disk"); step(1,"K5 System files"); fs_init(); step_note("%d files",fs_load_tar(P2V(BOOT->initrd),BOOT->initrd_size,disk?BOOT->slot_lba[BOOT->slot]+1+BOOTHDR->ksecs:0)); fs_built();
  if(disk) for(u64 p=BOOT->initrd;p<PGUP(BOOT->initrd+BOOT->initrd_size);p+=PGSZ){ total_pages_count++; free_pages(p); }   // From now on only what is needed is read from the disk, so give back what was loaded for the start
  step(1,"K6 Your files"); fs_mount(); rand_mix(wall_ns()); { u64 t=0,f=fs_free(&t); if(t) step_note("%lu of %lu MB free",f/256,t/256); else step_note("not saved"); } step(1,"K7 Network card"); net_init(); step_note("%s",nic_name); if(nic_pci!=~0u) step_bg("K8 Network address"); if(usb_npci||usb2_n){ char b[64]; step(1,"K9 USB"); usb_start(b,64); step_note("%s",b); }
  ((u64*)P2V(0x70000))[0]=0; setcr3(0x70000);
  start_init();
}
