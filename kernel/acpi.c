// The few things needed from the ACPI tables: a clock that every PC has (the power management timer), and turning the power off
#include "k.h"
u32 pm_port; static u32 pm1a,pm1b,smi; static int s5a=-1,s5b,on;
struct tab { char sig[4]; u32 len; u8 rev,sum,oem[26]; };
static struct tab*tab(u64 a,const char*sig){ if(!a||a>=0xfff00000) return NULL; struct tab*t=P2V(a); if(t->len<sizeof*t||t->len>1<<24||a+t->len>1ULL<<32||(sig&&memcmp(t->sig,sig,4))) return NULL; u8 s=0; for(u32 i=0;i<t->len;i++) s+=((u8*)t)[i]; return s&&sig?NULL:t; }
static u64 rsdp(void){
  if(BOOT->flags&BF_EFI) return BOOT->rsdp<0xfff00000?BOOT->rsdp:0; u32 e=*(u16*)P2V(0x40e)<<4; for(u64 a=e>=0x80000&&e<0xa0000?e:0xe0000;a<0x100000;a+=16){ if(a==(e&~15ULL)+1024&&a<0xa0000) a=0xe0000; if(memcmp(P2V(a),"RSD PTR ",8)) continue; u8 s=0; for(int i=0;i<20;i++) s+=((u8*)P2V(a))[i]; if(!s) return a; } return 0; }
static struct tab*madt;
int acpi_cpus(u32*id,int max){   // The numbers of the processor cores that can be used
  int n=0; if(!madt) return 0; u8*b=(u8*)madt; for(u32 o=44;o+2<=madt->len&&b[o+1]>=2&&o+b[o+1]<=madt->len&&n<max;o+=b[o+1]){ if(b[o]==0&&(b[o+4]&1)&&b[o+3]!=255) id[n++]=b[o+3]; if(b[o]==9&&(b[o+8]&1)&&(*(u32*)(b+o+4)>254||0)) id[n++]=*(u32*)(b+o+4); } return n; }
void acpi_init(void){
  u64 r=rsdp(); if(!r) return; u8*p=P2V(r); if(memcmp(p,"RSD PTR ",8)) return; int x=p[15]>=2&&*(u64*)(p+24); struct tab*t=tab(x?*(u64*)(p+24):*(u32*)(p+16),x?"XSDT":"RSDT"),*f=NULL; if(!t) return;
  for(u32 o=36;o+(x?8:4)<=t->len;o+=x?8:4){ u64 a=x?*(u64*)((u8*)t+o):*(u32*)((u8*)t+o); if(!f) f=tab(a,"FACP"); if(!madt) madt=tab(a,"APIC"); } if(!f||f->len<116) return; u8*b=(u8*)f; smi=*(u32*)(b+48); on=b[52]; pm1a=*(u32*)(b+64); pm1b=*(u32*)(b+68); pm_port=b[91]==4?*(u32*)(b+76):0; if(pm_port>0xffff) pm_port=0;
  struct tab*d=tab(*(u32*)(b+40),"DSDT"); if(!d&&f->len>=148) d=tab(*(u64*)(b+140),"DSDT"); if(!d) return; u8*q=(u8*)d; for(u32 i=36;i+20<d->len;i++) if(!memcmp(q+i,"_S5_\x12",5)){   // Name (_S5_, Package () { a, b, ... })
    u8*z=q+i+5; z+=(*z>>6)+2; int v[2]; for(int k=0;k<2;k++){ if(*z==0x0a) v[k]=z[1],z+=2; else v[k]=*z==1?1:0,z++; } s5a=v[0]&7; s5b=v[1]&7; break; } }
static u32 pm(void){ return inl(pm_port)&0xffffff; }
// Waits this long, and tells how far the TSC went. The timer runs at 3.579545 MHz
int acpi_us(u32 us,u64*tsc){ if(!pm_port) return -ENODEV; u32 a=pm(),n=us*3579545ULL/1000000,d; u64 t=rdtsc(),t1; do { d=(pm()-a)&0xffffff; t1=rdtsc(); if(!d&&t1-t>40000000000ULL) return -EIO; } while(d<n); *tsc=(t1-t)*n/d; return 0; }
void acpi_off(void){
  if(s5a<0||!pm1a||pm1a>0xffff) return; if(smi&&on&&!(inw(pm1a)&1)){ outb(smi,on); for(int i=0;i<3000000&&!(inw(pm1a)&1);i++); }
  outw(pm1a,(inw(pm1a)&0xc3ff)|s5a<<10|1<<13); if(pm1b&&pm1b<0x10000) outw(pm1b,(inw(pm1b)&0xc3ff)|s5b<<10|1<<13); for(int i=0;i<1000000;i++) inb(0x80); }
