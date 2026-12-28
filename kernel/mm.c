// Memory: buddy allocator / kmalloc / address space of each process (demand paging + COW)
#include "k.h"
#define MAXORD 13
struct page *pages; u64 npages, free_pages_count, total_pages_count;
struct fnode { struct fnode *next, *prev; };
static struct fnode fl[MAXORD];
extern char bss_end[];

static void fl_add(int o,u64 p){ struct fnode*n=P2V(p); n->next=fl[o].next; n->prev=&fl[o]; n->next->prev=n; fl[o].next=n; pg(p)->free=1; pg(p)->order=o; }
static void fl_del(u64 p){ struct fnode*n=P2V(p); n->next->prev=n->prev; n->prev->next=n->next; pg(p)->free=0; }
void free_pages(u64 p){
  int o=pg(p)->order; free_pages_count+=1ULL<<o; pg(p)->ref=0; pg(p)->slab=0;
  while(o<MAXORD-1){ u64 b=p^(PGSZ<<o); if((b>>12)>=npages||!pg(b)->free||pg(b)->order!=o) break; fl_del(b); if(b<p) p=b; o++; }
  fl_add(o,p);
}
u64 alloc_pages(int o){
  int k=o; while(k<MAXORD&&fl[k].next==&fl[k]) k++;
  if(k==MAXORD){ if(fs_reclaim(o?~0ULL:64)) return alloc_pages(o); return 0; }   // Let go of file contents that can be read again, then try once more
  u64 p=V2P(fl[k].next); fl_del(p);
  while(k>o){ k--; fl_add(k,p+(PGSZ<<k)); }
  pg(p)->order=o; pg(p)->ref=1; pg(p)->slab=pg(p)->priv=0; free_pages_count-=1ULL<<o;
  memset(P2V(p),0,PGSZ<<o); return p;
}
// n pages in a row (need not be a power of 2). The unused end is given back right away
u64 alloc_range(u64 n){ int o=0; while((1ULL<<o)<n) o++; u64 p=o<MAXORD?alloc_pages(o):0; if(!p) return 0; for(u64 a=n;a<1ULL<<o;){ int k=__builtin_ctzll(a); pg(p+a*PGSZ)->order=k; free_pages(p+a*PGSZ); a+=1ULL<<k; } return p; }
void free_range(u64 p,u64 n){ for(u64 a=0;a<n;){ int k=63-__builtin_clzll(n-a); pg(p+a*PGSZ)->order=k; free_pages(p+a*PGSZ); a+=1ULL<<k; } }
void put_page(u64 p){ if(pg(p)->ref==0) panic("put_page: %p",p); if(--pg(p)->ref==0) free_pages(p); }

void mm_init(void){
  struct e { u64 base,len; u32 type,ext; } *e=P2V(0x6000);
  for(int i=0;i<MAXORD;i++) fl[i].next=fl[i].prev=&fl[i];
  u64 top=0;
  for(u32 i=0;i<BOOT->ne820;i++) if(e[i].type==1) top=MAX(top,e[i].base+e[i].len);
  top=MIN(top,0x100000000ULL); npages=top>>12;           // The direct map covers up to 4GB
  u64 kend=PGUP((u64)bss_end-KBASE), is=BOOT->initrd, pa=PGUP(is+boot_mem()), pe=PGUP(pa+npages*sizeof(struct page));
  if(pe>top) panic("memory too small (need 64MB)");
  pages=P2V(pa); memset(pages,0,npages*sizeof(struct page));
  for(u32 i=0;i<BOOT->ne820;i++) if(e[i].type==1)
    for(u64 p=PGUP(e[i].base); p+PGSZ<=e[i].base+e[i].len && p<top; p+=PGSZ){
      if(p<kend||(p>=is&&p<pe)) continue;
      total_pages_count++; free_pages(p);
    }
}

// ---- kmalloc: a free list for each size from 32 to 2048, whole pages above that ----
static void *kfl[8];
void *kmalloc(u64 n){
  if(n>2048){ int o=0; while((PGSZ<<o)<n) o++; if(o>=MAXORD) return NULL; u64 p=alloc_pages(o); return p?P2V(p):NULL; }
  int c=0; while((32ULL<<c)<n) c++;
  if(!kfl[c]){ u64 p=alloc_page(); if(!p) return NULL; pg(p)->slab=c+1; for(u64 i=0;i<PGSZ;i+=32ULL<<c){ void**q=P2V(p+i); *q=kfl[c]; kfl[c]=q; } }
  void**q=kfl[c]; kfl[c]=*q; memset(q,0,32ULL<<c); return q;
}
void kfree(void*v){ if(!v) return; u64 p=V2P(PGDN(v)); int s=pg(p)->slab; if(!s){ free_pages(p); return; } *(void**)v=kfl[s-1]; kfl[s-1]=v; }

