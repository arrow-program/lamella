// System calls with the same numbers and meaning as Linux x86-64
#include "k.h"
#define FD(n) struct file*f=getf(n); if(!f) return -EBADF
#define PATH(var,u) char*var=pathbuf(); { i64 e_=str_from_user(var,u,4096); if(e_<0){ kfree(var); return e_; } }
#define CWD current->files->cwd
extern i64 wall_adj;
static char*pathbuf(void){ char*p=kmalloc(4096); if(!p) panic("out of memory"); return p; }
static struct file*getf(u32 n){ return n<(u32)current->files->n?current->files->fd[n]:NULL; }
static int dirfd(i64 fd,const char*p,struct inode**d){ if(*p=='/'||(int)fd==-100){ *d=CWD; return 0; } struct file*f=getf((u32)fd); if(!f) return -EBADF; if(!f->ino||(f->ino->type!=T_DIR&&*p)) return -ENOTDIR; *d=f->ino; return 0; }
struct stat { u64 dev,ino,nlink; u32 mode,uid,gid,pad; u64 rdev; i64 size,blksize,blocks; u64 t[6]; i64 un[3]; };
static u32 rdev(struct inode*i){ switch(i->dev){ case DEV_NULL: return 0x103; case DEV_ZERO: return 0x105; case DEV_FULL: return 0x107; case DEV_RANDOM: return 0x108; case DEV_TTY: return 0x500; case DEV_CONS: return 0x501; case DEV_PTMX: return 0x502; case DEV_PTS: return 0x8800|i->pid; } return 0xf000|i->dev; }   // Device numbers are the same as in Linux (daemon() of glibc and others check them)
static void fill(struct stat*s,struct inode*i){ memset(s,0,sizeof*s); s->dev=1; s->ino=i->num; s->nlink=i->nlink; if(i->proc==4){ struct task*t=find_task(i->pid); s->nlink=2+(t?t->leader->live:0); } s->mode=i->mode; s->uid=i->uid; s->gid=i->gid; s->size=i->size; s->blksize=4096; s->blocks=(i->size+511)/512; if(i->type==T_CHR) s->rdev=rdev(i); for(int k=0;k<6;k+=2) s->t[k]=i->mtime/1000000000,s->t[k+1]=i->mtime%1000000000; }
static i64 stat_out(u64 u,struct inode*i){ struct stat s; fill(&s,i); return copy_to_user(u,&s,sizeof s); }
static i64 fstat_(struct file*f,u64 u){ if(f->ino) return stat_out(u,f->ino); struct stat s; memset(&s,0,sizeof s); s.mode=0010600; s.nlink=1; s.blksize=4096; return copy_to_user(u,&s,sizeof s); }
static i64 statat(i64 fd,u64 up,u64 u,int fl){
  PATH(p,up); if(!*p&&(fl&0x1000)){ kfree(p); if((int)fd==-100) return stat_out(u,CWD); FD((u32)fd); return fstat_(f,u); }
  struct inode*d,*i; int r=dirfd(fd,p,&d); if(!r) r=namei(d,p,!(fl&0x100),&i); kfree(p); if(r) return r; r=stat_out(u,i); iput(i); return r;
}
static i64 openat(i64 fd,u64 up,int fl,u32 m){ PATH(p,up); struct inode*d; i64 r=dirfd(fd,p,&d); if(!r) r=sys_open(d,p,fl,m); kfree(p); return r; }
static i64 mk(i64 fd,u64 up,int type,u32 mode,const char*link){
  PATH(p,up); struct inode*d,*par,*i; char last[256]; int r=dirfd(fd,p,&d); if(!r) r=nameip(d,p,&par,last); kfree(p); if(r) return r;
  if(par->proc||(perm(par,3)&&!((i=dir_find(par,last))&&(iput(i),1)))){ iput(par); return -EACCES; } if((i=dir_find(par,last))){ iput(i); iput(par); return -EEXIST; }
  i=inode_new(type,type==T_LNK?0777:mode&07777&~current->files->umask); if(!i){ iput(par); return -ENOMEM; } if(par->mode&02000){ i->gid=par->gid; if(type==T_DIR) i->mode|=02000; } if(link){ i->link=kmalloc(strlen(link)+1); strcpy(i->link,link); i->size=strlen(link); } r=dir_add(par,last,i); iput(i); iput(par); return r;
}
static i64 unlinkat(i64 fd,u64 up,int fl){
  PATH(p,up); struct inode*d,*par,*i; char last[256]; int r=dirfd(fd,p,&d); if(!r) r=nameip(d,p,&par,last); kfree(p); if(r) return r==-EEXIST?-EBUSY:r;
  i=par->proc?NULL:dir_find(par,last); if(!i){ iput(par); return -ENOENT; }
  if(fl&0x200){ if(i->type!=T_DIR) r=-ENOTDIR; else if(i->kids) r=-ENOTEMPTY; else if(i->proc) r=-EBUSY; } else if(i->type==T_DIR) r=-EISDIR;
  if(!r) r=can_del(par,i); if(!r) r=dir_del(par,last); iput(i); iput(par); return r;
}
static i64 renameat(i64 f1,u64 u1,i64 f2,u64 u2){
  PATH(p,u1); PATH(q,u2); struct inode*d,*a=NULL,*b=NULL,*i=NULL,*o=NULL; char l1[256],l2[256]; int r=dirfd(f1,p,&d); if(!r) r=nameip(d,p,&a,l1); if(!r) r=dirfd(f2,q,&d); if(!r) r=nameip(d,q,&b,l2); kfree(p); kfree(q);
  if(!r&&(a->proc||b->proc)) r=-EACCES; if(!r&&!(i=dir_find(a,l1))) r=-ENOENT;
  if(!r&&i->type==T_DIR) for(struct inode*x=b;;x=x->parent){ if(x==i){ r=-EINVAL; break; } if(x==root||!x->parent) break; }
  if(!r) r=can_del(a,i); if(!r) r=perm(b,3); if(!r&&i->type==T_DIR&&a!=b) r=perm(i,2); if(!r&&(o=dir_find(b,l2))&&o!=i) r=can_del(b,o); if(!r&&o==i) goto out; if(!r) r=fs_move(i,b->vol);   // Check first. On failure nothing is changed
  if(!r&&o){ if(o->type==T_DIR&&i->type!=T_DIR) r=-EISDIR; else if(o->type!=T_DIR&&i->type==T_DIR) r=-ENOTDIR; else if(o->type==T_DIR&&o->kids) r=-ENOTEMPTY; else dir_del(b,l2); }
  if(!r){ dir_del(a,l1); r=dir_add(b,l2,i); }
out: iput(a); iput(b); iput(i); iput(o); return r;
}
static i64 linkat(i64 f1,u64 u1,i64 f2,u64 u2){
  PATH(p,u1); PATH(q,u2); struct inode*d,*i=NULL,*b=NULL,*o; char l[256]; int r=dirfd(f1,p,&d); if(!r) r=namei(d,p,0,&i); if(!r) r=dirfd(f2,q,&d); if(!r) r=nameip(d,q,&b,l); kfree(p); kfree(q);
  if(!r&&i->type==T_DIR) r=-EPERM; if(!r&&b->proc) r=-EACCES; if(!r&&(o=dir_find(b,l))){ iput(o); r=-EEXIST; } if(!r) r=perm(b,3); if(!r&&!owns(i)&&(i->type!=T_REG||(i->mode&06000)||perm(i,6))) r=-EPERM; if(!r) r=fs_move(i,b->vol); if(!r) r=dir_add(b,l,i); iput(i); iput(b); return r;
}
static i64 readlinkat(i64 fd,u64 up,u64 u,u64 n){ PATH(p,up); struct inode*d,*i; if(!strncmp(p,"/proc/self/fd/",14)){ char b[256]; int l=fd_link(p,b,256); kfree(p); if(l<0) return l; l=MIN((u64)l,n); return copy_to_user(u,b,l)?-EFAULT:l; } int r=dirfd(fd,p,&d); if(!r) r=namei(d,p,0,&i); kfree(p); if(r) return r; if(i->type!=T_LNK){ iput(i); return -EINVAL; } n=MIN(n,strlen(i->link)); r=copy_to_user(u,i->link,n); iput(i); return r?r:(i64)n; }
static int set_mode(struct inode*i,u32 m){ if(!owns(i)) return -EPERM; if(current->fsuid&&!in_group(i->gid)) m&=~02000; i->mode=(i->mode&~07777)|(m&07777); i->attr=1; fs_touch(i); return 0; }
static int set_owner(struct inode*i,u32 u,u32 g){   // ~0 = leave as it is
  if((u!=~0u&&u>65535)||(g!=~0u&&g>65535)) return -EINVAL; if(current->fsuid&&((u!=~0u&&u!=i->uid)||!owns(i)||(g!=~0u&&g!=i->gid&&!in_group(g)))) return -EPERM; if(u!=~0u) i->uid=u; if(g!=~0u) i->gid=g; if(i->type==T_REG) i->mode&=~(04000|((i->mode&010)?02000:0)); i->attr=1; fs_touch(i); return 0; }
