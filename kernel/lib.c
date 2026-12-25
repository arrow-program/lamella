#include "k.h"
// Where every instruction is imitated, each repeat of rep costs time, so move 8 bytes at a time
void *memset(void*d,int c,u64 n){ void*r=d; u64 q=n>>3; n&=7; __asm__ volatile("rep stosq":"+D"(d),"+c"(q):"a"((u8)c*0x0101010101010101ULL):"memory"); __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return r; }
void *memcpy(void*d,const void*s,u64 n){ void*r=d; u64 q=n>>3; n&=7; __asm__ volatile("rep movsq":"+D"(d),"+S"(s),"+c"(q)::"memory"); __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }
void *memmove(void*d,const void*s,u64 n){ u8*a=d; const u8*b=s; if(a+8<=b||a==b||a>=b+n) return memcpy(d,s,n);
  if(a<b){ while(n--) *a++=*b++; return d; }
  a+=n-1; b+=n-1; __asm__ volatile("std; rep movsb; cld":"+D"(a),"+S"(b),"+c"(n)::"memory"); return d; }
int memcmp(const void*a,const void*b,u64 n){ const u8*x=a,*y=b; for(;n--;x++,y++) if(*x!=*y) return *x-*y; return 0; }
u64 strlen(const char*s){ u64 n=0; while(s[n]) n++; return n; }
int strcmp(const char*a,const char*b){ while(*a&&*a==*b) a++,b++; return (u8)*a-(u8)*b; }
char*strstr(const char*a,const char*b){ u64 n=strlen(b); for(;*a;a++) if(!strncmp(a,b,n)) return (char*)a; return n?NULL:(char*)a; }
int strncmp(const char*a,const char*b,u64 n){ for(;n;n--,a++,b++){ if(*a!=*b) return (u8)*a-(u8)*b; if(!*a) break; } return 0; }
char *strcpy(char*d,const char*s){ char*r=d; while((*d++=*s++)); return r; }

// Only %d %u %x %s %c %p with width, zero padding and l
int vfmt(char*o,int max,const char*f,__builtin_va_list ap){
  int n=0;
#define PUT(c) do{ char c_=(c); if(n<max-1) o[n]=c_; n++; }while(0)   // c is evaluated exactly once even when it does not fit (it may be *s++ and so on)
  for(;*f;f++){
    if(*f!='%'){ PUT(*f); continue; }
    int zero=0,w=0,l=0,neg=0; f++;
    if(*f=='0') zero=1,f++;
    while(*f>='0'&&*f<='9') w=w*10+*f++-'0';
    while(*f=='l') l++,f++;
    char t[24]; int k=0; u64 v; int base=10;
    switch(*f){
    case 'c': PUT((char)__builtin_va_arg(ap,int)); continue;
    case 's': { const char*s=__builtin_va_arg(ap,const char*); if(!s) s="(null)"; int m=strlen(s); while(*s) PUT(*s++); while(m++<w) PUT(' '); continue; }
    case 'd': { i64 d= l? __builtin_va_arg(ap,i64) : __builtin_va_arg(ap,int); neg=d<0; v=neg?-d:d; break; }
    case 'u': v= l? __builtin_va_arg(ap,u64) : __builtin_va_arg(ap,u32); break;
    case 'p': l=1; /* fallthrough */
    case 'x': v= l? __builtin_va_arg(ap,u64) : __builtin_va_arg(ap,u32); base=16; break;
    case 0: goto out;
    default: PUT(*f); continue;
    }
    do t[k++]="0123456789abcdef"[v%base]; while(v/=base);
    if(neg){ if(zero){ PUT('-'); w--; } else t[k++]='-'; }
    for(int i=k;i<w;i++) PUT(zero?'0':' ');
    while(k) PUT(t[--k]);
  }
out: if(max>0) o[MIN(n,max-1)]=0;
  return MIN(n,max-1);
}
int ksnprintf(char*o,int max,const char*f,...){ __builtin_va_list ap; __builtin_va_start(ap,f); int n=vfmt(o,max,f,ap); __builtin_va_end(ap); return n; }
void kprintf(const char*f,...){ char b[512]; __builtin_va_list ap; __builtin_va_start(ap,f); int n=vfmt(b,sizeof b,f,ap); __builtin_va_end(ap); con_write(b,n); }
struct regs*fault; void panic(const char*f,...){ char b[512]; __builtin_va_list ap; __builtin_va_start(ap,f); int n=vfmt(b,sizeof b,f,ap); __builtin_va_end(ap); __asm__ volatile("cli");
  if(splash_on||boot_irq) boot_stop(fault,(u64)&n,b);   // During the start: the diagnosis screen
  in_open=0; con_write("\n\x1b[41;37mKERNEL PANIC: ",24); con_write(b,n); con_write("\x1b[0m\n",5); con_tick();
  if(BOOT->flags&BF_TRIAL){ con_write("The new version stopped. Going back to the previous one ...\n",60); con_tick(); u64 t=now_ns(); while(now_ns()-t<5000000000ULL); reboot(); }   // When trying a version: back to the old one
  for(;;) __asm__ volatile("hlt"); }
