// Saving to the disk, and memory for file contents (page cache)
//
// The idea: system files are used read-only where they are in the slot. Only changes are written here and laid on top.
//   - Never overwrite a block (4KB) in use. Changed pages go to free blocks, and at the end the place of the index is written to the cover to switch over
//   - The cover is written to LBA 64 and 72 in turn. If the power goes out halfway, the old cover still works. Blocks of the previous generation are not freed until the next save
//   - Index: a record of the walk through the folder tree. Unchanged system files are not in it
//   - LBA 80: requests for the next start, and how many times the start did not finish
#include "k.h"
#define SUP 64
#define REQ 80
#define PD 1ULL            // mark in pgs: not written out yet
#define PM 2ULL            // mark in pgs: may be written through a shared map
#define NMX 500
#define CHUNK 65536
struct run { u32 blk,n; };
struct sup { char magic[8]; u32 ver,start,total,osecs; u64 gen,ogen,mlen,msum; u32 ra,rn,nmx,sys; struct run mx[NMX]; u64 pad[2],sum; };
_Static_assert(sizeof(struct sup)==4096,"sup");
struct req { char magic[8]; u32 tries,want; };      // want: 1=keep only /home 2=safe start, just once
enum { S_OK, S_LIVE, S_NONE, S_SAFE, S_BAD, S_FULL, S_WAIT, S_NEWER };
static const char*const sname[]={"ok","live","none","safe","damaged","full","wait","newer"};
struct plist { struct run*v; u32 n,c,sum; };
static struct { int on,state,chg,busy,good,tries,oldhalf; u32 start,total,free,nd,md,hint,ra,rn,osecs,nmx,sys,pkg,mb,serial,mser; u64 gen,ogen,since,olen; u8*map,*fresh,*bb; struct run mx[NMX]; struct plist pend[2]; struct inode*list; int fail; u32 lent; } F;
struct sup; static struct { int st,err; u32 seq,left,n,nb,at,todo,k,o; u64 sum,cap; u8*buf; struct sup*sup; struct run nx[NMX]; struct plist hold; } S;   // The save that is going on. hold: blocks that were freed before it
#define LBA(b) (F.start+(b)*8)

// ---- Free blocks ----
static int bget(const u8*m,u32 b){ return m[b>>3]>>(b&7)&1; }
static void pl_add(struct plist*p,u32 b,u32 n){
  p->sum+=n;
  if(p->n&&p->v[p->n-1].blk+p->v[p->n-1].n==b){ p->v[p->n-1].n+=n; return; }
  if(p->n==p->c){ u32 c=p->c?p->c*2:64; struct run*v=kmalloc(c*sizeof*v); if(!v) return;   // If it cannot be remembered, it is just not used until the next start
    memcpy(v,p->v,p->n*sizeof*v); kfree(p->v); p->v=v; p->c=c; }
  p->v[p->n++]=(struct run){b,n}; }
static void bfree(u32 b,u32 n){ for(;n--;b++) if(bget(F.fresh,b)){ F.fresh[b>>3]&=~(1<<(b&7)); F.map[b>>3]&=~(1<<(b&7)); F.free++; } else pl_add(&F.pend[0],b,1); }
static u32 balloc(u32 want,u32*got){
  u32 b=F.hint; for(u32 left=F.total+8;;){ if(!left) return 0; if(b>=F.total){ b=0; }
    if(!(b&7)&&F.map[b>>3]==0xff){ b+=8; left-=MIN(left,8); continue; } if(!bget(F.map,b)) break; b++; left--; }
  u32 n=0; while(n<want&&b+n<F.total&&!bget(F.map,b+n)){ F.map[(b+n)>>3]|=1<<((b+n)&7); F.fresh[(b+n)>>3]|=1<<((b+n)&7); n++; }
  F.free-=n; F.hint=b+n; *got=n; return b; }
static u32 reserve(void){ return F.mb+F.mb/4+32; }   // Kept back so that the index can be rewritten
int fs_commit(void);
static int room(u32 n){ if(F.free>=F.nd+n+reserve()) return 1; if(!F.busy&&F.pend[0].sum+F.pend[1].sum+S.hold.sum>2*F.mb+2){ fs_commit(); fs_commit(); } return F.free>=F.nd+n+reserve(); }
void fs_touch(struct inode*i){ if(!i->vol&&!F.chg){ F.chg=1; F.since=ticks; } }

// ---- Free blocks lent out for memory (kernel/swap.c). No save ever knows of them, so after a restart they are free again ----
u64 fs_swap_room(void){ u32 keep=F.nd+reserve()+F.total/16; return F.on&&F.free>keep?F.free-keep:0; }   // Always leaves room for files
u32 fs_swap_new(u32 want,u32*got){ if(F.busy||fs_swap_room()<want) return 0; u32 b=balloc(want,got); if(b) F.lent+=*got; return b; }
void fs_swap_free(u32 b){ F.map[b>>3]&=~(1<<(b&7)); F.fresh[b>>3]&=~(1<<(b&7)); F.free++; F.lent--; }
u32 fs_swap_ahead(u32 b,u32 n){ u32 k=0; while(k<n&&b+k<F.total&&bget(F.map,b+k)) k++; return k; }   // How many blocks from b on are in use
int fs_swap_rw(u32 b,void*p,u32 n,int wr){ return disk_rw(LBA(b),p,n*8,wr?2:0); }

// ---- Which part of a file is in which block (ext is in order of at) ----
static struct ext*ext_at(struct inode*i,u32 at){ u32 a=0,b=i->nx; while(a<b){ u32 m=(a+b)/2; if(i->ext[m].at+i->ext[m].n<=at) a=m+1; else b=m; } return a<i->nx&&i->ext[a].at<=at?&i->ext[a]:NULL; }
// Replace [at,at+n) with a run from blk (blk=0 only removes it). The old blocks are given back
static int ext_put(struct inode*i,u32 at,u32 blk,u32 n){
  if(i->nx+2>i->cx){ u32 c=MAX(i->cx*2,i->nx+2); struct ext*e=kmalloc(c*sizeof*e); if(!e) return -ENOMEM; memcpy(e,i->ext,i->nx*sizeof*e); kfree(i->ext); i->ext=e; i->cx=c; }
  struct ext*e=i->ext; u32 k=0,j,end=at+n; while(k<i->nx&&e[k].at+e[k].n<=at) k++;
  if(k<i->nx&&e[k].at<at){ u32 h=at-e[k].at;
    if(e[k].at+e[k].n>end){ memmove(e+k+1,e+k,(i->nx-k)*sizeof*e); i->nx++; e[k+1].at=end; e[k+1].blk+=h+n; e[k+1].n-=h+n; bfree(e[k].blk+h,n); e[k].n=h; k++; goto ins; }
    bfree(e[k].blk+h,e[k].n-h); e[k].n=h; k++; }
  for(j=k;j<i->nx&&e[j].at+e[j].n<=end;j++) bfree(e[j].blk,e[j].n);
  if(j<i->nx&&e[j].at<end){ u32 h=end-e[j].at; bfree(e[j].blk,h); e[j].at+=h; e[j].blk+=h; e[j].n-=h; }
  memmove(e+k,e+j,(i->nx-j)*sizeof*e); i->nx-=j-k;
ins:
  if(!blk) return 0; if(k&&e[k-1].at+e[k-1].n==at&&e[k-1].blk+e[k-1].n==blk){ e[k-1].n+=n; return 0; }
  memmove(e+k+1,e+k,(i->nx-k)*sizeof*e); i->nx++; e[k]=(struct ext){at,blk,n}; return 0; }

