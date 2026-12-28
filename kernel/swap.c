// When memory runs low: pages of programs that were not used for a while are pressed together and stay in memory. What does not get smaller, or does not fit, goes to free places on the disk, encrypted with a key that is gone at power off.
// Which pages those are is decided in kernel/mm.c (mm_swap). A page that is away has a number here, and its entry in the page table holds the number
#include "k.h"
enum { FILL=1, ZMEM, DISK };
struct slot { u64 v; u32 ref,page,next; u16 len; u8 kind; };   // v: FILL the value that fills the page, ZMEM where it is, DISK the block | a number that is never used twice << 32
// page: the same contents are still in this page (its number), because other programs see it too. They use the same slot when they put it away. next: the next one in the list for looking that up
#define PER (PGSZ/sizeof(struct slot))
static struct slot **tab; static u32 tabs,made,freed,in_use; static u64 zpages,zkept,dpages;

// ---- Pressing a page together: runs of bytes that were seen before are replaced by where they were (the format of LZ4) ----
static u8 *lz_num(u8*o,u32 n){ for(;n>=255;n-=255) *o++=255; *o++=n; return o; }
static u8 *lz_put(u8*o,const u8*s,u32 lit,u32 off,u32 m){
  u8*t=o++; *t=MIN(lit,15)<<4; if(lit>=15) o=lz_num(o,lit-15); for(u32 k=0;k<lit;k++) o[k]=s[k]; o+=lit; if(!m) return o;
  *o++=off; *o++=off>>8; m-=4; *t|=MIN(m,15); if(m>=15) o=lz_num(o,m-15); return o; }
static u32 lz(const u8*s,u8*d,u32 max){   // Returns the length, 0 = it does not fit in max
  static u16 h[1024]; memset(h,0,sizeof h); u32 i=1,a=0; u8*o=d;
  while(i<PGSZ-12){
    u32 v=*(u32*)(s+i),k=v*2654435761u>>22,r=h[k]; h[k]=i; if(*(u32*)(s+r)!=v){ i+=1+((i-a)>>5); continue; }
    u32 m=4; while(i+m+8<=PGSZ-5){ u64 x=*(u64*)(s+r+m)^*(u64*)(s+i+m); if(x){ m+=__builtin_ctzll(x)>>3; break; } m+=8; }
    if((u64)(o-d)+(i-a)+(i-a)/255+m/255+8>max) return 0; o=lz_put(o,s+a,i-a,i-r,m); i+=m; a=i; }
  if((u64)(o-d)+(PGSZ-a)+(PGSZ-a)/255+3>max) return 0; o=lz_put(o,s+a,PGSZ-a,0,0); return o-d; }
static int unlz(const u8*s,u32 n,u8*d){
  const u8*e=s+n; u32 o=0; while(s<e){
    u32 t=*s++,l=t>>4,m=t&15,c; if(l==15) do { c=*s++; l+=c; } while(c==255); if(o+l>PGSZ||s+l>e) return -EIO; for(u32 k=0;k<l;k++) d[o+k]=s[k]; o+=l; s+=l; if(s>=e) break;
    u32 off=s[0]|s[1]<<8; s+=2; if(m==15) do { c=*s++; m+=c; } while(c==255); m+=4; if(!off||off>o||o+m>PGSZ) return -EIO; if(off>=8){ for(;m>=8;m-=8,o+=8) *(u64*)(d+o)=*(u64*)(d+o-off); } while(m--) d[o]=d[o-off],o++; }
  return o==PGSZ?0:-EIO; }

// ---- Places for them: a page is cut into n equal parts (n from 2 to 32), with a small head at its start ----
struct zp { struct zp*next,*prev; u32 used,n; }; static struct zp*zl[33];   // zl: pages with room
#define HEAD 32
static u32 part(u32 n){ return (PGSZ-HEAD)/n&~15u; }
static void z_in(struct zp*z){ z->prev=NULL; z->next=zl[z->n]; if(z->next) z->next->prev=z; zl[z->n]=z; }
static void z_out(struct zp*z){ if(z->prev) z->prev->next=z->next; else zl[z->n]=z->next; if(z->next) z->next->prev=z->prev; }
static u32 all(u32 n){ return n==32?~0u:(1u<<n)-1; }
static u8 *z_get(u32 len){
  u32 n=MIN((PGSZ-HEAD)/((len+15)&~15u),32); struct zp*z=zl[n]; if(!z){ if(zpages>=total_pages_count/5*2) return NULL; u64 p=alloc_page(); if(!p) return NULL; z=P2V(p); z->n=n; zpages++; z_in(z); }
  int k=__builtin_ctz(~z->used); z->used|=1u<<k; if(z->used==all(n)) z_out(z); return (u8*)z+HEAD+k*part(n); }
static void z_put(u8*o){ struct zp*z=(void*)((u64)o&~4095ULL); int k=(o-(u8*)z-HEAD)/part(z->n); if(z->used==all(z->n)) z_in(z); z->used&=~(1u<<k); if(!z->used){ z_out(z); zpages--; put_page(V2P(z)); } }