// ---- Page tables ----
#define P_P 1ULL
#define P_W 2ULL
#define P_U 4ULL
#define P_COW 0x200ULL
#define P_NX (1ULL<<63)
#define ADDR(e) ((e)&0x000ffffffffff000ULL)
static u64 *walk(u64 cr3,u64 va,int alloc){
  u64*t=P2V(cr3);
  for(int s=39;s>12;s-=9){ u64*e=&t[(va>>s)&511]; if(!(*e&P_P)){ if(!alloc) return NULL; u64 p=alloc_page(); if(!p) return NULL; *e=p|P_P|P_W|P_U; } t=P2V(ADDR(*e)); }
  return &t[(va>>12)&511];
}
// Returns the next existing PTE in [*va,end). Empty areas are skipped at once
static u64 *next_pte(u64 cr3,u64*va,u64 end){
  while(*va<end){
    u64*t=P2V(cr3); int s;
    for(s=39;s>=12;s-=9){ u64*e=&t[(*va>>s)&511]; if(!*e) break; if(s==12) return e; t=P2V(ADDR(*e)); }
    *va=((*va>>s)+1)<<s;
  }
  return NULL;
}
static void flush(struct mm*m){ if(cpus[cpu].mm==m) setcr3(m->cr3); }            // This core only: enough when something was added
static void flush_all(struct mm*m){ flush(m); smp_flush(m); }                      // Needed whenever something is taken away or replaced
void mm_switch(struct mm*m){ cpus[cpu].mm=m; setcr3(m?m->cr3:0x70000); }
struct mm *mm_new(void){
  struct mm*m=kmalloc(sizeof*m); if(!m) return NULL; m->refs=1; m->cr3=alloc_page(); if(!m->cr3){ kfree(m); return NULL; }
  memcpy((u64*)P2V(m->cr3)+256,(u64*)P2V(0x70000)+256,2048); return m;
}
static void free_tables(u64 t,int lvl){ u64*e=P2V(t); int n=lvl==4?256:512; if(lvl>1) for(int i=0;i<n;i++) if(e[i]&P_P) free_tables(ADDR(e[i]),lvl-1); free_pages(t); }
void mm_put(struct mm*m){
  if(!m||--m->refs) return;
  mm_unmap(m,0,UTOP); if(cpus[cpu].mm==m) mm_switch(NULL); smp_flush(m); free_tables(m->cr3,4); kfree(m);
}
struct vma *mm_find(struct mm*m,u64 a){ for(struct vma*v=m->hint&&m->hint->start<=a?m->hint:m->vmas;v&&v->start<=a;v=v->next) if(a<v->end) return m->hint=v; return NULL; }   // Mostly it is the same area as last time, or one soon after it
static void vma_free(struct vma*v){ if(v->ino) iput(v->ino); kfree(v); }
// Splits a VMA in two at a
static int split(struct mm*m,u64 a){
  struct vma*v=mm_find(m,a); if(!v||v->start==a) return 0;
  struct vma*n=kmalloc(sizeof*n); if(!n) return -ENOMEM;
  *n=*v; n->start=a; if(n->ino){ n->off+=a-v->start; iget(n->ino); } v->end=a; v->next=n; return 0;
}
// Neighbours that became the same are joined again. Browsers change small parts all the time, and a list that only grows would make every search slower
static void join(struct mm*m,u64 s,u64 e){
  for(struct vma*v=m->vmas,*n;v&&(n=v->next)&&v->start<=e;){
    if(v->end<s||v->end!=n->start||v->ino!=n->ino||v->prot!=n->prot||v->flags!=n->flags||v->fend!=n->fend||(v->ino&&((v->flags&MAP_SHARED)||n->off!=v->off+(v->end-v->start)))){ v=n; continue; }
    v->end=n->end; v->next=n->next; m->hint=NULL; vma_free(n); } }
// Give back the pages in [s,e). The area itself stays, and is empty when it is used again
void mm_zap(struct mm*m,u64 s,u64 e){
  u64 va=s,*p; int n=0; if(smp_shared(m)){ while((p=next_pte(m->cr3,&va,e))){ *p&=~P_P; va+=PGSZ; n++; } if(n) smp_flush(m); va=s; n=0; }   // Another core may still write to these pages: first take them away everywhere, then free them
  while((p=next_pte(m->cr3,&va,e))){ put_page(ADDR(*p)); *p=0; va+=PGSZ; n++; }
  m->rss-=n; if(n) flush(m); }