// ---- Page cache ----
static void link_in(struct inode*i){ if(i->ln) return; if(!F.list){ F.list=i->ln=i->lp=i; return; } i->ln=F.list; i->lp=F.list->lp; i->lp->ln=i; i->ln->lp=i; }
static void link_out(struct inode*i){ if(!i->ln) return; if(i->ln==i) F.list=NULL; else { i->ln->lp=i->lp; i->lp->ln=i->ln; if(F.list==i) F.list=i->ln; } i->ln=i->lp=NULL; }
static void undirty(struct inode*i,u64 k){ if(i->pgs[k]&PD){ i->nd--; F.md--; if(!i->vol&&F.on) F.nd--; } i->pgs[k]&=~(PD|PM); }
// Let go of clean pages (those that can be read from the disk again)
u64 fs_reclaim(u64 want){
  u64 got=0; if(!F.list) return 0; struct inode*first=F.list,*i=first;
  do { for(u64 k=0;k<i->npgs;k++){ u64 p=i->pgs[k]; if(p&&!(p&PD)&&pg(p)->ref==1){ put_page(p&~4095ULL); i->pgs[k]=0; got++; } } i=i->ln; } while(i!=first&&got<want);
  F.list=i; return got; }
u64 fs_cached(void){ u64 n=0; struct inode*i=F.list; if(i) do { for(u64 k=0;k<i->npgs;k++) if(i->pgs[k]&&!(i->pgs[k]&PD)&&pg(i->pgs[k])->ref==1) n++; i=i->ln; } while(i!=F.list); return n; }
static int backed(struct inode*i,u64 idx){ return ext_at(i,idx)?2:i->base&&idx*PGSZ<i->bsz; }
static int fill(struct inode*i,u64 idx){   // Read up to 8 pages from idx
  if(free_pages_count<total_pages_count/16) fs_reclaim(total_pages_count/16);
  struct ext*e=ext_at(i,idx); u32 n=free_pages_count<total_pages_count/16?1:8,k=1; u64 end=e?e->at+e->n:PGUP(i->bsz)>>12,lba=e?LBA(e->blk+(idx-e->at)):0; n=MIN(n,end-idx);
  while(k<n&&idx+k<i->npgs&&!i->pgs[idx+k]&&(e||!i->nx)) k++; n=k;
  u64 p=n>1?alloc_range(n):0; if(!p){ n=1; p=alloc_page(); if(!p) return -ENOMEM; }
  if(e){ if(disk_rw(lba,P2V(p),n*8,0)) goto bad; }
  else { u64 by=MIN(n*PGSZ,i->bsz-idx*PGSZ); if(i->mem) memcpy(P2V(p),i->mem+idx*PGSZ,by); else { if(disk_rw(i->sys+idx*8,P2V(p),(by+511)/512,0)) goto bad; memset((u8*)P2V(p)+by,0,n*PGSZ-by); } }
  for(k=0;k<n;k++){ struct page*g=pg(p+k*PGSZ); g->order=0; g->ref=1; g->slab=g->free=g->priv=0; i->pgs[idx+k]=p+k*PGSZ; } return 0;
bad: if(n>1) free_range(p,n); else put_page(p); return -EIO; }
// Physical address of a page. 0=hole, PGERR=cannot read or out of memory. alloc: 0=leave holes 1=fill holes 2=all of it will be overwritten, so do not read
u64 inode_page(struct inode*i,u64 idx,int alloc){
  if(idx<i->npgs&&i->pgs[idx]) return i->pgs[idx]&~4095ULL;
  int b=alloc==2?0:backed(i,idx); if(!b&&!alloc) return 0; if(idx>=(1<<19)) return PGERR;
  if(idx>=i->npgs){ u64 n=MAX(MAX(idx+1,i->npgs*2),4),*p; if(b) n=MAX(n,MIN(PGUP(i->size)>>12,idx+8)); n=MIN(n,1<<19); if(!(p=kmalloc(n*8))) return PGERR; memcpy(p,i->pgs,i->npgs*8); kfree(i->pgs); i->pgs=p; i->npgs=n; }
  link_in(i); if(b){ if(fill(i,idx)) return PGERR; } else if(!(i->pgs[idx]=alloc_page())) return PGERR;
  return i->pgs[idx]&~4095ULL; }
// A page to write to. Never returns 0. On failure sets a negative value and returns PGERR
static u64 dpage(struct inode*i,u64 idx,int alloc,u64 fl,int*err){
  if(!(idx<i->npgs&&(i->pgs[idx]&PD))&&F.on&&!i->vol&&!room(1)){ *err=-ENOSPC; return PGERR; }
  u64 p=inode_page(i,idx,alloc); if(p==PGERR){ *err=idx>=(1<<19)?-EFBIG:backed(i,idx)&&free_pages_count>64?-EIO:-ENOMEM; return p; }
  if(pg(p)->priv&&pg(p)->ref>1&&!(fl&PM)){ u64 q; pg(p)->ref++; q=alloc_page(); put_page(p); if(!q){ *err=-ENOMEM; return PGERR; } memcpy(P2V(q),P2V(p),PGSZ); i->pgs[idx]=q|(i->pgs[idx]&PD); put_page(p); p=q; }   // Pages used by a running program stay as they are
  if(!(i->pgs[idx]&PD)){ i->nd++; F.md++; if(!i->vol&&F.on) F.nd++; } i->pgs[idx]|=PD|fl; return p; }