// ---- The numbers ----
static u8*buf;   // 8 pages for going to the disk and back. Taken at the start: later, when it is needed, there may be no 8 pages in a row
void swap_init(void){ tabs=total_pages_count*16/PER+1; made=1; tab=kmalloc(tabs*8ULL); buf=kmalloc(8*PGSZ); }
static struct slot *at(u32 i){ return &tab[i/PER][i%PER]; }
static u32 slot_new(void){
  if(freed){ u32 i=freed; freed=at(i)->v; return i; } // Number 0 is not used
  if(!tab||made/PER>=tabs) return 0; if(!tab[made/PER]&&!(tab[made/PER]=kmalloc(PGSZ))) return 0; return made++; }
void swap_hold(u32 i){ at(i)->ref++; }
void swap_drop(u32 i){ struct slot*s=at(i); if(--s->ref) return; in_use--; s->page=0; if(s->kind==ZMEM){ z_put((u8*)s->v); zkept--; } else if(s->kind==DISK){ fs_swap_free((u32)s->v); dpages--; } s->kind=0; s->v=freed; freed=i; }
static u32 heads[1024];
u32 swap_twin(u64 pa){ u32 n=pa>>12; for(u32 i=heads[n%1024];i;i=at(i)->next) if(at(i)->page==n) return i; return 0; }
void swap_tie(u32 i,u64 pa){ struct slot*s=at(i); u32 n=pa>>12; s->ref++; s->page=n; s->next=heads[n%1024]; heads[n%1024]=i; pg(pa)->priv|=2; }     // Holds the slot as long as the page is there and nobody writes to it
void swap_untie(u64 pa){ u32 n=pa>>12; pg(pa)->priv&=~2; for(u32*p=&heads[n%1024];*p;p=&at(*p)->next) if(at(*p)->page==n){ u32 i=*p; *p=at(i)->next; at(i)->page=0; swap_drop(i); return; } }
u64 swap_page(u32 i){ return (u64)at(i)->page<<12; }
// Puts a page away in memory. Returns its number, 0 = it has to go to the disk
u32 swap_put(const void*page){
  static u8 b[2048]; const u64*q=page; u32 k=1,len=0; while(k<PGSZ/8&&q[k]==q[0]) k++; int same=k==PGSZ/8; u8*z=NULL; if(!same&&(!(len=lz(page,b,part(2)))||!(z=z_get(len)))) return 0;
  u32 i=slot_new(); if(!i){ if(z) z_put(z); return 0; } struct slot*s=at(i); s->ref=1; s->page=0; in_use++; s->len=len; if(same) s->kind=FILL,s->v=q[0]; else { memcpy(z,b,len); s->kind=ZMEM; s->v=(u64)z; zkept++; } return i; }
// Writes up to 8 pages to the disk. num gets their numbers, 0 = not done
static u32 key[8]; static u32 serial,ablk,ahead;   // ablk, ahead: the blocks in buf that were just read
void swap_write(void*const*page,u32*num,u32 n){
  static int keyed; u8*b=buf; memset(num,0,n*4); if(!b) return; ahead=0; if(!keyed) krand(key,32),keyed=1;
  u32 have=0; while(have<n&&(num[have]=slot_new())) have++;   // The numbers first: without one there is no use in writing
  u32 k=0; for(u32 got;k<have;k+=got){ u32 blk=fs_swap_new(have-k,&got),ser=serial+1; if(!blk||ser+got<ser) break; serial+=got; for(u32 j=0;j<got;j++){ memcpy(b+j*PGSZ,page[k+j],PGSZ); chacha(key,ser+j,b+j*PGSZ,PGSZ); }
    int e=fs_swap_rw(blk,b,got,1); if(e){ for(u32 j=0;j<got;j++) fs_swap_free(blk+j); break; } for(u32 j=0;j<got;j++){ struct slot*s=at(num[k+j]); s->ref=1; s->page=0; s->kind=DISK; s->v=(blk+j)|(u64)(ser+j)<<32; in_use++; dpages++; } }
  for(;k<have;k++){ struct slot*s=at(num[k]); s->kind=0; s->ref=0; s->page=0; s->v=freed; freed=num[k]; num[k]=0; } }
// Bring it back. The number stays valid until swap_drop. From the disk, the 8 blocks from there on are read at once. more>0: only if it is among what was read just now for more=0 (page NULL: just ask)
int swap_get(u32 i,void*page,int more){
  u8*b=buf; struct slot*s=at(i); if(more){ u32 k=(u32)s->v-ablk; if(s->kind!=DISK||k>=ahead) return -EIO; if(page){ memcpy(page,b+k*PGSZ,PGSZ); chacha(key,s->v>>32,page,PGSZ); } return 0; } ahead=0; if(s->kind==FILL){ u64*q=page; for(u32 k=0;k<PGSZ/8;k++) q[k]=s->v; return 0; } if(s->kind==ZMEM) return unlz((u8*)s->v,s->len,page);
  if(s->kind!=DISK) return -EIO; u32 blk=ablk=s->v,n=b?fs_swap_ahead(blk,8):0; if(n>1&&!fs_swap_rw(blk,b,n,0)){ ahead=n; return swap_get(i,page,1); } if(fs_swap_rw(blk,page,1,0)) return -EIO; chacha(key,s->v>>32,page,PGSZ); return 0; }
// Pages: how many could be away, are away, are pressed together, take up that way, are on the disk
void swap_info(u64*o){ u64 z=total_pages_count/5*2; o[1]=in_use; o[2]=zkept; o[3]=zpages; o[4]=dpages; o[0]=in_use+(z>zpages?z-zpages:0)*2+fs_swap_room(); }
