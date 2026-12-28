// More than one processor core. Programs run on all of them at the same time, the kernel on one at a time: whoever comes in takes the lock (klock) and gives it back on the way out (kunlock).
// So the rest of the kernel can go on as if there were only one. "current" is set each time the lock is taken.
// Interrupts from devices go to the first core only. The others have the timer inside the CPU, and are woken with messages (IPI)
#include "k.h"
struct cpu cpus[MAXCPU]; int ncpu=1,nrun=1,cpu,smp_on; volatile int smp_probe; static volatile int lk; static volatile int owner=-1; static u32 ids[MAXCPU],rate;
static int me(void){ u64 v; __asm__ volatile("swapgs; mov %%gs:16,%0; swapgs":"=r"(v)); return v; }   // Interrupts are off here, so nothing sees the swapped gs

// ---- The lock ----
static void look(int c){ if(!cpus[c].flush) return; struct cpu*p=&cpus[c]; if(p->cur==p->idlet||!p->mm){ p->mm=NULL; setcr3(0x70000); } else setcr3(p->mm->cr3); __asm__ volatile("mfence":::"memory"); p->flush=0; }
int klock(void){
  if(!smp_on) return 0; int c=me(); if(owner==c) return 0;
  while(__atomic_exchange_n(&lk,1,__ATOMIC_ACQUIRE)) while(lk){ look(c); __asm__ volatile("pause"); }   // Whoever has the lock may be waiting for us to forget old addresses
  owner=c; cpu=c; current=cpus[c].cur; look(c); return 1; }
void kunlock(void){ if(!smp_on||owner!=me()) return; owner=-1; __atomic_store_n(&lk,0,__ATOMIC_RELEASE); }
void krelax(void){ if(!smp_on) return; kunlock(); int c=me(); for(int i=0;i<200;i++){ look(c); __asm__ volatile("pause"); } klock(); }   // Inside a loop that waits for another core

// ---- Messages between cores ----
static void ipi(int c,int vec){ if(lapic_x2()){ __asm__ volatile("mfence":::"memory"); wrmsr(0x830,(u64)ids[c]<<32|vec); return; } for(int i=0;i<1000000&&(lapic_r(0x300)&0x1000);i++) __asm__ volatile("pause"); lapic_w(0x310,ids[c]<<24); lapic_w(0x300,vec); }
int smp_irq(int vec){ if(vec!=IPI_TLB) return 0; look(me()); lapic_w(0xb0,0); return 1; }   // Without the lock: the sender has it and waits for this
// This task can run now. If a core has nothing to do, wake it
void smp_kick(struct task*t){
  if(ncpu<2) return; if(t->on){ if(t->on-1!=cpu) ipi(t->on-1,IPI_RUN); return; } int c=t->last; if(!cpus[c].idle) for(c=0;c<nrun&&!cpus[c].idle;c++); if(c>=nrun||c==cpu) return; if(__atomic_exchange_n(&cpus[c].idle,0,__ATOMIC_SEQ_CST)==1) ipi(c,IPI_RUN); }
void smp_balance(void){ if(ncpu<2) return; int n=0; for(int i=0;i<nrun;i++) n+=cpus[i].idle!=0; for(struct task*t=tasks;t&&n;t=t->next) if(t->state==RUN&&!t->on) smp_kick(t),n--; }
// Every core that uses this memory forgets the addresses it remembers. Until this returns, pages that were taken away must not be given to others
int smp_shared(struct mm*m){ if(ncpu<2) return 0; for(int i=0;i<ncpu;i++) if(i!=cpu&&cpus[i].mm==m) return 1; return 0; }
void smp_flush(struct mm*m){   // NULL: every core
  if(ncpu<2) return; int n=0; for(int i=0;i<ncpu;i++) if(i!=cpu&&(!m||cpus[i].mm==m)){ cpus[i].flush=1; n++; } if(!n) return; __asm__ volatile("mfence":::"memory"); for(int i=0;i<ncpu;i++) if(i!=cpu&&cpus[i].flush) ipi(i,IPI_TLB);
  for(int i=0;i<ncpu;i++) if(i!=cpu) while(cpus[i].flush) __asm__ volatile("pause"); }