static int writeback(struct inode*i,u32*left){   // left: stop after about so many pages
  for(u64 k=0;i->nd&&k<i->npgs&&(!left||*left);){ if(!(i->pgs[k]&PD)||(i->vol&&(i->pgs[k]&PM)&&pg(i->pgs[k])->ref>1)){ k++; continue; }
    u32 n=1,got; while(n<16&&k+n<i->npgs&&(i->pgs[k+n]&PD)) n++; if(i->vol&&F.free<F.nd+n+reserve()) return 0;
    u32 b=balloc(n,&got); if(!b) return -ENOSPC; n=got; for(u32 j=0;j<n;j++) memcpy(F.bb+j*PGSZ,P2V(i->pgs[k+j]&~4095ULL),PGSZ);
    if(disk_rw(LBA(b),F.bb,n*8,2)){ bfree(b,n); return -EIO; } if(ext_put(i,k,b,n)){ bfree(b,n); return -ENOMEM; }
    for(u32 j=0;j<n;j++) if(!(i->pgs[k+j]&PM)||pg(i->pgs[k+j])->ref==1) undirty(i,k+j); k+=n; if(left) *left-=MIN(n,*left); }
  return 0; }
static int flush_some(int vol,u32*left){ int r=0; struct inode*first=F.list,*i=first; if(i) do { if(i->nd&&(vol||!i->vol)){ int e=writeback(i,left); if(e) r=e; } i=i->ln; } while(i!=first&&(!left||*left)); return r; }
static int flush_all(int vol){ return flush_some(vol,NULL); }
static void balance(void){ if(F.on&&!F.busy&&F.md>total_pages_count/8){ F.busy=1; flush_all(1); F.busy=0; } }   // Do not fill the memory with pages that are not written out
// Take the contents of a system file as our own before changing it
static int own(struct inode*i){
  if(!i->base) return 0; if(!F.on||i->vol){ i->mod=1; return 0; } int e=0;
  for(u64 k=0;k*PGSZ<i->bsz;k++) if(!ext_at(i,k)){ if(dpage(i,k,1,0,&e)==PGERR) return e; balance(); }
  i->base=0; i->mod=0; return 0; }
u64 inode_wpage(struct inode*i,u64 idx){ int e; if(own(i)) return PGERR; u64 p=dpage(i,idx,1,PM,&e); if(p!=PGERR) fs_touch(i); return p; }   // For writing through a shared map
i64 inode_read(struct inode*i,void*b,u64 off,u64 n){
  if(off>=i->size) return 0; n=MIN(n,i->size-off);
  for(u64 k=0;k<n;){ u64 o=(off+k)&4095,m=MIN(PGSZ-o,n-k),p=inode_page(i,(off+k)>>12,0); if(p==PGERR) return k?(i64)k:-EIO; if(p) memcpy((u8*)b+k,(u8*)P2V(p)+o,m); else memset((u8*)b+k,0,m); k+=m; }
  return n; }
i64 inode_write(struct inode*i,const void*b,u64 off,u64 n){
  u64 k=0; int e=own(i); if(e) return e;
  while(k<n){ u64 a=off+k,o=a&4095,m=MIN(PGSZ-o,n-k),p=dpage(i,a>>12,!o&&(m==PGSZ||a+m>=i->size)?2:1,0,&e); if(p==PGERR) break; memcpy((u8*)P2V(p)+o,(const u8*)b+k,m); k+=m; if(a+m>i->size) i->size=a+m; balance(); }
  i->mtime=wall_ns(); fs_touch(i); return k||!n?(i64)k:e; }
int inode_trunc(struct inode*i,u64 sz){
  int e=0; if(i->base&&sz!=i->size){ if(!sz) i->base=0; else if((e=own(i))) return e; i->bsz=MIN(i->bsz,sz); }
  if(sz<i->size){
    if((sz&4095)&&((sz>>12<i->npgs&&i->pgs[sz>>12])||backed(i,sz>>12))){ u64 p=dpage(i,sz>>12,1,0,&e); if(p==PGERR) return e; memset((u8*)P2V(p)+(sz&4095),0,PGSZ-(sz&4095)); }
    u64 f=PGUP(sz)>>12; for(u64 k=f;k<i->npgs;k++) if(i->pgs[k]){ undirty(i,k); put_page(i->pgs[k]); i->pgs[k]=0; }
    if(i->nx&&i->ext[i->nx-1].at+i->ext[i->nx-1].n>f&&(e=ext_put(i,f,0,~0u-f))) return e; }
  i->size=sz; i->mtime=wall_ns(); fs_touch(i); return 0; }
void inode_free(struct inode*i){   // The end of iput. Gives back the pages and blocks
  for(u64 k=0;k<i->npgs;k++) if(i->pgs[k]){ undirty(i,k); put_page(i->pgs[k]); } kfree(i->pgs); link_out(i);
  for(u32 k=0;k<i->nx;k++) bfree(i->ext[k].blk,i->ext[k].n); kfree(i->ext); while(i->gone){ struct gone*g=i->gone; i->gone=g->next; kfree(g); } }

// ---- Walking the tree (the place to go on is kept in the inode, so deep trees do not use the stack) ----
#define WALK(top,d,e,i) for(struct inode*d=((top)->cur=(top)->kids,top),*i;;) { struct dentry*e=d->cur; if(!e){ if(d==(top)) break; d=d->parent; continue; } d->cur=e->next; i=e->ino;
#define DOWN(d,i) { i->cur=i->kids; d=i; }
// Call before moving i to a folder with a different vol. 0=may be moved
int fs_move(struct inode*i,int vol){
  u64 nd=0; if(i->type!=T_DIR){ int e; if(!vol&&(e=own(i))) return e; nd=i->nd; if(vol==i->vol) return 0; if(!vol&&F.on){ if(!room(nd)) return -ENOSPC; F.nd+=i->nd; } else if(F.on) F.nd-=i->nd; i->vol=vol; return 0; }
  WALK(i,d,e,x) if(x->type==T_DIR){ DOWN(d,x); continue; } int r; if(!vol&&(r=own(x))) return r; if(x->vol!=vol) nd+=x->nd; }
  if(i->vol!=vol&&!vol&&F.on&&!room(nd)) return -ENOSPC;
  WALK(i,d,e,x) if(x->vol!=vol){ if(F.on){ if(vol) F.nd-=x->nd; else F.nd+=x->nd; } x->vol=vol; } if(x->type==T_DIR) DOWN(d,x); }
  i->vol=vol; return 0; }

// ---- Index ----
enum { R_END, R_DIR, R_IN, R_REG, R_LNK, R_FIFO, R_HARD, R_GONE, R_ATTR };   // IN: into a system folder. GONE: a system file was deleted. ATTR: only the mode changed
struct rec { u8 type,nlen; u16 mode; u32 nx; u64 size,mtime; u32 id,own; };   // own: user | group<<16 (0 = root, also in disks of 0.6 and older)
static u64 sum64(const void*b,u64 n,u64 s){ const u64*p=b; for(n=(n+7)/8;n--;p++){ s=(s^*p)*0x9e3779b97f4a7c15ULL; s^=s>>29; } return s; }
struct ms { int count,err; u8*buf; u64 cap,len,sum; u32 n,k,o; struct run*mx; u32 nmx; };
static void mflush(struct ms*m){   // Write what was collected to the blocks that were assigned
  u32 b=(m->n+4095)/4096,at=0; memset(F.bb+m->n,0,b*4096-m->n); m->sum=sum64(F.bb,m->n,m->sum);
  while(b&&!m->err){ if(m->k>=m->nmx){ m->err=-EIO; break; } u32 t=MIN(b,m->mx[m->k].n-m->o); if(disk_rw(LBA(m->mx[m->k].blk+m->o),F.bb+at*4096,t*8,2)) m->err=-EIO; at+=t; b-=t; m->o+=t; if(m->o==m->mx[m->k].n) m->k++,m->o=0; } m->n=0; }