static i64 with(i64 fd,u64 up,int op,u64 a,int nofollow){ // 0=access 1=chmod 2=utime 3=truncate 4=chdir 5=chown (user | group<<32) 6=utime to now
  PATH(p,up); struct inode*d,*i; u32 fu=current->fsuid,fg=current->fsgid; if(!op) current->fsuid=current->uid,current->fsgid=current->gid; int r=dirfd(fd,p,&d); if(!r) r=namei(d,p,!nofollow,&i); kfree(p); if(!r&&!op){ r=perm(i,a&7); iput(i); } if(!op){ current->fsuid=fu; current->fsgid=fg; return r; } if(r) return r;   // access looks with the real user
  switch(op){ case 1: r=set_mode(i,a); break; case 5: r=set_owner(i,a,a>>32); break; case 6: if(!owns(i)&&(r=perm(i,2))) break; i->mtime=wall_ns(); fs_touch(i); break;
  case 2: if(!owns(i)){ r=-EPERM; break; } i->mtime=a; fs_touch(i); break; case 3: if(i->type!=T_REG||i->proc) r=-EINVAL; else if(!(r=perm(i,2))) r=inode_trunc(i,a); break;
  case 4: if(i->type!=T_DIR) r=-ENOTDIR; else if(!(r=perm(i,1))) { iput(CWD); CWD=i; return 0; } break; }
  iput(i); return r;
}
static i64 utimens(i64 fd,u64 up,u64 ts,int fl){
  u64 t[4],w=wall_ns(); if(ts){ if(copy_from_user(t,ts,32)) return -EFAULT; if(t[3]==0x3ffffffe){ return 0; } if(t[3]!=0x3fffffff) w=t[2]*1000000000+t[3]; }
  if(!up){ FD((u32)fd); if(f->ino){ if(!owns(f->ino)&&(ts||perm(f->ino,2))) return -EPERM; f->ino->mtime=w; fs_touch(f->ino); } return 0; } return with(fd,up,ts?2:6,w,fl&0x100);
}
static i64 dupfd(struct file*f,u64 min,int ce){ struct files*fs=current->files; if(min>=NFD) return -EINVAL; u32 i=min; while(i<(u32)fs->n&&fs->fd[i]) i++; int e=fd_room(fs,i+1); if(e) return e; fs->fd[i]=f; fs->cloexec[i]=ce; f->refs++; return i; }
static i64 dup3(u64 a,u64 b,int fl){ FD(a); a=(u32)a; b=(u32)b; if(b>=NFD) return -EBADF; if(a==b) return -EINVAL; int e=fd_room(current->files,b+1); if(e) return e; struct file*o=current->files->fd[b]; f->refs++; current->files->fd[b]=f; current->files->cloexec[b]=!!(fl&02000000); if(o) file_put(o); return b; }
static i64 closefd(u64 n){ FD(n); current->files->fd[n]=NULL; file_put(f); return 0; }
// Hold a reference during the call, so that it is safe even if another thread closes the file while we wait
static i64 rw(u64 n,u64 u,u64 len,i64 off,int w){ FD(n); f->refs++; i64 r=w?file_write(f,u,len,off):file_read(f,u,len,off); file_put(f); return r; }
static i64 rwv(u64 n,u64 iov,u64 cnt,i64 off,int w){ i64 t=0; if(cnt>1024) return -EINVAL; for(u64 k=0;k<cnt;k++){ u64 v[2]; if(copy_from_user(v,iov+k*16,16)) return -EFAULT; if(!v[1]) continue; i64 r=rw(n,v[0],v[1],off<0?off:off+t,w); if(r<0) return t?t:r; t+=r; if((u64)r<v[1]) break; } return t; }
static i64 seek(u64 n,i64 o,int wh){ FD(n); if(f->pipe||f->tty||f->sk||f->ux||(f->ino->dev==DEV_TTY||f->ino->dev==DEV_CONS)) return -ESPIPE; i64 b=wh==0?0:wh==1?(i64)f->pos:wh==2?(i64)f->ino->size:-1; if(b<0||wh>2||b+o<0) return -EINVAL; return f->pos=b+o; }
static i64 sendfile(u64 o,u64 i,u64 uoff,u64 n){
  struct file*in=getf(i),*out=getf(o); if(!in||!out||(in->flags&3)==1||!(out->flags&3)) return -EBADF; if(!in->ino||in->ino->type!=T_REG||in->text) return -EINVAL; u64 pos=in->pos,t=0; if(uoff&&copy_from_user(&pos,uoff,8)) return -EFAULT;
  if(out->pipe||out->ino->type!=T_REG) return -EINVAL; u8*b=kmalloc(4096);   // Otherwise the caller switches to read/write
  while(t<n){ i64 r=inode_read(in->ino,b,pos,MIN(n-t,4096)); if(r<=0) break; i64 w=inode_write(out->ino,b,out->pos,r); if(w<0){ kfree(b); return t?(i64)t:w; } out->pos+=w; pos+=w; t+=w; }
  kfree(b); if(uoff) copy_to_user(uoff,&pos,8); else in->pos=pos; return t;
}
static i64 nsleep(u64 ts,u64 rem,int abs,int clk){
  u64 t[2]; if(copy_from_user(t,ts,16)) return -EFAULT; if(t[1]>=1000000000) return -EINVAL; u64 end=t[0]*1000000000+t[1]; if(abs) end-= clk==0?wall_ns()-now_ns():0; else end+=now_ns();
  for(;;){ u64 n=now_ns(); if((i64)(end-n)<=0) return 0; if(sleep_ns(&t,end)==-EINTR){ n=now_ns(); if(rem&&!abs){ u64 d=(i64)(end-n)>0?end-n:0; t[0]=d/1000000000; t[1]=d%1000000000; copy_to_user(rem,t,16); } return -EINTR; } }
}
struct pf_ { int fd; i16 ev,re; };
static i64 poll__(struct pf_*p,u64 u,u64 n,i64 ns){
  if(copy_from_user(p,u,n*8)) return -EFAULT; u64 dl=ns>0?now_ns()+ns:0;
  for(;;){ int c=0; poll_next=poll_keys=0; for(u64 i=0;i<n;i++){ p[i].re=0; if(p[i].fd<0) continue; struct file*f=getf(p[i].fd); p[i].re=f?file_poll(f)&(p[i].ev|0x18):0x20; if(p[i].re) c++; }
    if(c||ns==0||(dl&&now_ns()>=dl)) return copy_to_user(u,p,n*8)?-EFAULT:c; if(poll_sleep(poll_next&&(!dl||poll_next<dl)?poll_next:dl)==-EINTR) return -EINTR; }
}
static i64 poll_(u64 u,u64 n,i64 ns){
  struct pf_ s_[64],*p=s_; if(n>NFD) return -EINVAL; if(n>64&&!(p=kmalloc(n*8))) return -ENOMEM; i64 e=poll__(p,u,n,ns); if(p!=s_) kfree(p); return e; }