// ---- When there is nothing to do ----
void idle_main(void){ finish_switch(); for(;;){ sched_idle(); if(!cpu) fs_tick(1); int c=cpu,two=2; cpus[c].idle=ncpu>1?2:1; kunlock();
  if(ncpu>1){ u64 t=rdtsc(),w=tsc_khz()/20; while(cpus[c].idle&&rdtsc()-t<w){ look(c); __asm__ volatile("pause"); } if(!__atomic_compare_exchange_n(&cpus[c].idle,&two,1,0,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST)){ klock(); continue; } }   // Work often comes at once: stay awake for 50 us, because waking up with a message takes long
  __asm__ volatile("sti; hlt; cli"); klock(); cpus[cpu].idle=0; } }
static void idle_make(int c){ struct task*t=kmalloc(sizeof*t); u64 k=alloc_pages(KSTK); if(!t||!k) panic("no memory for a processor core"); t->kstack=(u64)P2V(k); t->state=RUN; t->last=c; strcpy(t->name,"idle"); u64*s=(u64*)(t->kstack+(PGSZ<<KSTK)-64); *s=(u64)idle_main; t->rsp=(u64)(s-8); cpus[c].idlet=t; cpus[c].idle_top=(u64)s; cpus[c].id=c; }
u64 smp_rate(void){ return rate; }
void smp_first(void){ idle_make(0); }

// ---- Start of the other cores ----
extern const u8 ap_code[],ap_end[]; static volatile int up;
// The first core answers with its counter. The quickest of many answers tells how far apart the two are
static volatile u32 ask,ans; static volatile u64 at; static void answer(void){ if(ask!=ans){ at=rdtsc_raw(); __asm__ volatile("mfence":::"memory"); ans=ask; } }
static i64 apart(void){ u64 best=~0ULL; i64 r=0; for(int i=0;i<50;i++){ u64 a=rdtsc_raw(); u32 q=ans+1; __asm__ volatile("mfence":::"memory"); ask=q; while(ans!=q) __asm__ volatile("pause"); __asm__ volatile("lfence":::"memory"); u64 b=rdtsc_raw(); if(b-a<best) best=b-a,r=(i64)(at-(a+(b-a)/2)); } return r; }
static void clock_same(int c){ i64 d=apart(),lim=tsc_khz(); if(d>lim||d<-lim){ wrmsr(0x10,rdtsc_raw()+d); d=apart(); } cpus[c].toff=d; }   // More than 1 ms: set the counter itself too, for programs that read it. What is left is added in rdtsc
static void ap_main(void){
  int c=up; if(c<0) for(;;) __asm__ volatile("cli; hlt");   // It answered too late
  cpus[c].id=c; cpu_setup(c); lapic_on(0); lapic_w(0x3e0,3); lapic_w(0x320,IPI_TICK); lapic_w(0x380,0); cpus[c].cur=cpus[c].idlet; clock_same(c); __atomic_store_n(&up,-1,__ATOMIC_RELEASE);
  while(!smp_on) __asm__ volatile("pause"); klock(); idle_main(); }
// VirtualBox lets the last core keep the time of the whole machine. Where it has to run on top of Hyper-V, that stops while this core is busy: then no timer rings, on no core, and everything seems frozen for seconds.
// So try it: the last core is busy (it waits for smp_on), and the first one sets its timer 5 times. If it does not ring, that core is left without programs
static int time_stops(void){
  int vb=0,late=0; for(u32 d=0;d<256&&!vb;d++) vb=pci_r(d,0)==0xcafe80ee; if(!vb||lapic_timer()) return 0; lapic_w(0x320,IPI_TICK); u64 k=tsc_khz();
  for(int i=0;i<5;i++){ smp_probe=1; u64 t=rdtsc_raw(); lapic_w(0x380,MAX(rate/500,1)); __asm__ volatile("sti"); while(smp_probe==1&&rdtsc_raw()-t<k*25) __asm__ volatile("pause"); __asm__ volatile("cli"); late+=smp_probe==1; }
  lapic_w(0x380,0); __asm__ volatile("sti; nop; nop; cli"); smp_probe=0; return late>2; }