static void mput(struct ms*m,const void*d,u64 n){ if(m->buf&&m->len+n<=m->cap) memcpy(m->buf+m->len,d,n); m->len+=n; if(m->count) return; const u8*b=d; while(n){ u32 t=MIN(n,CHUNK-m->n); memcpy(F.bb+m->n,b,t); m->n+=t; b+=t; n-=t; if(m->n==CHUNK) mflush(m); } }
static void mrec(struct ms*m,int type,const char*name,int mode,struct inode*i){ struct rec r={type,name?strlen(name):0,mode,0,0,0,0,0}; if(i){ r.own=i->uid|i->gid<<16; r.size=type==R_ATTR?0:i->size; r.mtime=type==R_ATTR?0:i->mtime; if(type==R_REG) r.nx=i->nx; if((type==R_REG||type==R_HARD)&&i->nlink>1) r.id=i->num; } mput(m,&r,sizeof r); if(name) mput(m,name,r.nlen); }
static int saved(struct inode*i){ return !i->vol&&!i->proc&&(i->type==T_DIR||i->type==T_REG||i->type==T_LNK||i->type==T_FIFO); }
// Mark the folders that hold changes. System contents that are not in their own place become ours. cb, if given, is told about every change
static int pkg_top(const char*n){ static const char*const t[]={"usr","var","lib","lib64","sbin","run"}; for(int k=0;k<6;k++) if(!strcmp(n,t[k])) return 1; return 0; }   // Where apt puts things. Counted apart from changed system files
static int mark(void(*cb)(struct inode*d,const char*n,int how,void*),void*arg){
  u32 ser=F.mser=++F.serial; int r=0,was=F.busy; F.busy=1; F.sys=F.pkg=0; root->ins=1; root->hom=root->pkg=0; for(struct gone*g=root->gone;g;g=g->next){ F.sys++; if(cb) cb(root,g->name,'-',arg); }
  WALK(root,d,e,i) if(!saved(i)) continue;
    int s=d->ins&&e->sys,hom=d==root?!strcmp(e->name,"home"):d->hom,pk=d==root?pkg_top(e->name):d->pkg,ch=!s||i->attr;
    if(i->type==T_REG){ if(i->base&&F.on&&(!s||i->mod||i->nlink>1)&&own(i)) r=-ENOSPC; if(!i->base) ch=1; }
    if(i->type==T_DIR){ i->ins=s; i->hom=hom; i->pkg=pk; if(s){ if(i->gone) ch=1; for(struct gone*g=i->gone;g&&!hom;g=g->next){ F.sys++; F.pkg+=pk; if(cb&&!pk) cb(i,g->name,'-',arg); } } }
    if(ch){ for(struct inode*x=d;x->chgs!=ser;x=x->parent){ x->chgs=ser; if(x==root) break; } if(i->type==T_DIR) i->chgs=ser; if(!hom&&!(i->type==T_DIR&&s&&!i->attr)){ F.sys++; F.pkg+=pk; if(cb&&!pk) cb(d,e->name,s?'*':'+',arg); } }
    if(i->type==T_DIR) DOWN(d,i); }
  F.busy=was; return r; }
static void save_tree(struct ms*m){
  u32 ser=++F.serial; root->ins=1; for(struct gone*g=root->gone;g;g=g->next) mrec(m,R_GONE,g->name,0,NULL);
  for(struct inode*d=(root->cur=root->kids,root);!m->err;){ struct dentry*e=d->cur; if(!e){ if(d==root) break; mrec(m,R_END,NULL,0,NULL); d=d->parent; continue; } d->cur=e->next; struct inode*i=e->ino; if(!saved(i)) continue;
    int s=d->ins&&e->sys;
    if(i->type==T_DIR){ if(s&&i->chgs!=F.mser) continue; mrec(m,s?R_IN:R_DIR,e->name,s&&!i->attr?0xffff:i->mode&07777,i); i->ins=s; if(s) for(struct gone*g=i->gone;g;g=g->next) mrec(m,R_GONE,g->name,0,NULL); DOWN(d,i); continue; }
    if(i->type==T_REG){ if(s&&i->base){ if(i->attr) mrec(m,R_ATTR,e->name,i->mode&07777,i); continue; }
      if(i->nlink>1&&i->hid==ser){ mrec(m,R_HARD,e->name,0,i); continue; } i->hid=ser; mrec(m,R_REG,e->name,i->mode&07777,i); mput(m,i->ext,i->nx*sizeof(struct ext)); continue; }
    if(s) continue; mrec(m,i->type==T_LNK?R_LNK:R_FIFO,e->name,i->mode&07777,i); if(i->type==T_LNK) mput(m,i->link,i->size); }
}
// Saving is done in small steps, and between them the lock is free: the other cores (and with one core, the other programs) go on.
// 1: write out changed files  2: write the index, a picture of the tree taken in one moment  3: wait for the disk, then write the cover  4: wait for the disk
// Changes made after the picture belong to the next save. The blocks in the picture must not be used again before that, so "fresh" and "pend" start anew with it
enum { V_NONE, V_DATA, V_INDEX, V_FLUSH, V_COVER };
#define PIECE 8            // Blocks of the index in one step
static void save_end(int e){
  if(e&&S.st>V_DATA){ for(u32 k=0;k<S.hold.n;k++) pl_add(&F.pend[0],S.hold.v[k].blk,S.hold.v[k].n); S.hold.n=S.hold.sum=0; F.chg=1;
    for(u32 k=0;k<S.n;k++) for(u32 b=S.nx[k].blk;b<S.nx[k].blk+S.nx[k].n;b++){ F.map[b>>3]&=~(1<<(b&7)); F.fresh[b>>3]&=~(1<<(b&7)); F.free++; } }
  if(e){ F.since=ticks; if(!F.fail++) kprintf("disk: files could not be saved (%s)\n",e==-ENOSPC?"the disk is full":e==-ENOMEM?"out of memory":"disk error"); } else F.fail=0;
  S.st=V_NONE; S.err=e; S.seq++; }