int mm_unmap(struct mm*m,u64 s,u64 e){
  if(split(m,s)||split(m,e)) return -ENOMEM; m->hint=NULL;
  for(struct vma**pp=&m->vmas;*pp;){ struct vma*v=*pp; if(v->start>=s&&v->end<=e){ *pp=v->next; if(v->ino&&(v->flags&MAP_SHARED)&&(v->prot&PROT_W)) fs_touch(v->ino); vma_free(v); } else pp=&v->next; }
  mm_zap(m,s,e); return 0;
}
i64 mm_map(struct mm*m,u64 a,u64 len,int prot,int flags,struct inode*ino,u64 off,u64 fend){
  len=PGUP(len); if(!len) return -EINVAL; if(len>UTOP) return -ENOMEM;
  if(flags&(MAP_FIXED|MAP_NOREPLACE)){
    if((a&4095)||a<PGSZ||a+len>UTOP) return -EINVAL;
    if(flags&MAP_NOREPLACE){ for(struct vma*v=m->vmas;v;v=v->next) if(v->start<a+len&&v->end>a) return -EEXIST; }
    else { int r=mm_unmap(m,a,a+len); if(r) return r; }
  } else {
    a=PGDN(a); int ok=a>=0x10000&&a+len<=UTOP;
    if(ok) for(struct vma*v=m->vmas;v;v=v->next) if(v->start<a+len&&v->end>a){ ok=0; break; }
    if(!ok){ a=0x7e0000000000ULL; for(struct vma*v=m->vmas;v;v=v->next){ if(v->end<=a) continue; if(v->start>=a+len) break; a=v->end; } if(a+len>UTOP-PGSZ) return -ENOMEM; }
  }
  if(!ino&&(flags&MAP_SHARED)){ ino=inode_new(T_REG,0600); if(!ino) return -ENOMEM; ino->size=len; ino->vol=1; off=0; } else if(ino) iget(ino);
  struct vma**pp=&m->vmas; while(*pp&&(*pp)->start<a) pp=&(*pp)->next;
  struct vma*n=kmalloc(sizeof*n); if(!n){ if(ino) iput(ino); return -ENOMEM; }
  n->start=a; n->end=a+len; n->prot=prot; n->flags=flags&(3|MAP_RO); n->ino=ino; n->off=off; n->fend=fend?fend:~0ULL; n->next=*pp; *pp=n;
  join(m,a,a+len); return a;
}
int mm_protect(struct mm*m,u64 s,u64 e,int prot){
  if(split(m,s)||split(m,e)) return -ENOMEM;
  u64 at=s; int less=0,more=0,r=0;
  for(struct vma*v=m->vmas;v&&at<e;v=v->next) if(v->start>=s&&v->end<=e){
    if(v->start!=at) break; if((prot&PROT_W)&&(v->flags&MAP_RO)){ r=-EACCES; break; }
    at=v->end; v->prot=prot; u64 va=v->start,*p;
    while((p=next_pte(m->cr3,&va,v->end))){
      u64 f=P_P|(prot?P_U:0)|((prot&PROT_X)?0:P_NX); if(!(v->flags&MAP_SHARED)) f|=(prot&PROT_W)&&pg(ADDR(*p))->ref==1?P_W:P_COW;   // Pages others have too stay read only: on a write, mm_fault looks at the vma
      u64 o=*p; if((o&(P_W|P_U)&~f)||(f&~o&P_NX)) less=1; else if((f^o)&(P_W|P_U|P_NX)) more=1; *p=ADDR(o)|f; va+=PGSZ;
    }
  }
  if(less) flush_all(m); else if(more) flush(m); join(m,s,e); return r?r:at>=e?0:-ENOMEM;   // A core that still remembers less than is allowed asks again (mm_fault)
}
// Parts of a program that are in memory already: give the 16 pages around at once, so that not every page needs a fault of its own
static void around(struct mm*m,struct vma*v,u64 va,u64*p,u64 nx){
  if(free_pages_count<total_pages_count/8) return; u64 a=va&~0xffffULL,e=MIN(a+0x10000,MIN(v->end,v->fend)); a=MAX(a,v->start); struct inode*i=v->ino;
  for(;a+PGSZ<=e;a+=PGSZ){ u64*q=p+(i64)(a-va)/(i64)PGSZ,o=v->off+(a-v->start),c; if(*q||o>=i->size||o>>12>=i->npgs||!(c=i->pgs[o>>12]&~4095ULL)) continue; pg(c)->ref++; pg(c)->priv=1; *q=c|P_P|P_U|P_COW|nx; m->rss++; } }
