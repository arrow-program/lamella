// Shared memory by number (shmget and so on). Programs with windows hand their pictures to the X11 server with it, without copying
#include "k.h"
static struct seg { int id,key,rm; struct inode*i; u32 uid,mode; u64 size; } S[256]; static int next=1;
static struct seg*seg(int id){ for(int k=0;k<256;k++) if(S[k].i&&S[k].id==id) return &S[k]; return NULL; }
static int may(struct seg*s,int w){ struct task*t=current; return !t->euid||(t->euid==s->uid?s->mode>>6:s->mode)&(w?2:4); }
void shm_sweep(void){ static int any; int n=0; for(int k=0;k<256;k++) if(S[k].i){ n++; if(S[k].rm&&S[k].i->refs==1){ struct inode*i=S[k].i; S[k].i=NULL; iput(i); } } any=n; (void)any; }   // Removed, and nobody has it open any more
i64 shm_get(int key,u64 size,int fl){
  shm_sweep(); if(key) for(int k=0;k<256;k++) if(S[k].i&&S[k].key==key&&!S[k].rm){ if((fl&03000)==03000) return -EEXIST; if(!may(&S[k],0)) return -EACCES; return size>S[k].size?-EINVAL:S[k].id; }
  if(key&&!(fl&01000)) return -ENOENT; if(!size||size>1ULL<<32) return -EINVAL; for(int k=0;k<256;k++) if(!S[k].i){ struct inode*i=inode_new(T_REG,0600); if(!i) return -ENOMEM; i->size=PGUP(size); i->vol=1; S[k]=(struct seg){next++,key,0,i,current->euid,fl&0777,size}; if(next<=0) next=1; return S[k].id; } return -ENOSPC; }
i64 shm_at(int id,u64 at,int fl){ struct seg*s=seg(id); int ro=fl&010000; if(!s) return -EINVAL; if(!may(s,!ro)) return -EACCES; if(at&4095){ if(!(fl&020000)) return -EINVAL; at&=~4095ULL; } return mm_map(current->mm,at,PGUP(s->size),PROT_R|(ro?0:PROT_W),MAP_SHARED|(at?(fl&040000?MAP_FIXED:MAP_NOREPLACE):0)|(ro?MAP_RO:0),s->i,0,0); }
i64 shm_dt(u64 at){ struct vma*v=mm_find(current->mm,at); if(!v||v->start!=at||!v->ino) return -EINVAL; for(int k=0;k<256;k++) if(S[k].i==v->ino){ int e=mm_unmap(current->mm,at,at+PGUP(S[k].size)); shm_sweep(); return e; } return -EINVAL; }
i64 shm_ctl(int id,int cmd,u64 u){
  struct seg*s=seg(id); cmd&=255; if(!s) return -EINVAL; int own=!current->euid||current->euid==s->uid;
  if(cmd==0){ if(!own) return -EPERM; s->rm=1; s->key=0; shm_sweep(); return 0; } if(cmd==1) return own?0:-EPERM; if(cmd!=2) return -EINVAL; if(!may(s,0)) return -EACCES;
  u64 b[14]={0}; u32*w=(void*)b; w[0]=s->key; w[1]=w[3]=s->uid; w[5]=s->mode|(s->rm?01000:0); b[6]=s->size; b[11]=s->i->refs-1; return copy_to_user(u,b,sizeof b); }