static int index_room(u64 n){ u64 c=65536; while(c<n) c*=2; if(c>free_pages_count*PGSZ/8) return 0; u8*b=kmalloc(c); if(!b) return 0; kfree(S.buf); S.buf=b; S.cap=c; return 1; }
static int picture(void){   // Everything up to here is in the save
  u32 got; S.n=0; int e=mark(NULL,NULL); if(!e) e=flush_all(0); if(!e&&!S.sup&&!(S.sup=kmalloc(4096))) e=-ENOMEM; if(e) return e;
  struct ms m={.count=1,.buf=S.buf,.cap=S.cap}; save_tree(&m); if(m.len>S.cap&&index_room(m.len+m.len/8)){ m=(struct ms){.count=1,.buf=S.buf,.cap=S.cap}; save_tree(&m); }
  S.nb=m.len/4096+1; for(u32 left=S.nb;left;left-=got){ u32 b=S.n<NMX?balloc(left,&got):0; if(!b){ e=-ENOSPC; goto undo; } S.nx[S.n++]=(struct run){b,got}; }
  S.at=S.k=S.o=0; S.sum=0; S.todo=(m.len+4095)/4096;
  if(m.len<=S.cap) memset(S.buf+m.len,0,S.todo*4096ULL-m.len);
  else { struct ms w={.mx=S.nx,.nmx=S.n}; save_tree(&w); if(w.n&&!w.err) mflush(&w); if((e=w.err)||(e=w.len!=m.len?-EIO:0)) goto undo; S.sum=w.sum; S.at=S.todo; }   // Too little memory to hold it: write it at once
  struct sup*s=S.sup; memset(s,0,sizeof*s); memcpy(s->magic,"LAMFS1",7); s->ver=1; s->start=F.start; s->total=F.total; s->osecs=F.osecs; s->gen=F.gen+1; s->ogen=F.ogen; s->mlen=m.len; s->ra=F.ra; s->rn=F.rn; s->nmx=S.n; s->sys=F.sys; memcpy(s->mx,S.nx,S.n*sizeof*S.nx);
  struct plist t=S.hold; S.hold=F.pend[0]; F.pend[0]=t; memset(F.fresh,0,(F.total+7)/8); F.chg=0; return 0;
undo: for(u32 k=0;k<S.n;k++) bfree(S.nx[k].blk,S.nx[k].n); return e; }
static void save_step(void){
  int e; switch(S.st){
  case V_NONE: S.st=V_DATA; S.left=F.nd/64+2;   // No more rounds than this, or someone who keeps writing would hold it up forever
    /* fall through */
  case V_DATA: F.busy=1; if(F.nd>64&&S.left){ S.left--; u32 n=64; e=flush_some(0,&n); F.busy=0; if(!e) return; F.busy=1; } e=picture(); F.busy=0; if(e) save_end(e); else S.st=V_INDEX; return;
  case V_INDEX: if(S.at<S.todo){ u32 n=MIN(MIN(PIECE,S.todo-S.at),S.nx[S.k].n-S.o); u8*b=S.buf+S.at*4096ULL; S.sum=sum64(b,MIN(n*4096ULL,S.sup->mlen-S.at*4096ULL),S.sum); if(disk_rw(LBA(S.nx[S.k].blk+S.o),b,n*8,2)){ save_end(-EIO); return; } S.at+=n; S.o+=n; if(S.o==S.nx[S.k].n) S.k++,S.o=0; if(S.at<S.todo) return; }
    disk_flush_go(); S.st=V_FLUSH; return;
  case V_FLUSH: if(!disk_flush_done()) return; S.sup->msum=S.sum; S.sup->sum=sum64(S.sup,4088,1); if((e=disk_flush_end())||(e=disk_rw(SUP+(S.sup->gen&1)*8,S.sup,8,2))){ save_end(e); return; } disk_flush_go(); S.st=V_COVER; return;
  case V_COVER: if(!disk_flush_done()) return; if((e=disk_flush_end())){ save_end(e); return; }
    F.gen++; for(u32 k=0;k<F.nmx;k++) pl_add(&S.hold,F.mx[k].blk,F.mx[k].n); memcpy(F.mx,S.nx,S.n*sizeof*S.nx); F.nmx=S.n; F.mb=S.nb;
    for(u32 k=0;k<F.pend[1].n;k++){ struct run*r=&F.pend[1].v[k]; for(u32 b=r->blk;b<r->blk+r->n;b++) F.map[b>>3]&=~(1<<(b&7)); F.free+=r->n; }
    struct plist t=F.pend[1]; t.n=t.sum=0; F.pend[1]=S.hold; S.hold=t; save_end(0); } }
// Save now. wait: others may run meanwhile. Only for callers that are not in the middle of something
static int save(int wait){
  if(F.state==S_LIVE) return 0; if(!F.on) return -EIO; if(F.busy) return 0; u32 want=S.seq+(S.st>V_DATA?2:1);   // One that is on its way already may miss the last changes
  for(;;){ save_step(); if((i32)(S.seq-want)>=0) return S.err; if(!wait) continue; if(S.st>=V_FLUSH&&!disk_flush_done()){ current->hot=0; schedule(); } krelax(); } }
int fs_commit(void){ return save(0); }
void fs_tick(int idle){ if(F.on&&!F.busy&&(S.st||(F.chg&&ticks-F.since>=(F.fail?3000:idle?300:1000)))) save_step(); }   // Save 3 seconds after a change (10 seconds when busy)

// ---- Loading ----
struct rd { struct sup*s; u64 pos,sum; u32 n,at; int err; };   // n: size of the current chunk at: position in it
static int rchunk(struct rd*r){
  if(r->pos>=r->s->mlen) return r->err=-EIO; u32 n=MIN(r->s->mlen-r->pos,CHUNK),b=(n+4095)/4096,skip=r->pos/4096,got=0;
  for(u32 k=0;k<r->s->nmx&&got<b;k++){ struct run*m=&r->s->mx[k]; if(skip>=m->n){ skip-=m->n; continue; } u32 t=MIN(b-got,m->n-skip); if(disk_rw(r->s->start+(m->blk+skip)*8,F.bb+got*4096,t*8,0)) return r->err=-EIO; got+=t; skip=0; }
  if(got<b) return r->err=-EIO; memset(F.bb+n,0,b*4096-n); r->sum=sum64(F.bb,n,r->sum); r->pos+=n; r->n=n; r->at=0; return 0; }