void smp_start(void){
  u32 l[MAXCPU]; int n=acpi_cpus(l,MAXCPU); struct e { u64 base,len; u32 type,ext; } *e=P2V(0x6000); int low=0; for(u32 i=0;i<BOOT->ne820;i++) if(e[i].type==1&&e[i].base<=0x8000&&e[i].base+e[i].len>=0x9000) low=1; if(n<2||!low||tsc_khz()<1000||!lapic_on(1)) return;
  u32 my=lapic_id(); ids[0]=my; u64 t=now_ns(); lapic_w(0x3e0,3); if(!lapic_timer()){ lapic_w(0x320,0x10000|IPI_TICK); lapic_w(0x380,~0u); while(now_ns()-t<10000000); rate=(~0u-lapic_r(0x390))*100; lapic_w(0x380,0); } else rate=lapic_timer();
  memcpy(P2V(0x8000),ap_code,ap_end-ap_code); u64*arg=P2V(0x8ff0);   // At the end of the page: where its stack is, and where to go
  for(int i=0;i<n&&ncpu<MAXCPU;i++){ if(l[i]==my) continue; int c=ncpu; ids[c]=l[i]; if(!cpus[c].idlet) idle_make(c); arg[0]=cpus[c].idle_top; arg[1]=(u64)ap_main; up=c; __asm__ volatile("mfence":::"memory");
    for(int k=0;k<3;k++){ u32 v=k?0x608:0x4500; if(lapic_x2()) wrmsr(0x830,(u64)l[i]<<32|v); else { lapic_w(0x310,l[i]<<24); lapic_w(0x300,v); } t=now_ns(); while(now_ns()-t<(k?k==1?1000000:200000000ULL:10000000)&&__atomic_load_n(&up,__ATOMIC_ACQUIRE)>=0){ answer(); __asm__ volatile("pause"); } if(up<0) break; }
    if(up>=0){ kprintf("cpu: core %u does not answer\n",l[i]); up=-1; break; } ncpu++; }
  if(ncpu<2) return; nrun=ncpu; if(time_stops()){ nrun--; kprintf("cpu: this VirtualBox runs on Hyper-V. One of the %d cores is kept free, or the time would stop\n",ncpu); } if(!lapic_timer()) lapic_w(0x320,IPI_TICK); cpus[0].cur=current; cpus[0].mm=NULL; lk=1; owner=0; cpu=0; __asm__ volatile("mfence":::"memory"); smp_on=1; }
// Real mode at 0x8000 up to 64-bit mode, with the tables of the kernel
__asm__(".text\n.balign 16\nap_code:\n.code16\n cli\n cld\n xor %ax,%ax\n mov %ax,%ds\n lgdtl 0x8000+ap_gdtr-ap_code\n mov $0x620,%eax\n mov %eax,%cr4\n mov $0x70000,%eax\n mov %eax,%cr3\n mov $0xc0000080,%ecx\n rdmsr\n or $0x901,%eax\n wrmsr\n mov $0x80010033,%eax\n mov %eax,%cr0\n .byte 0x66,0xea\n .long 0x8000+ap_64-ap_code\n .word 0x18\n"
  ".code64\nap_64: mov $0x10,%eax\n mov %eax,%ds\n mov %eax,%es\n mov %eax,%ss\n mov $0x8ff0,%eax\n mov (%rax),%rsp\n mov 8(%rax),%rax\n jmp *%rax\n .balign 8\nap_gdt: .quad 0,0x00cf9a000000ffff,0x00cf92000000ffff,0x00af9a000000ffff\nap_gdtr: .word 31\n .long 0x8000+ap_gdt-ap_code\nap_end:\n");