int mm_fault(struct mm*m,u64 va,int write,int exec){
  va=PGDN(va); struct vma*v=mm_find(m,va); if(!v) return -EFAULT;
  if(!v->prot||(write&&!(v->prot&PROT_W))||(exec&&!(v->prot&PROT_X))) return -EFAULT;
  u64*p=walk(m->cr3,va,1); if(!p) return -ENOMEM;
  u64 nx=(v->prot&PROT_X)?0:P_NX, w=(v->prot&PROT_W)?P_W:0;
  if(*p&P_P){
    if(!write||(*p&P_W)){ flush(m); return 0; }
    u64 old=ADDR(*p); if(v->ino&&(v->flags&MAP_SHARED)&&inode_wpage(v->ino,(v->off+(va-v->start))>>12)!=old) return -EFAULT;
    if((*p&P_COW)&&pg(old)->ref>1){ u64 n=alloc_page(); if(!n) return -ENOMEM; memcpy(P2V(n),P2V(old),PGSZ); put_page(old); *p=n|P_P|P_U|P_W|nx; flush_all(m); return 0; }
    *p=old|P_P|P_U|P_W|nx; flush(m); return 0;
  }
  u64 page;
  if(v->ino){
    u64 off=v->off+(va-v->start);
    if(v->flags&MAP_SHARED){ if(off>=PGUP(v->ino->size)) return -EFAULT; page=write?inode_wpage(v->ino,off>>12):inode_page(v->ino,off>>12,1); if(page==PGERR) return -EFAULT; pg(page)->ref++; if(!write) w=0; }
    else {
      u64 c=!(off&4095)&&va+PGSZ<=v->fend&&off<v->ino->size?inode_page(v->ino,off>>12,0):0; if(c==PGERR) return -EFAULT;
      if(c&&!write){ pg(c)->ref++; pg(c)->priv=1; *p=c|P_P|P_U|P_COW|nx; m->rss++; around(m,v,va,p,nx); return 0; }   // Keep equal contents only once, copy when written
      if(c) pg(c)->ref++; page=alloc_page(); if(!page){ if(c) put_page(c); return -ENOMEM; } if(c){ memcpy(P2V(page),P2V(c),PGSZ); put_page(c); }
      else if(va<v->fend&&inode_read(v->ino,P2V(page),off,MIN(PGSZ,v->fend-va))<0){ put_page(page); return -EFAULT; }
    }
  } else { page=alloc_page(); if(!page) return -ENOMEM; }
  *p=page|P_P|P_U|w|nx; m->rss++;
  if(!v->ino&&write&&(va>>12&511)&&(p[-1]&P_P)&&free_pages_count>total_pages_count/4) for(int k=1;k<8&&((va>>12&511)+k)<512&&va+(k+1)*PGSZ<=v->end&&!p[k]&&(page=alloc_page());k++) p[k]=page|P_P|P_U|w|nx,m->rss++;   // Filled one after the other: the next ones will be wanted too
  return 0;
}
struct mm *mm_fork(struct mm*o){
  struct mm*m=mm_new(); if(!m) return NULL; m->brk0=o->brk0; m->brk=o->brk; struct vma**pp=&m->vmas;
  for(struct vma*v=o->vmas;v;v=v->next){
    struct vma*n=kmalloc(sizeof*n); if(!n) goto fail; *n=*v; n->next=NULL; if(n->ino) iget(n->ino); *pp=n; pp=&n->next;
    u64 va=v->start,*p;
    while((p=next_pte(o->cr3,&va,v->end))){
      u64*q=walk(m->cr3,va,1); if(!q) goto fail;
      if(!(v->flags&MAP_SHARED)) *p=(*p&~P_W)|P_COW;
      pg(ADDR(*p))->ref++; *q=*p; m->rss++; va+=PGSZ;
    }
  }
  flush_all(o); return m;
fail: flush_all(o); mm_put(m); return NULL;
}
u64 mm_phys(struct mm*m,u64 va){ u64*p=walk(m->cr3,va,0); return p&&(*p&P_P)?ADDR(*p)|(va&4095):0; }

// ---- Copying to and from user space: on a bad address, trap() jumps to copy_user_fail ----
int copy_user_raw(void*,const void*,u64);
static int uok(u64 a,u64 n){ return a<UTOP&&n<=UTOP-a; }
int copy_from_user(void*d,u64 s,u64 n){ return uok(s,n)&&!copy_user_raw(d,(void*)s,n)?0:-EFAULT; }
int copy_to_user(u64 d,const void*s,u64 n){ return uok(d,n)&&!copy_user_raw((void*)d,s,n)?0:-EFAULT; }
static const u8 zeros[4096];
int zero_user(u64 d,u64 n){ while(n){ u64 k=MIN(n,4096); if(copy_to_user(d,zeros,k)) return -EFAULT; d+=k; n-=k; } return 0; }
i64 str_from_user(char*d,u64 s,u64 max){
  for(u64 i=0;i<max;i++){ if(copy_from_user(d+i,s+i,1)) return -EFAULT; if(!d[i]) return i; }
  return -ENAMETOOLONG;
}