static int rget(struct rd*r,void*d,u64 n){ u8*o=d; while(n){ if(r->at==r->n&&rchunk(r)) return -1; u32 t=MIN(n,r->n-r->at); memcpy(o,F.bb+r->at,t); r->at+=t; o+=t; n-=t; } return 0; }
static int sup_ok(struct sup*s){ if(memcmp(s->magic,"LAMFS1",7)||s->sum!=sum64(s,4088,1)||s->nmx>NMX||s->total<64||s->start<2048||s->ra>s->total||s->rn>s->total-s->ra) return 0; for(u32 k=0;k<s->nmx;k++) if(!s->mx[k].blk||s->mx[k].blk>=s->total||s->mx[k].n>s->total-s->mx[k].blk) return 0; return 1; }
static int intact(struct sup*s){ struct rd r={.s=s}; while(r.pos<s->mlen) if(rchunk(&r)) return 0; return r.sum==s->msum; }
static int take(u32 b,u32 n,int old){   // Mark a block found in the index as used. old: blocks used only by the previous generation are kept until the next save
  if(!b||b>=F.total||n>F.total-b||!n) return -1; for(;n--;b++){ if(bget(F.map,b)){ if(old) continue; return -1; } F.map[b>>3]|=1<<(b&7); F.free--; if(old) pl_add(&F.pend[1],b,1); } return 0; }
static struct dentry*sysent(struct inode*d,const char*n){ for(struct dentry*e=d->kids;e&&e->sys;e=e->next) if(!strcmp(e->name,n)) return e; return NULL; }
// how: 0=everything 1=only /home 2=only find the blocks in use (previous generation)
#define OWN(i) ((i)->uid=q.own&0xffff,(i)->gid=q.own>>16)
static int load(struct sup*s,int how){
  struct rd r={.s=s}; struct inode*d=root; u32 off=0; static struct { u32 id; struct inode*i; } *h; u32 nh=0,ch=0; struct rec q; char nm[256]; int bad=0;
  while(!bad&&(r.pos<s->mlen||r.at<r.n)){
    if(rget(&r,&q,sizeof q)||rget(&r,nm,q.nlen)){ bad=1; break; } nm[q.nlen]=0; int skip=off||how==2;
    if(!skip&&how==1&&d==root&&strcmp(nm,"home")) skip=1; struct dentry*o=skip||q.type==R_END?NULL:sysent(d,nm); struct inode*i=NULL;
    switch(q.type){
    case R_END: if(off) off--; else if(how!=2){ if(d==root) bad=1; else { d->mtime=d->bsz; d->bsz=0; d=d->parent; } } continue;
    case R_GONE: if(o) dir_del(d,nm); continue;
    case R_ATTR: if(o&&o->ino->type==T_REG){ o->ino->mode=q.mode|T_REG<<12; OWN(o->ino); o->ino->attr=1; } continue;
    case R_DIR: case R_IN: if(skip){ off++; continue; }
      if(o&&o->ino->type==T_DIR){ i=o->ino; if(q.mode!=0xffff){ i->mode=q.mode|T_DIR<<12; OWN(i); i->attr=1; } i->bsz=q.mtime; d=i; continue; }
      i=inode_new(T_DIR,q.mode==0xffff?0755:q.mode); if(!i){ bad=1; continue; } OWN(i); if(o) dir_del(d,nm); dir_add(d,nm,i); i->bsz=q.mtime; iput(i); d=i; continue;
    case R_REG: if(q.nx>F.total){ bad=1; continue; }
      if(how==2){ struct ext x; for(u32 k=0;k<q.nx&&!bad;k++) if(rget(&r,&x,sizeof x)||take(x.blk,x.n,1)) bad=1; continue; }
      if(!(i=inode_new(T_REG,q.mode))){ bad=1; continue; } if(q.nx&&!(i->ext=kmalloc(q.nx*sizeof(struct ext)))){ iput(i); bad=1; continue; } i->cx=q.nx; i->size=q.size;
      for(u32 k=0;k<q.nx&&!bad;k++){ struct ext x; if(rget(&r,&x,sizeof x)||take(x.blk,x.n,0)||(k&&x.at<i->ext[k-1].at+i->ext[k-1].n)||x.at+x.n>PGUP(q.size)>>12) bad=1; else i->ext[i->nx++]=x; } break;
    case R_HARD: if(how==2) continue; for(u32 k=0;k<nh;k++) if(h[k].id==q.id) i=iget(h[k].i); if(!i) continue; break;
    case R_LNK: { char*l=q.size<4096?kmalloc(q.size+1):NULL; if(!l||rget(&r,l,q.size)||(!skip&&!(i=inode_new(T_LNK,0777)))){ kfree(l); bad=1; continue; } if(skip){ kfree(l); continue; } i->link=l; i->size=q.size; break; }
    case R_FIFO: if(skip) continue; if(!(i=inode_new(T_FIFO,q.mode))){ bad=1; continue; } break;
    default: bad=1; continue; }
    if(q.type!=R_HARD&&!skip&&i) OWN(i);
    if(q.type==R_REG&&q.id){ if(nh==ch){ u32 c=ch?ch*2:32; void*v=kmalloc(c*sizeof*h); if(!v){ iput(i); bad=1; continue; } memcpy(v,h,nh*sizeof*h); kfree(h); h=v; ch=c; } h[nh].id=q.id; h[nh++].i=iget(i); }
    if(o&&q.type==R_REG&&o->ino->type==T_REG){ o->ino->nlink--; iput(o->ino); o->ino=iget(i); i->nlink++; i->mtime=q.mtime; iput(i); continue; }   // A system file that was changed
    if(!skip){ if(o) dir_del(d,nm); if(dir_add(d,nm,i)) bad=1; if(q.type!=R_HARD) i->mtime=q.mtime; } iput(i); }
  for(u32 k=0;k<nh;k++) iput(h[k].i); kfree(h); h=NULL; F.chg=0; return bad||r.err?-1:0; }