static i64 select_(int n,u64 r,u64 w,u64 x,i64 ns){
  u64 s[3][16]={{0}},o[3][16],ua[3]={r,w,x}; if(n<0||n>1024) n=1024; int by=(n+63)/64*8; for(int k=0;k<3;k++) if(ua[k]&&copy_from_user(s[k],ua[k],by)) return -EFAULT; u64 dl=ns>0?now_ns()+ns:0;
  for(;;){ int c=0; poll_next=poll_keys=0; memset(o,0,sizeof o); for(int i=0;i<n;i++) for(int k=0;k<2;k++) if(s[k][i/64]>>(i%64)&1){ struct file*f=getf(i); if(!f) return -EBADF; if(file_poll(f)&(k?12:17)){ o[k][i/64]|=1ULL<<(i%64); c++; } }
    if(c||ns==0||(dl&&now_ns()>=dl)){ for(int k=0;k<3;k++) if(ua[k]&&copy_to_user(ua[k],o[k],by)) return -EFAULT; return c; } if(poll_sleep(poll_next&&(!dl||poll_next<dl)?poll_next:dl)==-EINTR) return -EINTR; }
}
static i64 tsns(u64 u,i64 unit){ if(!u) return -1; i64 t[2]; if(copy_from_user(t,u,16)) return 0; return t[0]*1000000000+t[1]*unit; }
static void tmpmask(u64 m){ u64 v; if(m&&!copy_from_user(&v,m,8)){ current->saved_mask=current->blocked; current->has_saved=1; current->blocked=v&~(SIGBIT(SIGKILL)|SIGBIT(SIGSTOP)); } }
static i64 mmap_(u64 a,u64 l,int pr,int fl,u64 fd,u64 off){
  if(fl&MAP_ANON) return mm_map(current->mm,a,l,pr,fl,NULL,0,0); if(off&4095) return -EINVAL; FD(fd); if(!f->ino) return -ENODEV; if((f->flags&3)==1) return -EACCES; if((fl&MAP_SHARED)&&!(f->flags&3)) fl|=MAP_RO;
  if(f->ino->dev==DEV_ZERO) return mm_map(current->mm,a,l,pr,fl,NULL,0,0); if(f->ino->type!=T_REG||f->text) return -ENODEV; if((fl&MAP_SHARED)&&(pr&PROT_W)&&(f->flags&3)!=2) return -EACCES; if((fl&MAP_SHARED)&&(pr&PROT_W)&&(f->ino->seal&24)) return -EPERM; return mm_map(current->mm,a,l,pr,fl,f->ino,off,0);
}
static i64 brk_(u64 a){
  struct mm*m=current->mm; if(a<m->brk0) return m->brk; u64 o=PGUP(m->brk),n=PGUP(a);
  if(n>o){ if(m->brk0+(1ULL<<36)<n||mm_map(m,o,n-o,PROT_R|PROT_W,MAP_PRIVATE|MAP_NOREPLACE,NULL,0,0)<0) return m->brk; } else if(n<o) mm_unmap(m,n,o);
  return m->brk=a;
}
static i64 mremap_(u64 a,u64 ol,u64 nl,int fl,u64 to){
  struct mm*m=current->mm; ol=PGUP(ol); nl=PGUP(nl); struct vma*v=mm_find(m,a); if(!v||(a&4095)||!nl||!ol) return -EINVAL; if(a+ol>v->end) return -EFAULT;
  if(nl<=ol&&!(fl&2)){ if(nl<ol) mm_unmap(m,a+nl,a+ol); return a; } if(v->ino) return -ENOMEM; int pr=v->prot,ff=v->flags;
  if(!(fl&2)&&mm_map(m,a+ol,nl-ol,pr,ff|MAP_NOREPLACE,NULL,0,0)>=0) return a;
  if(!(fl&1)) return -ENOMEM; i64 n=mm_map(m,(fl&2)?to:0,nl,PROT_R|PROT_W,ff|((fl&2)?MAP_FIXED:0),NULL,0,0); if(n<0) return n;
  u8*b=kmalloc(4096); for(u64 o=0;o<MIN(ol,nl);o+=PGSZ) if(mm_there(m,a+o)){ if(copy_from_user(b,a+o,PGSZ)||copy_to_user(n+o,b,PGSZ)){ kfree(b); return -EFAULT; } } kfree(b);
  mm_unmap(m,a,a+ol); mm_protect(m,n,n+nl,pr); return n;
}
i64 do_futex(u64 u,int op,u32 v,u64 ts,u32 v3){
  (void)v3; struct vma*m=mm_find(current->mm,u); if(!m||(u&3)) return m?-EINVAL:-EFAULT; u32 cur; if(copy_from_user(&cur,u,4)) return -EFAULT;
  void*key=(void*)((m->flags&MAP_SHARED)?mm_phys(current->mm,u)|1ULL<<62:(u64)current->mm^(u<<1)); int c=op&127;
  if(c==0||c==9){ if(cur!=v) return -EAGAIN; u64 dl=0; if(ts){ i64 n=tsns(ts,1); if(c==9) n-=(op&256)?wall_ns():now_ns(); if(n<=0) return -ETIMEDOUT; dl=now_ns()+n; } i64 r=sleep_ns(key,dl); return r==-EINTR&&!ts?-ERESTART:r; }
  if(c==1||c==10) return wakeup_n(key,v); if(c==3||c==4){ if(c==4&&cur!=v3) return -EAGAIN; return wakeup_n(key,1<<30); } return -ENOSYS;
}
static i64 sigaction_(int s,u64 n,u64 o){ if(s<1||s>64) return -EINVAL; struct sigact*a=&current->sig->a[s],x; if(n&&copy_from_user(&x,n,32)) return -EFAULT; if(o&&copy_to_user(o,a,32)) return -EFAULT; if(n){ if(s==SIGKILL||s==SIGSTOP) return -EINVAL; *a=x; if(x.handler==1) current->pending&=~SIGBIT(s); } return 0; }
static i64 sigmask_(int h,u64 n,u64 o){ u64 v,old=current->blocked; if(n){ if(copy_from_user(&v,n,8)) return -EFAULT; if(h==0) v|=old; else if(h==1) v=old&~v; else if(h!=2) return -EINVAL; current->blocked=v&~(SIGBIT(SIGKILL)|SIGBIT(SIGSTOP)); } return o?copy_to_user(o,&old,8):0; }
static i64 sigwait_(u64 us,u64 ui,u64 ts){
  u64 s; if(copy_from_user(&s,us,8)) return -EFAULT; i64 ns=tsns(ts,1); u64 dl=ns>0?now_ns()+ns:0;
  for(;;){ u64 p=current->pending&s; if(p){ int n=__builtin_ctzll(p)+1; current->pending&=~SIGBIT(n); if(ui){ int i[32]={n}; copy_to_user(ui,i,128); } return n; } if(ns==0||(dl&&now_ns()>=dl)) return -EAGAIN;
    u64 b=current->blocked; current->blocked&=~s; int r=sleep_ns(&s,dl); current->blocked=b; if(r==-EINTR&&!(current->pending&s)) return -EINTR; }
}
static i64 cgettime(int c,u64 u){ u64 n; if(c==0||c==5) n=wall_ns(); else if(c==1||c==4||c==6||c==7) n=now_ns(); else if(c==2||c==3) n=(current->utime+current->stime)*(1000000000/HZ); else return -EINVAL; u64 t[2]={n/1000000000,n%1000000000}; return copy_to_user(u,t,16); }
static i64 fcntl_(u64 n,int c,u64 a){
  FD(n); switch(c){ case 0: return dupfd(f,a,0); case 1030: return dupfd(f,a,1); case 1: return current->files->cloexec[n]; case 2: current->files->cloexec[n]=a&1; return 0;
  case 3: return f->flags|0100000; case 4: f->flags=(f->flags&~06000)|(a&06000); return 0; case 5: { i16 l[16]; if(copy_from_user(l,a,32)) return -EFAULT; l[0]=2; return copy_to_user(a,l,32); } case 6: case 7: return 0; case 1031: case 1032: return PIPESZ; case 1034: return f->ino&&f->ino->type==T_REG&&f->ino->vol?f->ino->seal:-EINVAL; case 1033: if(!f->ino||f->ino->type!=T_REG||!f->ino->vol||a>31) return -EINVAL; if(f->ino->seal&1) return -EPERM; f->ino->seal|=a; return 0; } return -EINVAL;
}
static i64 setpgid_(int pid,int pg_){ struct task*t=pid?find_task(pid):current->leader; if(!t||t->leader!=t) return -ESRCH; if(t!=current->leader&&t->parent!=current->leader) return -ESRCH; if(pg_<0) return -EINVAL; t->pgid=pg_?pg_:t->pid; return 0; }
static i64 statx_(i64 fd,u64 up,int fl,u64 u){
  PATH(p,up); struct inode*d,*i=NULL; int r=0; if(!*p&&(fl&0x1000)){ struct file*f=(int)fd==-100?NULL:getf((u32)fd); i=(int)fd==-100?iget(CWD):f?iget(f->ino):NULL; if(!i) r=f?-EINVAL:-EBADF; } else { r=dirfd(fd,p,&d); if(!r) r=namei(d,p,!(fl&0x100),&i); } kfree(p); if(r) return r;
  u8 x[256]={0}; *(u32*)x=0x7ff; *(u32*)(x+4)=4096; *(u32*)(x+16)=i->nlink; *(u32*)(x+20)=i->uid; *(u32*)(x+24)=i->gid; *(u16*)(x+28)=i->mode; *(u64*)(x+32)=i->num; *(u64*)(x+40)=i->size; *(u64*)(x+48)=(i->size+511)/512; for(int k=64;k<128;k+=16){ *(u64*)(x+k)=i->mtime/1000000000; *(u32*)(x+k+8)=i->mtime%1000000000; } if(i->type==T_CHR){ u32 d=rdev(i); *(u32*)(x+128)=d>>8; *(u32*)(x+132)=d&255; } *(u32*)(x+140)=1; iput(i); return copy_to_user(u,x,256);
}
#define A0 r->rdi
#define A1 r->rsi
#define A2 r->rdx
#define A3 r->r10
#define A4 r->r8
#define A5 r->r9
#define AT (-100)
// Sockets. Same order of arguments as Linux
static i64 sock_call(struct regs*r){
  FD(A0); struct sock*s=f->sk; struct ux*u=f->ux; if(f->ev&&ev_netlink(f->ev)) return nl_call(f->ev,r->rax,A1,A2,A3,A4,A5,!!(f->flags&04000)); if(!s&&!u) return -ENOTSOCK; f->refs++; int nb=!!(f->flags&04000); i64 e; struct msg m; memset(&m,0,sizeof m);
  if(u){ switch(r->rax){ case 44: m.name=A4; m.nlen=A5; m.iov=A1; m.niov=1; m.ctl=A2; e=ux_send(u,0,&m,A3,nb); break; case 45: m.name=A4; m.iov=A1; m.niov=1; m.ctl=A2; e=ux_recv(u,0,&m,A5,A3,nb); break;
    case 46: e=copy_from_user(&m,A1,sizeof m)?-EFAULT:ux_send(u,A1,&m,A2,nb); break; case 47: e=copy_from_user(&m,A1,sizeof m)?-EFAULT:ux_recv(u,A1,&m,A1+8,A2,nb); if(e>=0&&(copy_to_user(A1+40,&m.cl,8)||copy_to_user(A1+48,&m.fl,4))) e=-EFAULT; break;
    default: e=ux_ctl(u,r->rax,A1,A2,A3,A4,nb); } file_put(f); return e; }
  switch(r->rax){ case 42: e=sock_connect(s,A1,A2,nb); break;
  case 44: m.name=A4; m.nlen=A5; m.iov=A1; m.niov=1; m.ctl=A2; e=sock_send(s,0,&m,A3,nb); break; case 45: m.name=A4; m.iov=A1; m.niov=1; m.ctl=A2; e=sock_recv(s,0,&m,A5,A3,nb); break;
  case 46: e=copy_from_user(&m,A1,sizeof m)?-EFAULT:sock_send(s,A1,&m,A2,nb); break; case 47: e=copy_from_user(&m,A1,sizeof m)?-EFAULT:sock_recv(s,A1,&m,A1+8,A2,nb); if(e>=0){ u64 z=0; if(copy_to_user(A1+40,&z,8)||copy_to_user(A1+48,&m.fl,4)) e=-EFAULT; } break;
  default: e=sock_ctl(s,r->rax,A1,A2,A3,A4,nb); }
  file_put(f); return e; }