// ---- Reads the old format, up to 0.3 (all of /home written to 2 halves). The mark still has the old name KasaneOS ----
struct ohdr { char magic[8]; u64 gen,len,sum; }; struct orec { u32 type,mode,plen,pad; u64 size,mtime; };
static u64 old_load(u32 lba,u32 secs,const char*to,u64 after,int*half){   // If there is a generation newer than after, read it to below to. Returns the generation (0=none)
  struct ohdr h[2]; u64 max=secs/2*512ULL; for(int s=0;s<2;s++){ if(disk_rw(lba+s*(secs/2),F.bb,1,0)) return 0; memcpy(&h[s],F.bb,sizeof h[s]); if(memcmp(h[s].magic,"KASANE1",8)||h[s].len>max-512||h[s].gen<=after) h[s].gen=0; }
  for(int t=0;t<2;t++){ int s=h[0].gen>h[1].gen?0:1; if(!h[s].gen) return 0; struct inode*f=inode_new(T_REG,0); u8*c=kmalloc(CHUNK); if(!f||!c) return 0; f->vol=1; int bad=0; u64 sum=0xcbf29ce484222325ULL,len=h[s].len;
    for(u64 o=0;o<len&&!bad;o+=CHUNK){ u32 n=MIN(CHUNK,len-o); if(disk_rw(lba+s*(secs/2)+1+o/512,c,(n+511)/512,0)||inode_write(f,c,o,n)!=(i64)n){ bad=1; break; } for(u32 k=0;k<n;k++) sum=(sum^c[k])*0x100000001b3ULL; }
    kfree(c);
    if(bad||sum!=h[s].sum){ kprintf("disk: older files, copy %d is damaged, trying the other one\n",s); h[s].gen=0; iput(f); continue; }
    char*p=kmalloc(1400),*lk=kmalloc(4097); u8*x=kmalloc(4096); int l=ksnprintf(p,300,"%s/",to); put_file(p,T_DIR,0755,NULL);
    for(u64 o=0;o+sizeof(struct orec)<=len;){ struct orec r; inode_read(f,&r,o,sizeof r); o+=sizeof r; u32 pl=MIN(r.plen,1000); inode_read(f,p+l,o,pl); p[l+pl]=0; o+=r.plen; struct inode*i;
      if(r.type==T_LNK){ memset(lk,0,4097); inode_read(f,lk,o,MIN(r.size,4096)); put_file(p,T_LNK,0777,lk); }
      else { put_file(p,r.type,r.mode,NULL); if(!namei(root,p,0,&i)){ if(r.type==T_REG) for(u64 q=0;q<r.size;q+=PGSZ){ u64 k=MIN(PGSZ,r.size-q); inode_read(f,x,o+q,k); inode_write(i,x,q,k); } i->mtime=r.mtime; iput(i); } }
      o+=r.size; }
    kfree(p); kfree(lk); kfree(x); iput(f); if(half) *half=s; return h[s].gen; }
  return 0; }

// ---- Setup ----
static u32 disk_blocks(void){   // Size that may be used. To the end of the disk if there are no other partitions (the small one for UEFI, before the first system, does not count)
  u32 n=F.osecs/8; if(disk_rw(0,F.bb,1,0)) return n; u32*q=(void*)(F.bb+470); int esp=F.bb[466]==0xef&&q[0]<2048&&q[0]+q[1]<=2048; for(int k=esp?478:462;k<510;k++) if(F.bb[k]) return n; if(hda_secs<=F.start) return n; return MAX(n,MIN((hda_secs-F.start)/8,1u<<24)); }
static void set_part(void){ if(disk_rw(0,F.bb,1,0)) return; u32*z=(void*)(F.bb+458),w=F.start+F.total*8-z[-1]; if(F.bb[450]==0x83&&*z<w){ *z=w; disk_rw(0,F.bb,1,1); } }   // Set the partition table to the same size
static int maps(void){ kfree(F.map); kfree(F.fresh); F.map=kmalloc((F.total+7)/8); F.fresh=kmalloc((F.total+7)/8); if(!F.map||!F.fresh) return -ENOMEM; F.map[0]=1; F.free=F.total-1; for(u32 b=F.ra;b<F.ra+F.rn;b++) if(!bget(F.map,b)){ F.map[b>>3]|=1<<(b&7); F.free--; } return 0; }
static int other_old(void){ struct uhdr*h=(void*)F.bb; if(disk_rw(BOOT->slot_lba[BOOT->slot^1],h,1,0)) return 1; return !memcmp(h->magic,"LAMUPD1",8)&&h->fs<1; }   // Does the other slot hold a version that does not know this format
static void stage2_area(u32 lba,u32 secs){ u32*w=(void*)(F.bb+24); if(disk_rw(1,F.bb,1,0)||(w[0]==lba&&w[1]==secs)||w[0]<2048) return; w[0]=lba; w[1]=secs; disk_rw(1,F.bb,1,1); }
// The half kept back for the old version. As long as that version is on the disk, it is shown only this half (because it overwrites everything)
static void sandbox(void){
  if(!F.rn||!F.on) return; u32 lba=LBA(F.ra),secs=F.rn*8;
  if(other_old()){ stage2_area(lba,secs); return; }
  memset(F.bb,0,512); if(disk_rw(lba,F.bb,1,1)||disk_rw(lba+secs/2,F.bb,1,1)) return; for(u32 b=MAX(F.ra,1);b<F.ra+F.rn;b++) F.map[b>>3]&=~(1<<(b&7)); F.free+=F.rn-!F.ra; F.rn=0; stage2_area(F.start,F.osecs); F.chg=1; }
static void begin(void){   // A disk used for the first time, or taken over from an old version
  if(!F.map){ F.start=BOOT->data_lba; F.osecs=BOOT->data_secs; F.total=disk_blocks(); if(F.oldhalf<0&&other_old()) F.oldhalf=0; F.ra=F.oldhalf==1?F.osecs/16:0; F.rn=F.oldhalf>=0?F.osecs/16:0; if(maps()){ F.state=S_FULL; return; } F.hint=F.ra+F.rn; }
  F.on=1; F.nd=0; struct inode*i=F.list; if(i) do { if(!i->vol) F.nd+=i->nd; i=i->ln; } while(i!=F.list);
  if(fs_commit()||fs_commit()){ F.on=0; F.state=S_FULL; F.nd=0; kprintf("disk: /home could not be moved to the new format. The old copy is kept.\nMake /home smaller, then type: sync\n"); return; }
  F.state=S_OK; set_part(); sandbox(); }
static void req_put(u32 tries,u32 want){ memset(F.bb,0,512); struct req*q=(void*)F.bb; memcpy(q->magic,"LAMREQ1",8); q->tries=tries; q->want=want; disk_rw(REQ,q,1,1); }
void fs_req_safe(void){ if(F.bb) req_put(0,2); }
int fs_boot_disk(void){   // Can the slot we booted from be read over IDE. If so, system files need not stay in memory
  F.bb=kmalloc(CHUNK); if(!F.bb) panic("memory too small"); if(BOOT->flags&BF_LIVE){ F.state=S_LIVE; return 0; }
  if(hda_match(BOOT->slot_lba[BOOT->slot],BOOTHDR,F.bb)){ kprintf("disk: no disk found, files will be LOST at power off\n"); BOOT->data_secs=0; F.state=S_NONE; return 0; } return 1; }
static void mount_(void){
  if(F.state) return; struct sup*s=kmalloc(8192); struct req q; if(!s) panic("memory too small"); int ok[2],c=-1; if(disk_rw(SUP,s,16,0)||disk_rw(REQ,F.bb,1,0)) goto bad; memcpy(&q,F.bb,sizeof q); if(memcmp(q.magic,"LAMREQ1",8)) q.tries=q.want=0;
  for(int k=0;k<2;k++) ok[k]=sup_ok(&s[k])&&s[k].start+s[k].total*8ULL<=hda_secs; if(ok[0]||ok[1]){ c=ok[1]&&(!ok[0]||s[1].gen>s[0].gen); if(s[c].ver!=1){ F.state=S_NEWER; goto msg; } if(!intact(&s[c])){ kprintf("disk: the newest save is damaged, going back one\n"); ok[c]=0; c^=1; if(!ok[c]||!intact(&s[c])) goto bad; } }
  if(c<0){ int used=0; for(int k=0;k<2;k++) if(!memcmp(s[k].magic,"LAMFS1",7)) used++; if(used==2) goto bad;   // Only one of them: the very first save was cut off
    kfree(s); F.oldhalf=-1; F.ogen=old_load(BOOT->data_lba,BOOT->data_secs,"home",0,&F.oldhalf); if(BOOT->flags&BF_TRIAL) F.state=S_WAIT; else begin(); return; }
  F.start=s[c].start; F.total=s[c].total; F.osecs=s[c].osecs; F.gen=s[c].gen; F.ogen=s[c].ogen; F.ra=s[c].ra; F.rn=s[c].rn; F.sys=s[c].sys; F.nmx=s[c].nmx; F.mb=s[c].mlen/4096+1; memcpy(F.mx,s[c].mx,sizeof F.mx); u32 grow=disk_blocks(); if(grow>F.total) F.total=grow; else grow=0;
  if(maps()) goto bad; for(u32 k=0;k<F.nmx;k++) if(take(F.mx[k].blk,F.mx[k].n,0)) goto bad;
  int how=q.want==1; if((F.sys&&q.tries>=2)||q.want==2||(BOOT->flags&BF_EFI?BOOT->flags&BF_ONCE:*(volatile u8*)P2V(0x417)&3)){ how=1; F.state=S_SAFE; }   // 0x417: the Shift keys as the BIOS remembers them
  if(load(&s[c],how)) goto bad; if(ok[c^1]&&s[c^1].gen+1==F.gen&&F.state!=S_SAFE&&intact(&s[c^1])){ for(u32 k=0;k<s[c^1].nmx;k++) take(s[c^1].mx[k].blk,s[c^1].mx[k].n,1); load(&s[c^1],2); }
  kfree(s); if(F.state==S_SAFE){ if(q.tries||q.want==2) req_put(0,q.want==1); goto msg; }
  F.on=1; if(grow) F.chg=1; set_part(); if(q.want==1){ F.chg=1; if(!fs_commit()) req_put(0,0); kprintf("disk: system files are back to the original. /home was kept.\n"); } else if(F.sys) req_put(F.tries=q.tries+1,0);
  if(F.rn){ u64 g=old_load(LBA(F.ra),F.rn*8,"home/older-version",F.ogen,NULL); if(g){ F.ogen=g; F.chg=1; kprintf("disk: files saved by the older version are in /home/older-version\n"); if(fs_commit()) return; } }
  sandbox(); return;
bad: F.state=S_BAD; kfree(s);
msg: if(F.state==S_SAFE) kprintf("\n\x1b[1;33mSafe start:\x1b[0m your changes to system files are not used, and nothing is saved until you reboot.\nTo undo those changes for good and keep /home, type: disk reset\n\n");
  else kprintf("\ndisk: the saved files cannot be read (%s). Nothing will be written to the disk.\nTo erase them and start again, type: disk erase\n\n",sname[F.state]); }
// What the installer asked for (the first user and so on) waits in one sector. It becomes /etc/setup, and init does it. Cleared only once that file is safely on the disk
#define SETUP 81
void fs_mount(void){
  mount_(); if(!F.on||disk_rw(SETUP,F.bb,1,0)||memcmp(F.bb,"LAMSET1\n",8)) return; char t[505]; memcpy(t,F.bb+8,504); t[504]=0; put_file("etc/setup",T_REG,0600,NULL); struct inode*i; if(namei(root,"etc/setup",0,&i)) return; int n=strlen(t),ok=inode_write(i,t,0,n)==n; iput(i); F.chg=1;
  if(ok&&!fs_commit()){ memset(F.bb,0,512); disk_rw(SETUP,F.bb,1,1); } }
void fs_confirm(void){ if(F.state==S_WAIT) begin(); }
int fs_sync(void){ if(F.state==S_FULL) begin(); return save(1); }
void fs_good(void){ if(F.good) return; F.good=1; if(F.tries) req_put(F.tries=0,0); }   // Got as far as waiting for input = the start is complete
u64 fs_free(u64*total){ if(!F.on) return 0; *total=F.total; u32 u=F.nd+reserve(),p=F.pend[0].sum+F.pend[1].sum+S.hold.sum,k=2*F.mb+2,f=F.free+(p>k?p-k:0); return f>u?f-u:0; }   // p: deleted, but still used by the previous save. room() frees it when space runs low
int fs_info(char*b,int n){ u64 t=0,f=fs_free(&t); if(F.on) mark(NULL,NULL); return ksnprintf(b,n,"state %s\ntotal %lu\nfree %lu\nchanged %u\nunsaved %d\nsaves %lu\nkept %u\npackages %u\n",sname[F.state],t*4,f*4,F.sys-F.pkg,F.chg||S.st,F.gen,F.rn*4,F.pkg); }
struct chg { char*b; int n,max; }; static void add_chg(struct inode*d,const char*nm,int how,void*a){ struct chg*c=a; if(c->n>c->max-1400) return; c->b[c->n]=how; c->b[c->n+1]=' '; int l=inode_path(d,c->b+c->n+2,1000); if(l<0) return; int k=c->n+2+l-1; if(k>c->n+3) c->b[k++]='/'; strcpy(c->b+k,nm); k+=strlen(nm); c->b[k++]='\n'; c->n=k; }
int fs_changes(char*b,int max){ struct chg c={b,0,max}; mark(add_chg,&c); return c.n; }
int fs_cmd(const char*s){
  if(F.state==S_LIVE||F.state==S_NONE) return -ENODEV; if(!strncmp(s,"safe",4)){ req_put(0,2); F.tries=0; return 0; } if(!strncmp(s,"reset",5)){ if(F.state!=S_OK&&F.state!=S_SAFE) return -EIO; req_put(0,1); F.tries=0; return 0; }
  if(!strncmp(s,"erase",5)){ if(F.lent) return -EBUSY; if(F.on) fs_commit(); F.on=0; F.state=S_BAD; memset(F.bb,0,CHUNK); u32 a=F.start?F.start:BOOT->data_lba,n=F.osecs?F.osecs:BOOT->data_secs; disk_rw(a,F.bb,1,1); disk_rw(a+n/2,F.bb,1,1); return disk_rw(SUP,F.bb,REQ+1-SUP,1); } return -EINVAL; }