i64 sys_socket(int fam,int type,int proto);
// Several messages in one call (sendmmsg 307, recvmmsg 299). glibc asks for the IPv4 and the IPv6 address of a name like this. Returns how many were done
static i64 sock_many(struct regs*r){
  int in=r->rax==299; u32 n=MIN((u32)A2,1024u),i=0; for(;i<n;i++){ struct regs q=*r; q.rax=in?47:46; q.rsi=A1+i*64ULL; q.rdx=A3|(in&&i?0x40:0); i64 e=sock_call(&q); if(e<0) return i?(i64)i:e; u32 l=e; if(copy_to_user(A1+i*64ULL+56,&l,4)) return i?(i64)i:-EFAULT; } return i; }
u8 sys_missing[64];   // Numbers that were called but do not exist here. See them with cat /proc/missing
// Users and groups. Changing to another user is allowed for root, and back to the user it was started by or as
static int may(u32 v,u32 a,u32 b,u32 c){ return v==~0u||!current->euid||v==a||v==b||v==c; }
static i64 ids(struct regs*r){
  struct task*t=current; u32 a=A0,b=A1,c=A2; switch(r->rax){
  case 102: return t->uid; case 104: return t->gid; case 107: return t->euid; case 108: return t->egid;
  case 105: if(a>65535) return -EINVAL; if(!t->euid) t->uid=t->suid=a; else if(a!=t->uid&&a!=t->suid) return -EPERM; t->euid=t->fsuid=a; return 0;
  case 106: if(a>65535) return -EINVAL; if(!t->euid) t->gid=t->sgid=a; else if(a!=t->gid&&a!=t->sgid) return -EPERM; t->egid=t->fsgid=a; return 0;
  case 113: if(!may(a,t->uid,t->euid,t->uid)||!may(b,t->uid,t->euid,t->suid)) return -EPERM; { u32 o=t->uid; if(b!=~0u) t->euid=t->fsuid=b; if(a!=~0u) t->uid=a; if(a!=~0u||(b!=~0u&&b!=o)) t->suid=t->euid; } return 0;
  case 114: if(!may(a,t->gid,t->egid,t->gid)||!may(b,t->gid,t->egid,t->sgid)) return -EPERM; { u32 o=t->gid; if(b!=~0u) t->egid=t->fsgid=b; if(a!=~0u) t->gid=a; if(a!=~0u||(b!=~0u&&b!=o)) t->sgid=t->egid; } return 0;
  case 117: if(!may(a,t->uid,t->euid,t->suid)||!may(b,t->uid,t->euid,t->suid)||!may(c,t->uid,t->euid,t->suid)) return -EPERM; if(a!=~0u) t->uid=a; if(b!=~0u) t->euid=b; if(c!=~0u) t->suid=c; t->fsuid=t->euid; return 0;
  case 119: if(!may(a,t->gid,t->egid,t->sgid)||!may(b,t->gid,t->egid,t->sgid)||!may(c,t->gid,t->egid,t->sgid)) return -EPERM; if(a!=~0u) t->gid=a; if(b!=~0u) t->egid=b; if(c!=~0u) t->sgid=c; t->fsgid=t->egid; return 0;
  case 118: return copy_to_user(A0,&t->uid,4)||copy_to_user(A1,&t->euid,4)||copy_to_user(A2,&t->suid,4)?-EFAULT:0; case 120: return copy_to_user(A0,&t->gid,4)||copy_to_user(A1,&t->egid,4)||copy_to_user(A2,&t->sgid,4)?-EFAULT:0;
  case 122: { u32 o=t->fsuid; if(may(a,t->uid,t->euid,t->suid)&&a!=~0u) t->fsuid=a; return o; } case 123: { u32 o=t->fsgid; if((!t->euid||a==t->gid||a==t->egid||a==t->sgid)&&a!=~0u) t->fsgid=a; return o; }
  case 115: if(!a) return t->ngrp; if((int)a<t->ngrp) return -EINVAL; return copy_to_user(A1,t->grp,t->ngrp*4)?-EFAULT:t->ngrp;
  case 116: { u32 g[32]; if(t->euid) return -EPERM; if(a>32) return -EINVAL; if(copy_from_user(g,A1,a*4)) return -EFAULT; memcpy(t->grp,g,a*4); t->ngrp=a; return 0; } } return -ENOSYS; }
static char host[65]="lamella";   // Name of this computer
static int seated(void){ struct inode*i; if(!current->euid) return 1; if(namei(root,"/dev/display",1,&i)) return 0; int s=i->uid==current->uid; iput(i); return s; }   // The person at the screen may turn the computer off
i64 syscall(struct regs*r){
  switch(r->rax){
  case 0: return rw(A0,A1,A2,-1,0); case 1: return rw(A0,A1,A2,-1,1);
  case 2: return openat(AT,A0,A1,A2); case 3: return closefd(A0);
  case 4: return statat(AT,A0,A1,0); case 5: { FD(A0); return fstat_(f,A1); } case 6: return statat(AT,A0,A1,0x100);
  case 7: return poll_(A0,A1,(int)A2<0?-1:(i64)(int)A2*1000000);
  case 8: return seek(A0,A1,A2);
  case 9: return mmap_(A0,A1,A2,A3,A4,A5); case 10: if(A0&4095) return -EINVAL; return mm_protect(current->mm,A0,A0+PGUP(A1),A2&7);
  case 11: if((A0&4095)||A0+A1>UTOP||!A1) return -EINVAL; return mm_unmap(current->mm,A0,A0+PGUP(A1)); case 12: return brk_(A0);
  case 13: return sigaction_(A0,A1,A2); case 14: return sigmask_(A0,A1,A2); case 15: return sig_return(r);
  case 16: { FD(A0); if(A1==0x5421){ int v; if(copy_from_user(&v,A2,4)) return -EFAULT; f->flags=v?f->flags|04000:f->flags&~04000; return 0; } if(A1==0x541b&&f->ux){ int v=ux_ready(f->ux); return copy_to_user(A2,&v,4); } if((f->sk||f->ux||(f->ev&&ev_netlink(f->ev)))&&A1>=0x8910&&A1<0x8950) return if_ioctl(A1,A2); if(f->pipe||f->sk||f->ux) return -ENOTTY; if(f->ino->dev==DEV_DISPLAY) return gfx_ioctl(A1,A2); if(f->ino->dev==DEV_CLIP) return clip_ioctl(f,A1,A2); if(f->ino->dev==DEV_INPUT&&A1==0x4c10) return in_speed(A2); if(f->ino->dev==DEV_HDA&&A1==0x4c01) return hda_unit(); if(f->ino->dev==DEV_HDA&&(A1&~255ULL)==0x4d00){ struct dinfo d; int e=disk_nth(A1&255,&d,0); return e?e:copy_to_user(A2,&d,sizeof d)?-EFAULT:0; } if(f->ino->dev==DEV_HDA&&(A1&~255ULL)==0x4e00) return BOOT->flags&BF_LIVE?disk_nth(A1&255,NULL,1):-EACCES; if(f->ino->dev==DEV_HDA&&A1==0x80081272){ u64 z=hda_secs*512ULL; return copy_to_user(A2,&z,8)?-EFAULT:0; } struct tty*t=tty_of(f); return t?tty_ioctl(t,A1,A2):-ENOTTY; }
  case 17: return (i64)A3<0?-EINVAL:rw(A0,A1,A2,A3,0); case 18: return (i64)A3<0?-EINVAL:rw(A0,A1,A2,A3,1);
  case 19: return rwv(A0,A1,A2,-1,0); case 20: return rwv(A0,A1,A2,-1,1); case 295: return rwv(A0,A1,A2,A3,0); case 296: return rwv(A0,A1,A2,A3,1);
  case 21: return with(AT,A0,0,A1,0); case 269: case 439: return with(A0,A1,0,A2,0);
  case 22: return sys_pipe(A0,0); case 293: return sys_pipe(A0,A1);
  case 23: return select_(A0,A1,A2,A3,tsns(A4,1000)); case 270: { u64 m; if(A5&&!copy_from_user(&m,A5,8)) tmpmask(m); return select_(A0,A1,A2,A3,tsns(A4,1)); }
  case 271: tmpmask(A3); return poll_(A0,A1,tsns(A2,1));
  case 24: sched_fair(); return 0; case 25: return mremap_(A0,A1,A2,A3,A4); case 26: return fs_sync();
  case 29: return shm_get(A0,A1,A2); case 30: return shm_at(A0,A1,A2); case 31: return shm_ctl(A0,A1,A2); case 67: return shm_dt(A0);
  case 28: if((A2==4)&&!(A0&4095)){ for(u64 a=A0;a<A0+PGUP(A1);){ struct vma*v=mm_find(current->mm,a); if(!v) return -ENOMEM; u64 e=MIN(v->end,A0+PGUP(A1)); if(!v->ino) mm_zap(current->mm,a,e); a=e; } } return 0;
  case 32: { FD(A0); return dupfd(f,0,0); } case 33: { FD(A0); return (u32)A0==(u32)A1?(i64)(u32)A1:dup3(A0,A1,0); } case 292: return dup3(A0,A1,A2);
  case 34: for(;;) if(sleep_on(&A0,0)==-EINTR) return -EINTR;
  case 35: return nsleep(A0,A1,0,1); case 230: return nsleep(A2,A3,A1&1,A0);
  case 37: { u64 o=current->alarm; current->alarm=A0?ticks+A0*HZ:0; return o>ticks?(o-ticks+HZ-1)/HZ:0; }
  case 38: { if(A0) return -EINVAL; u64 v[4],o=current->alarm; if(copy_from_user(v,A1,32)) return -EFAULT; u64 us=v[2]*1000000+v[3]; current->alarm=us?ticks+(us*HZ+999999)/1000000:0; if(A2){ memset(v,0,32); if(o>ticks){ v[2]=(o-ticks)/HZ; v[3]=(o-ticks)%HZ*10000; } return copy_to_user(A2,v,32); } return 0; }
  case 39: return current->tgid; case 186: return current->pid; case 40: return sendfile(A0,A1,A2,A3);
  case 41: if(A0==16) return nl_new(A1,A2); return sys_socket(A0,A1,A2); case 53: return A0==1?ux_socket(A1,A3):-EAFNOSUPPORT;
  case 42: case 43: case 44: case 45: case 46: case 47: case 48: case 49: case 50: case 51: case 52: case 54: case 55: case 288: return sock_call(r); case 299: case 307: return sock_many(r);
  case 56: return do_clone(r,A0,A1,A2,A3,A4); case 57: return do_clone(r,17,0,0,0,0); case 58: return do_clone(r,17|0x4000,0,0,0,0);
  case 59: { PATH(p,A0); i64 e=do_execve(r,p,A1,A2); kfree(p); return e; }
  case 60: do_exit((A0&255)<<8); case 231: do_exit_group((A0&255)<<8); case 61: return do_wait(A0,A1,A2,A3);
  case 62: return do_kill(A0,A1); case 200: { struct task*t=find_task(A0); if(!t) return -ESRCH; if(!can_signal(t)) return -EPERM; if(A1) send_sig(t,A1); return 0; } case 234: { struct task*t=find_task(A1); if(!t||t->tgid!=(int)A0||A2>64) return -ESRCH; if(!can_signal(t)) return -EPERM; if(A2) send_sig(t,A2); return 0; }
  case 63: { char u[6][65]; memset(u,0,sizeof u); strcpy(u[0],"Linux"); strcpy(u[1],host); strcpy(u[2],"6.1.0-lamella"); strcpy(u[3],"Lamella " VERSION); strcpy(u[4],"x86_64"); strcpy(u[5],"(none)"); return copy_to_user(A0,u,sizeof u); }
  case 72: return fcntl_(A0,A1,A2); case 74: case 75: { FD(A0); return f->ino&&f->ino->type==T_REG&&!f->ino->vol?fs_sync():0; } case 73: case 187: case 203: case 221: { return 0; }
  case 76: return with(AT,A0,3,A1,0); case 77: { FD(A0); if(!f->ino||f->ino->type!=T_REG||!(f->flags&3)) return -EINVAL; if(f->ino->seal&(A1<f->ino->size?2:A1>f->ino->size?4:0)) return -EPERM; return inode_trunc(f->ino,A1); }
  case 285: { FD(A0); if(!f->ino||f->ino->type!=T_REG) return -ENODEV; if(!(f->flags&3)) return -EBADF; return !(A1&1)&&A2+A3>f->ino->size?inode_trunc(f->ino,A2+A3):0; }
  case 217: { FD(A0); return sys_getdents(f,A1,A2); }
  case 79: { char*b=pathbuf(); int n=inode_path(CWD,b,MIN(A1,4096)); if(n>0&&copy_to_user(A0,b,n)) n=-EFAULT; kfree(b); return n; }
  case 80: return with(AT,A0,4,0,0); case 81: { FD(A0); if(!f->ino||f->ino->type!=T_DIR) return -ENOTDIR; int e=perm(f->ino,1); if(e) return e; iget(f->ino); iput(CWD); CWD=f->ino; return 0; }
  case 82: return renameat(AT,A0,AT,A1); case 264: case 316: return renameat(A0,A1,A2,A3);
  case 83: return mk(AT,A0,T_DIR,A1,NULL); case 258: return mk(A0,A1,T_DIR,A2,NULL); case 84: return unlinkat(AT,A0,0x200); case 85: return openat(AT,A0,01101,A1);
  case 86: return linkat(AT,A0,AT,A1); case 265: return linkat(A0,A1,A2,A3); case 87: return unlinkat(AT,A0,0); case 263: return unlinkat(A0,A1,A2);
  case 88: { PATH(p,A0); i64 e=mk(AT,A1,T_LNK,0,p); kfree(p); return e; } case 266: { PATH(p,A0); i64 e=mk(A1,A2,T_LNK,0,p); kfree(p); return e; }
  case 89: return readlinkat(AT,A0,A1,A2); case 267: return readlinkat(A0,A1,A2,A3);
  case 90: return with(AT,A0,1,A1,0); case 268: case 452: return with(A0,A1,1,A2,0); case 91: { FD(A0); return f->ino?set_mode(f->ino,A1):0; }
  case 92: case 94: return with(AT,A0,5,(u32)A1|A2<<32,r->rax==94); case 260: { if(A4&0x1000){ char c; if(str_from_user(&c,A1,1)>=0||!c){ FD((u32)A0); return f->ino?set_owner(f->ino,A2,A3):0; } } return with(A0,A1,5,(u32)A2|A3<<32,!!(A4&0x100)); } case 93: { FD(A0); return f->ino?set_owner(f->ino,A1,A2):0; }
  case 95: { u32 o=current->files->umask; current->files->umask=A0&0777; return o; }
  case 96: { u64 w=wall_ns(),t[2]={w/1000000000,w%1000000000/1000}; return A0?copy_to_user(A0,t,16):0; }
  case 97: case 302: { u64 v[2]; int k=r->rax==97?A0:A1; u64 o=r->rax==97?A1:A3; v[0]=v[1]=k==3?0x800000:k==7?NFD:~0ULL; return o?copy_to_user(o,v,16):0; } case 160: return 0;
  case 98: { u64 z[18]={0}; z[0]=current->utime/HZ; z[1]=current->utime%HZ*10000; return copy_to_user(A1,z,sizeof z); }
  case 99: { struct { u64 up,l[3],tot,fr,sh,bu,st,sf; u16 pr,pad; u32 p2; u64 th,fh; u32 unit; } s; memset(&s,0,sizeof s); s.up=now_ns()/1000000000; s.tot=total_pages_count*4096; s.fr=free_pages_count*4096; s.unit=1; u64 w[5]; swap_info(w); s.st=w[0]*4096; s.sf=(w[0]-w[1])*4096; for(struct task*t=tasks;t;t=t->next) s.pr++; return copy_to_user(A0,&s,112); }
  case 100: { u64 t[4]={current->utime,current->stime,current->leader->cutime,0}; return A0&&copy_to_user(A0,t,32)?-EFAULT:(i64)ticks; }
  case 102: case 104: case 107: case 108: case 105: case 106: case 113: case 114: case 115: case 116: case 117: case 118: case 119: case 120: case 122: case 123: return ids(r);
  case 109: return setpgid_(A0,A1); case 110: return current->leader->parent?current->leader->parent->pid:0; case 111: return current->leader->pgid; case 121: case 124: { struct task*t=A0?find_task(A0):current; return !t?-ESRCH:r->rax==121?t->leader->pgid:t->leader->sid; }
  case 112: current->leader->sid=current->leader->pgid=current->pid; current->sid=current->pgid=current->pid; current->tty=-1; return current->pid;
  case 133: case 259: { u64 p=r->rax==133?A0:A1; u32 m=r->rax==133?A1:A2; if((m&0170000)!=0010000) return -EPERM; return mk(r->rax==133?AT:(i64)A0,p,T_FIFO,m,NULL); }
  // Capabilities are only remembered and shown. What is allowed depends on the user alone (root or not)
  case 125: { u32 h[2],d[6]; if(copy_from_user(h,A0,8)) return -EFAULT; int bad=h[0]!=0x20080522&&h[0]!=0x19980330&&h[0]!=0x20071026; h[0]=0x20080522; if(bad) return copy_to_user(A0,h,8)?-EFAULT:A1?-EINVAL:0; u64 c=current->euid?0:~current->caps&0x1ffffffffffULL; d[0]=d[1]=c; d[3]=d[4]=c>>32; d[2]=d[5]=0; return A1?copy_to_user(A1,d,24):0; }
  case 126: { u32 d[6]; if(copy_from_user(d,A1,24)) return -EFAULT; current->caps=~(d[0]|(u64)d[3]<<32); return 0; }   // caps holds what was given up
  case 127: { u64 p=current->pending&current->blocked; return copy_to_user(A0,&p,8); } case 128: return sigwait_(A0,A1,A2);
  case 130: { u64 v; if(copy_from_user(&v,A0,8)) return -EFAULT; tmpmask(A0); for(;;) if(sleep_on(&v,0)==-EINTR) return -EINTR; }
  case 131: { if(A1){ u64 v[3]={current->alt_sp,current->alt_size?0:2,current->alt_size}; if(copy_to_user(A1,v,24)) return -EFAULT; } if(A0){ u64 v[3]; if(copy_from_user(v,A0,24)) return -EFAULT; if((int)v[1]&2) current->alt_size=0; else current->alt_sp=v[0],current->alt_size=v[2]; } return 0; }
  case 137: case 138: { u64 tot=total_pages_count,fr=fs_free(&tot); if(tot==total_pages_count) fr=free_pages_count; u64 s[15]={0x4c414d46,4096,tot,fr,fr,1000000,1000000,0,255,4096}; return copy_to_user(A1,s,120); }
  case 27: { u8 one[64]; memset(one,1,64); u64 n=(A1+4095)>>12; if(A0&4095) return -EINVAL; for(u64 i=0;i<n;i+=64) if(copy_to_user(A2+i,one,MIN(64,n-i))) return -EFAULT; return 0; }   // mincore: says that everything is there
  case 142: case 144: case 145: return 0; case 143: { int z=0; return copy_to_user(A1,&z,4)?-EFAULT:0; } case 146: return A0==1||A0==2?99:0; case 147: return A0==1||A0==2;   // Scheduling classes: only the usual one
  case 157: if(A0==38&&A1==1){ current->nnp=1; return 0; } if(A0==39) return current->nnp; if(A0==15){ char n[16]; if(str_from_user(n,A1,16)<0) n[15]=0; memcpy(current->name,n,16); return 0; } if(A0==16) return copy_to_user(A1,current->name,16); return A0==38||A0==4||A0==1?0:-EINVAL;
  case 158: switch(A0){ case 0x1001: if(A1>=UTOP) return -EPERM; current->gs=A1; wrmsr(MSR_GS,A1); return 0; case 0x1002: if(A1>=UTOP) return -EPERM; current->fs=A1; wrmsr(MSR_FS,A1); return 0; case 0x1003: return copy_to_user(A1,&current->fs,8); case 0x1004: return copy_to_user(A1,&current->gs,8); } return -EINVAL;
  case 162: fs_sync(); return 0; case 306: return fs_sync();
  case 169: if(!seated()) return -EPERM; if(A2==0x4321fedc){ fs_sync(); poweroff(); } if(A2==0x1234567){ fs_sync(); reboot(); } if(A2==0xcdef0123){ fs_sync(); poweroff(); } return 0;
  case 170: { char n[65]={0}; if(current->euid) return -EPERM; if(A1>64||copy_from_user(n,A0,A1)) return -EINVAL; strcpy(host,n); return 0; }
  case 171: case 165: case 166: case 161: return -EPERM;
  case 201: { u64 t=wall_ns()/1000000000; if(A0) copy_to_user(A0,&t,8); return t; }
  case 202: return do_futex(A0,A1,A2,A3,A5); case 309: { u32 z=0,c=cpu; if(A0&&copy_to_user(A0,&c,4)) return -EFAULT; return A1&&copy_to_user(A1,&z,4)?-EFAULT:0; } case 204: { u64 m=(1ULL<<nrun)-1; return A1<8?-EINVAL:copy_to_user(A2,&m,8)?-EFAULT:8; }
  case 218: current->clear_tid=A0; return current->pid; case 273: return 0; case 141: case 140: return r->rax==140?20:0;
  case 227: { if(A0) return -EINVAL; if(current->euid) return -EPERM; u64 t[2]; if(copy_from_user(t,A1,16)) return -EFAULT; wall_adj+=t[0]*1000000000+t[1]-wall_ns(); return 0; } case 228: return cgettime(A0,A1); case 229: { u64 t[2]={0,1}; return A1?copy_to_user(A1,t,16):0; }
  case 257: return openat(A0,A1,A2,A3); case 262: return statat(A0,A1,A2,A3); case 280: return utimens(A0,A1,A2,A3); case 332: return statx_(A0,A1,A2,A4);
  case 318: { u8 b[256]; for(u64 i=0;i<A1;){ u64 m=MIN(A1-i,256); krand(b,m); if(copy_to_user(A0+i,b,m)) return -EFAULT; i+=m; } return A1; }
  case 324: return 0;
  case 213: return A0>0?ep_new(0):-EINVAL; case 291: return ep_new(A0); case 233: { FD(A0); return ep_ctl(f->ev,A1,A2,A3); }
  case 232: case 281: { FD(A0); if(r->rax==281) tmpmask(A4); f->refs++; i64 e=ep_wait(f->ev,A1,A2,(int)A3<0?-1:(i64)(int)A3*1000000); file_put(f); return e; }
  case 284: return ev_fd(A0,0); case 290: return ev_fd(A0,A1); case 319: return ev_mem(A1); case 283: return tm_new(A0,A1); case 286: { FD(A0); return tm_set(f->ev,A1,A2,A3); } case 287: { FD(A0); return tm_get(f->ev,A1); }
  case 253: return in_new(0); case 294: return in_new(A0); case 254: { FD(A0); return in_add(f->ev); } case 255: return 0;
  case 436: for(u64 n=A0;n<(u64)current->files->n&&n<=A1;n++) if(current->files->fd[n]){ if(A2&4) current->files->cloexec[n]=1; else closefd(n); } return A0>A1?-EINVAL:0;
  }
  sys_missing[(r->rax&511)>>3]|=1<<(r->rax&7); return -ENOSYS;
}
