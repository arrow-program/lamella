// ファイルシステム: メモリ上のツリー (ramfs) + /dev + /proc + パイプ。/home だけディスクへ保存する
#include "k.h"
struct inode *root; static u64 inum=1;
struct inode *inode_new(int type,u32 mode){
  struct inode*i=kmalloc(sizeof*i); if(!i) return NULL; i->type=type; i->mode=mode|type<<12; i->refs=1; i->num=++inum; i->mtime=wall_ns(); i->seq=2; return i;
}
struct inode *iget(struct inode*i){ if(i) i->refs++; return i; }
void iput(struct inode*i){
  if(!i||--i->refs) return;
  inode_trunc(i,0); if(i->pgs) kfree(i->pgs); if(i->link) kfree(i->link); kfree(i);
}
u64 inode_page(struct inode*i,u64 idx,int alloc){
  if(idx>=i->npgs){
    if(!alloc||idx>=(1<<19)) return 0;
    u64 n=MAX(idx+1,i->npgs*2); if(n<8) n=8; if(n>(1<<19)) n=1<<19; u64*p=kmalloc(n*8); if(!p) return 0;
    memcpy(p,i->pgs,i->npgs*8); if(i->pgs) kfree(i->pgs); i->pgs=p; i->npgs=n;
  }
  if(!i->pgs[idx]&&alloc) i->pgs[idx]=alloc_page();
  return i->pgs[idx];
}
i64 inode_read(struct inode*i,void*b,u64 off,u64 n){
  if(off>=i->size) return 0; n=MIN(n,i->size-off);
  for(u64 k=0;k<n;){ u64 o=(off+k)&4095,m=MIN(PGSZ-o,n-k),p=inode_page(i,(off+k)>>12,0); if(p) memcpy((u8*)b+k,(u8*)P2V(p)+o,m); else memset((u8*)b+k,0,m); k+=m; }
  return n;
}
i64 inode_write(struct inode*i,const void*b,u64 off,u64 n){
  u64 k=0;
  while(k<n){ u64 o=(off+k)&4095,m=MIN(PGSZ-o,n-k),p=inode_page(i,(off+k)>>12,1); if(!p) break; memcpy((u8*)P2V(p)+o,(const u8*)b+k,m); k+=m; }
  if(k&&off+k>i->size) i->size=off+k;
  i->mtime=wall_ns(); return k||!n?(i64)k:-ENOSPC;
}
void inode_trunc(struct inode*i,u64 sz){
  if(sz<i->size){ for(u64 k=PGUP(sz)>>12;k<i->npgs;k++) if(i->pgs[k]){ put_page(i->pgs[k]); i->pgs[k]=0; }
    if((sz&4095)&&(sz>>12)<i->npgs&&i->pgs[sz>>12]) memset((u8*)P2V(i->pgs[sz>>12])+(sz&4095),0,PGSZ-(sz&4095)); }
  i->size=sz;
}

// ---- ディレクトリ ----
int dir_add(struct inode*d,const char*n,struct inode*i){
  struct dentry*e=kmalloc(sizeof*e+strlen(n)+1); if(!e) return -ENOMEM; strcpy(e->name,n); e->ino=iget(i); e->seq=++d->seq;
  struct dentry**p=&d->kids; while(*p) p=&(*p)->next; *p=e; i->nlink++; d->mtime=wall_ns();
  if(i->type==T_DIR){ i->parent=d; } return 0;
}
int dir_del(struct inode*d,const char*n){
  for(struct dentry**p=&d->kids;*p;p=&(*p)->next) if(!strcmp((*p)->name,n)){ struct dentry*e=*p; *p=e->next; e->ino->nlink--; if(e->ino->type==T_DIR) e->ino->parent=NULL; iput(e->ino); kfree(e); d->mtime=wall_ns(); return 0; }
  return -ENOENT;
}

// ---- /proc: 開いた時に中身を作る。proc=1 が /proc 直下, 2 が /proc/PID, 10 以上がファイル ----
static const struct { const char*n; int k; } pr[]={{"meminfo",10},{"uptime",11},{"version",12},{"mounts",13},{"cpuinfo",14},{"loadavg",15},{"stat",16},{"filesystems",17},{NULL,0}},
  pp[]={{"stat",20},{"status",21},{"cmdline",22},{"maps",23},{"comm",24},{"statm",25},{NULL,0}};
static struct inode *pnode(int type,int proc,int pid){ struct inode*i=inode_new(type,type==T_DIR?0555:type==T_LNK?0777:0444); if(i){ i->proc=proc; i->pid=pid; i->nlink=1; i->num=0x10000000ULL+pid*256+proc; } return i; }
static struct inode *proc_find(struct inode*d,const char*n){
  if(d->proc==1){
    if(!strcmp(n,"self")){ struct inode*i=pnode(T_LNK,3,0); if(i){ i->link=kmalloc(16); ksnprintf(i->link,16,"%d",current->tgid); } return i; }
    if(*n>='0'&&*n<='9'){ int p=0; for(;*n;n++){ if(*n<'0'||*n>'9') return NULL; p=p*10+*n-'0'; } struct task*t=find_task(p); if(!t||t->leader!=t) return NULL; struct inode*i=pnode(T_DIR,2,p); if(i) i->parent=d; return i; }
    for(int k=0;pr[k].n;k++) if(!strcmp(pr[k].n,n)) return pnode(T_REG,pr[k].k,0);
  } else {
    if(!strcmp(n,"exe")){ struct task*t=find_task(d->pid); struct inode*i=pnode(T_LNK,3,0); if(i){ i->link=kmalloc(512); strcpy(i->link,t?t->exe:""); } return i; }
    for(int k=0;pp[k].n;k++) if(!strcmp(pp[k].n,n)) return pnode(T_REG,pp[k].k,d->pid);
  }
  return NULL;
}
static int proc_text(struct inode*i,char*b,int max){
  struct task*t=i->pid?find_task(i->pid):NULL; if(i->proc>=20&&!t) return -ESRCH;
  static const char st[]="RSTZ"; u64 up=now_ns(); int n=0;
  int state=t?(t->state==RUN?'R':st[t->state]):0; u64 rss=t&&t->mm?mm_rss(t->mm):0,vs=0; if(t&&t->mm) for(struct vma*v=t->mm->vmas;v;v=v->next) vs+=v->end-v->start;
  switch(i->proc){
  case 10: return ksnprintf(b,max,"MemTotal:       %8lu kB\nMemFree:        %8lu kB\nMemAvailable:   %8lu kB\nBuffers:               0 kB\nCached:                0 kB\nSwapCached:            0 kB\nShmem:                 0 kB\nSReclaimable:          0 kB\nSwapTotal:             0 kB\nSwapFree:              0 kB\n",total_pages_count*4,free_pages_count*4,free_pages_count*4);
  case 11: return ksnprintf(b,max,"%lu.%02lu 0.00\n",up/1000000000,up/10000000%100);
  case 12: return ksnprintf(b,max,"Lamella version %s (Linux ABI 6.1.0 compatible)\n",VERSION);
  case 13: return ksnprintf(b,max,"ramfs / ramfs rw 0 0\nproc /proc proc rw 0 0\ndevfs /dev devfs rw 0 0\nhomefs /home homefs rw 0 0\n");
  case 14: return ksnprintf(b,max,"processor\t: 0\nvendor_id\t: x86\nmodel name\t: x86-64 CPU\n\n");
  case 15: return ksnprintf(b,max,"0.00 0.00 0.00 1/1 1\n");
  case 16: { u64 u=0,s=0; for(struct task*q=tasks;q;q=q->next) u+=q->utime,s+=q->stime; return ksnprintf(b,max,"cpu  %lu 0 %lu %lu 0 0 0 0 0 0\ncpu0 %lu 0 %lu %lu 0 0 0 0 0 0\nbtime %lu\n",u,s,ticks-u-s,u,s,ticks-u-s,(wall_ns()-up)/1000000000); }
  case 17: return ksnprintf(b,max,"nodev\tramfs\nnodev\tproc\n");
  case 20: return ksnprintf(b,max,"%d (%s) %c %d %d %d 1025 0 0 0 0 0 0 %lu %lu 0 0 20 0 %d 0 %lu %lu %lu 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 0 0 0 0 0 0\n",t->pid,t->name,state,t->parent?t->parent->pid:0,t->pgid,t->sid,t->utime,t->stime,t->live,t->start,vs,rss);
  case 21: return ksnprintf(b,max,"Name:\t%s\nState:\t%c\nTgid:\t%d\nPid:\t%d\nPPid:\t%d\nUid:\t0\t0\t0\t0\nGid:\t0\t0\t0\t0\nVmSize:\t%lu kB\nVmRSS:\t%lu kB\nThreads:\t%d\n",t->name,state,t->tgid,t->pid,t->parent?t->parent->pid:0,vs/1024,rss*4,t->live);
  case 22: n=MIN(t->cmdlen,max); memcpy(b,t->cmd,n); return n;
  case 23: if(t->mm) for(struct vma*v=t->mm->vmas;v&&n<max-100;v=v->next) n+=ksnprintf(b+n,max-n,"%012lx-%012lx %c%c%c%c %08lx 00:00 0\n",v->start,v->end,v->prot&1?'r':'-',v->prot&2?'w':'-',v->prot&4?'x':'-',v->flags&1?'s':'p',v->off); return n;
  case 24: return ksnprintf(b,max,"%s\n",t->name);
  case 25: return ksnprintf(b,max,"%lu %lu 0 0 0 0 0\n",vs/4096,rss);
  }
  return -EINVAL;
}
// 見つかれば参照を 1 つ増やして返す
struct inode *dir_find(struct inode*d,const char*n){
  if(d->proc) return proc_find(d,n);
  for(struct dentry*e=d->kids;e;e=e->next) if(!strcmp(e->name,n)) return iget(e->ino);
  return NULL;
}

// ---- パス解決 ----
static int walk_path(struct inode*base,const char*path,int follow,struct inode**out,struct inode**par,char*last){
  char*buf=kmalloc(8192); if(!buf) return -ENOMEM; char*p=buf; int links=0,r=0; if(strlen(path)>=4096){ kfree(buf); return -ENAMETOOLONG; }
  strcpy(buf,path); struct inode*cur=iget(*p=='/'?root:base); if(!*p){ r=-ENOENT; goto err; }
  for(;;){
    while(*p=='/') p++;
    if(!*p){ if(par){ r=-EEXIST; goto err; } break; }
    char name[256]; int n=0; while(*p&&*p!='/'){ if(n>=255){ r=-ENAMETOOLONG; goto err; } name[n++]=*p++; } name[n]=0;
    int slash=*p=='/'; char*q=p; while(*q=='/') q++; int final=!*q;
    if(cur->type!=T_DIR){ r=-ENOTDIR; goto err; }
    if(par&&final){ if(!strcmp(name,".")||!strcmp(name,"..")){ r=-EINVAL; goto err; } strcpy(last,name); *par=cur; kfree(buf); return 0; }
    struct inode*nx;
    if(!strcmp(name,".")) continue;
    if(!strcmp(name,"..")) nx=iget(cur->parent?cur->parent:cur); else nx=dir_find(cur,name);
    if(!nx){ r=-ENOENT; goto err; }
    if(nx->type==T_LNK&&(!final||follow||slash)){
      if(++links>20){ iput(nx); r=-ELOOP; goto err; }
      int l=strlen(nx->link),m=strlen(p); if(l+m+2>4096){ iput(nx); r=-ENAMETOOLONG; goto err; }
      memmove(buf+l,p,m+1); memcpy(buf,nx->link,l); p=buf; iput(nx);
      if(*buf=='/'){ iput(cur); cur=iget(root); } continue;
    }
    iput(cur); cur=nx;
    if(slash&&cur->type!=T_DIR){ r=-ENOTDIR; goto err; }
  }
  *out=cur; kfree(buf); return 0;
err: iput(cur); kfree(buf); return r;
}
int namei(struct inode*b,const char*p,int follow,struct inode**out){ return walk_path(b,p,follow,out,NULL,NULL); }
int nameip(struct inode*b,const char*p,struct inode**par,char*last){ return walk_path(b,p,0,NULL,par,last); }
int inode_path(struct inode*d,char*out,int max){
  char*t=kmalloc(4096); int e=4095; if(!t) return -ENOMEM;
  while(d!=root){
    struct inode*p=d->parent; const char*n=NULL; char num[16]; if(!p){ kfree(t); return -ENOENT; }
    if(d->proc==2){ ksnprintf(num,16,"%d",d->pid); n=num; } else for(struct dentry*x=p->kids;x;x=x->next) if(x->ino==d) n=x->name;
    if(!n){ kfree(t); return -ENOENT; } int l=strlen(n); if(e<l+2){ kfree(t); return -ENAMETOOLONG; } e-=l; memcpy(t+e,n,l); t[--e]='/'; d=p;
  }
  if(e==4095) t[--e]='/'; int l=4096-e; if(l>max){ kfree(t); return -ERANGE; } memcpy(out,t+e,l); kfree(t); return l;
}

// ---- 開いているファイル ----
struct file *file_new(void){ struct file*f=kmalloc(sizeof*f); if(f) f->refs=1; return f; }
void file_put(struct file*f){
  if(!f||--f->refs) return;
  if(f->pipe){ struct pipe*p=f->pipe; if(f->wr) p->writers--; if(f->wr!=1) p->readers--; wakeup(p); poll_wake(); if(!p->readers&&!p->writers){ if(f->ino) f->ino->pipe=NULL; kfree(p->buf); kfree(p); } }
  if(f->tty){ if(f->ino->dev==DEV_PTMX) ptmx_close(f->tty); else pts_close(f->tty); } if(f->ino&&f->ino->dev==DEV_INPUT&&f->wr) in_stop();
  if(f->sk) sock_close(f->sk); iput(f->ino); if(f->text) kfree(f->text); kfree(f);
}
static int fd_alloc(struct file*f,int cloexec){ struct files*fs=current->files; for(int i=0;i<NFD;i++) if(!fs->fd[i]){ fs->fd[i]=f; fs->cloexec[i]=cloexec; return i; } return -EMFILE; }
enum { O_CREAT=0100, O_EXCL=0200, O_TRUNC=01000, O_APPEND=02000, O_NONBLOCK=04000, O_DIRECTORY=0200000, O_NOFOLLOW=0400000, O_CLOEXEC=02000000 };
i64 sys_socket(int fam,int type,int proto){
  if(fam!=2) return -EAFNOSUPPORT; int e=0; struct sock*s=sock_new(type&15,proto,&e); if(!s) return e; struct file*f=file_new(); struct inode*i=inode_new(T_SOCK,0777); if(!f||!i){ sock_close(s); if(f) kfree(f); iput(i); return -ENOMEM; }
  i->dev=DEV_SOCK; f->ino=i; f->sk=s; f->flags=2|(type&O_NONBLOCK); int fd=fd_alloc(f,!!(type&O_CLOEXEC)); if(fd<0) file_put(f); return fd; }
// 名前付きパイプ。f->wr: 0=読む 1=書く 2=両方。相手が開くまで待つ (O_NONBLOCK なら待たない)
static int fifo_open(struct file*f){
  struct inode*i=f->ino; struct pipe*p=i->pipe; int m=f->flags&3;
  if(m==1&&(f->flags&O_NONBLOCK)&&(!p||!p->readers)) return -ENXIO;
  if(!p){ p=kmalloc(sizeof*p); if(!p) return -ENOMEM; p->buf=kmalloc(PIPESZ); if(!p->buf){ kfree(p); return -ENOMEM; } i->pipe=p; }
  f->pipe=p; f->wr=m; if(m) p->writers++; if(m!=1) p->readers++; wakeup(p); poll_wake(); if(f->flags&O_NONBLOCK) return 0;
  while(m==0?!p->writers&&p->r==p->w:m==1&&!p->readers) if(sleep_on(p,0)==-EINTR) return -EINTR;
  return 0; }
i64 sys_open(struct inode*base,const char*path,int fl,u32 mode){
  struct inode*i=NULL; int r=namei(base,path,!(fl&O_NOFOLLOW)&&(fl&(O_CREAT|O_EXCL))!=(O_CREAT|O_EXCL),&i);
  if(!r&&(fl&O_CREAT)&&(fl&O_EXCL)){ iput(i); return -EEXIST; }
  if(r==-ENOENT&&(fl&O_CREAT)){
    struct inode*d; char last[256]; r=nameip(base,path,&d,last); if(r) return r;
    if(d->proc){ iput(d); return -EACCES; }
    i=inode_new(T_REG,mode&07777&~current->files->umask); r=i?dir_add(d,last,i):-ENOMEM; iput(d); if(r){ iput(i); return r; }
  } else if(r) return r;
  else if((fl&O_TRUNC)&&i->type==T_REG&&!i->proc&&(fl&3)) inode_trunc(i,0);
  if(i->type==T_LNK){ iput(i); return -ELOOP; }
  if((fl&O_DIRECTORY)&&i->type!=T_DIR){ iput(i); return -ENOTDIR; }
  if(i->type==T_DIR&&(fl&3)){ iput(i); return -EISDIR; }
  if(i->proc>=10&&(fl&3)){ iput(i); return -EACCES; }
  struct file*f=file_new(); if(!f){ iput(i); return -ENOMEM; } f->ino=i; f->flags=fl&~(O_CREAT|O_EXCL|O_TRUNC|O_CLOEXEC);
  if(i->proc>=10){ f->text=kmalloc(16384); int n=f->text?proc_text(i,f->text,16384):-ENOMEM; if(n<0){ file_put(f); return n; }  f->textlen=n; }
  int e=0; if(i->type==T_FIFO) e=fifo_open(f); else if(i->dev==DEV_PTMX) e=ptmx_open(f); else if(i->dev==DEV_PTS) e=pts_open(f,fl&0400); else if(i->dev==DEV_INPUT){ e=in_start(); f->wr=!e; } else if(i->dev==DEV_TTY&&!tty_of(f)) e=-ENXIO; else if(i->dev==DEV_USB) e=usb_init(); else if(i->dev==DEV_USB0) e=usb_open(); else if(i->dev==DEV_HDB) e=hdb_find(); else if(i->dev==DEV_HDA) e=hda_find(); else if(i->dev==DEV_LIVE&&!(BOOT->flags&BF_LIVE)) e=-ENXIO;
  if(e){ file_put(f); return e; }
  int fd=fd_alloc(f,!!(fl&O_CLOEXEC)); if(fd<0) file_put(f); return fd;
}
i64 sys_pipe(u64 u,int fl){
  struct pipe*p=kmalloc(sizeof*p); if(!p) return -ENOMEM; p->buf=kmalloc(PIPESZ); struct file*a=file_new(),*b=file_new();
  if(!p->buf||!a||!b) return -ENOMEM;
  p->readers=p->writers=1; a->pipe=b->pipe=p; b->wr=1; a->flags=fl&O_NONBLOCK; b->flags=(fl&O_NONBLOCK)|1;
  int fd[2]; fd[0]=fd_alloc(a,!!(fl&O_CLOEXEC)); if(fd[0]<0){ file_put(a); file_put(b); return fd[0]; }
  fd[1]=fd_alloc(b,!!(fl&O_CLOEXEC)); if(fd[1]<0){ current->files->fd[fd[0]]=NULL; file_put(a); file_put(b); return fd[1]; }
  return copy_to_user(u,fd,8);
}
static i64 pipe_read(struct file*f,u64 u,u64 n){
  struct pipe*p=f->pipe; if(!n) return 0;
  while(p->r==p->w){ if(!p->writers) return 0; if(f->flags&O_NONBLOCK) return -EAGAIN; if(sleep_on(p,0)==-EINTR) return -ERESTART; }
  u64 k=0; while(k<n&&p->r!=p->w){ u32 o=p->r%PIPESZ; u64 m=MIN(MIN(n-k,p->w-p->r),PIPESZ-o); if(copy_to_user(u+k,p->buf+o,m)) return -EFAULT; p->r+=m; k+=m; }
  wakeup(p); poll_wake(); return k;
}
static i64 pipe_write(struct file*f,u64 u,u64 n){
  struct pipe*p=f->pipe; u64 k=0;
  while(k<n){
    if(!p->readers){ send_sig(current,SIGPIPE); return k?(i64)k:-EPIPE; }
    u32 room=PIPESZ-(p->w-p->r);
    if(!room||(n<=4096&&room<n-k)){ if(f->flags&O_NONBLOCK) return k?(i64)k:-EAGAIN; if(sleep_on(p,0)==-EINTR) return k?(i64)k:-ERESTART; continue; }
    u32 o=p->w%PIPESZ; u64 m=MIN(MIN(n-k,room),PIPESZ-o); if(copy_from_user(p->buf+o,u+k,m)) return k?(i64)k:-EFAULT; p->w+=m; k+=m; wakeup(p); poll_wake();
  }
  return k;
}
// セクタ単位の装置を、バイト単位のファイルとして読む
static i64 blk_read(int(*rd)(u32,void*,u32),u32 secs,u64 u,u64 n,u64 pos){
  u64 end=(u64)secs*512,k=0; if(pos>=end) return 0; n=MIN(n,end-pos); u8*b=kmalloc(65536); if(!b) return -ENOMEM; i64 r=0;
  while(k<n){ u64 a=pos+k; u32 o=a&511,m=MIN(n-k,65536-o); if((r=rd(a>>9,b,(o+m+511)/512))) break; if(copy_to_user(u+k,b+o,m)){ r=-EFAULT; break; } k+=m; }
  kfree(b); return k?(i64)k:r; }
static int rd_live(u32 l,void*b,u32 n){ struct uhdr*h=BOOTHDR; u8*k=P2V(BOOT->initrd+h->isecs*512ULL),*i=P2V(BOOT->initrd); for(u8*o=b;n--;l++,o+=512) memcpy(o,!l?(u8*)h:l<=h->ksecs?k+(l-1)*512ULL:i+(l-1-h->ksecs)*512ULL,512); return 0; }   // CD から読んだ OS 本体 (メモリにある)
static int wr_hda(u32 l,void*b,u32 n){ return l>=hda_secs||n>hda_secs-l?-ENOSPC:disk_rw(l,b,n,1); } static int wr_slot(u32 l,void*b,u32 n){ return slot_rw(l,b,n,1); }
static int rd_slot(u32 l,void*b,u32 n){ return slot_rw(l,b,n,0); }
static i64 blk_write(int(*wr)(u32,void*,u32),u64 u,u64 n,u64 pos){ if((pos|n)&511) return -EINVAL; u8*b=kmalloc(65536); if(!b) return -ENOMEM; u64 k=0; i64 r=0; while(k<n){ u32 m=MIN(n-k,65536); if(copy_from_user(b,u+k,m)){ r=-EFAULT; break; } if((r=wr((pos+k)>>9,b,m/512))) break; k+=m; } kfree(b); return k?(i64)k:r; }
i64 file_read(struct file*f,u64 u,u64 n,i64 off){
  if((f->flags&3)==1) return -EBADF; if(f->pipe) return off>=0?-ESPIPE:pipe_read(f,u,n);
  struct inode*i=f->ino; if(i->type==T_DIR) return -EISDIR; if(n>0x7ffff000) n=0x7ffff000;
  switch(i->dev){
  case DEV_NULL: return 0; case DEV_FULL: case DEV_ZERO: return zero_user(u,n)?-EFAULT:(i64)n; case DEV_PTMX: return ptmx_read(f->tty,u,n,f->flags&O_NONBLOCK); case DEV_INPUT: return in_read(u,n,f->flags&O_NONBLOCK);
  case DEV_TTY: case DEV_CONS: case DEV_PTS: { struct tty*t=tty_of(f); if(!t) return -EIO; t->refs++; i64 r=tty_read(t,u,n,f->flags&O_NONBLOCK); tty_put(t); return r; }
  case DEV_DISPLAY: { char b[80]; u64 l=gfx_info(b,80); if(f->pos>=l) return 0; n=MIN(n,l-f->pos); if(copy_to_user(u,b+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  case DEV_BOOT: { char b[160]; u64 l=boot_info(b,160); if(f->pos>=l) return 0; n=MIN(n,l-f->pos); if(copy_to_user(u,b+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  case DEV_USB: { u32 s; while((s=usb_seq|0x80000000)==f->pos){ if(f->flags&O_NONBLOCK) return -EAGAIN; if(sleep_on(&usb_seq,0)==-EINTR) return -ERESTART; } f->pos=s; return n&&copy_to_user(u,"\n",1)?-EFAULT:(i64)MIN(n,1); }   // 抜き差しがあるまで待つ
  case DEV_SLOT: case DEV_USB0: case DEV_HDB: case DEV_HDA: case DEV_LIVE: { u64 p=off>=0?(u64)off:f->pos; i64 r=i->dev==DEV_SLOT?blk_read(rd_slot,BOOT->slot_secs,u,n,p):i->dev==DEV_USB0?blk_read(usb_read,usb_secs,u,n,p):i->dev==DEV_HDB?blk_read(hdb_read,hdb_secs,u,n,p):i->dev==DEV_HDA?blk_read(hda_read,hda_secs,u,n,p):blk_read(rd_live,1+BOOTHDR->ksecs+BOOTHDR->isecs,u,n,p); if(off<0&&r>0) f->pos+=r; return r; }
  case DEV_KEYMAP: { const char*m=keymap_jp?"jp\n":"us\n"; if(f->pos>=3) return 0; n=MIN(n,3-f->pos); if(copy_to_user(u,m+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  case DEV_RANDOM: for(u64 k=0;k<n;){ u8 b[256]; u64 m=MIN(n-k,256); krand(b,m); if(copy_to_user(u+k,b,m)) return -EFAULT; k+=m; } return n;
  case DEV_SOCK: return sock_rw(f->sk,u,n,f->flags&O_NONBLOCK,0);
  case DEV_NETMON: return net_mon(&f->pos,u,n);
  case DEV_NETCON: { char*b=kmalloc(4096); if(!b) return -ENOMEM; u64 l=net_cons(b,4096); i64 r=0; if(f->pos<l){ n=MIN(n,l-f->pos); r=copy_to_user(u,b+f->pos,n)?-EFAULT:(i64)n; if(r>0) f->pos+=r; } kfree(b); return r; }
  case DEV_NET: case DEV_RESOLV: { char b[400]; u64 l=i->dev==DEV_NET?net_info(b,400):net_resolv(b,400); if(f->pos>=l) return 0; n=MIN(n,l-f->pos); if(copy_to_user(u,b+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  }
  u64 pos=off>=0?(u64)off:f->pos,k=0,size=f->text?f->textlen:i->size;
  while(k<n&&pos+k<size){ u64 o=(pos+k)&4095,m=MIN(MIN(PGSZ-o,n-k),size-pos-k); int e;
    if(f->text) e=copy_to_user(u+k,f->text+pos+k,m); else { u64 p=inode_page(i,(pos+k)>>12,0); e=p?copy_to_user(u+k,(u8*)P2V(p)+o,m):zero_user(u+k,m); }
    if(e) return -EFAULT; k+=m; }
  if(off<0) f->pos+=k; return k;
}
i64 file_write(struct file*f,u64 u,u64 n,i64 off){
  if(!(f->flags&3)) return -EBADF; if(f->pipe) return off>=0?-ESPIPE:pipe_write(f,u,n);
  struct inode*i=f->ino; if(n>0x7ffff000) n=0x7ffff000;
  switch(i->dev){ case DEV_NULL: case DEV_ZERO: case DEV_RANDOM: return n; case DEV_FULL: return -ENOSPC; case DEV_PTMX: return ptmx_write(f->tty,u,n);
  case DEV_TTY: case DEV_CONS: case DEV_PTS: { struct tty*t=tty_of(f); if(!t) return -EIO; t->refs++; i64 r=tty_write(t,u,n,f->flags&O_NONBLOCK); tty_put(t); return r; }
  case DEV_DISPLAY: { char b[16]={0}; int v[2]={0},k=0; if(copy_from_user(b,u,MIN(n,15))) return -EFAULT; for(char*p=b;*p;p++) if(*p>='0'&&*p<='9') v[k]=v[k]*10+*p-'0'; else if(*p=='x'&&!k) k=1; int e=con_mode(v[0],v[1]); return e?e:(i64)n; }
  case DEV_BOOT: { char b[16]={0}; if(copy_from_user(b,u,MIN(n,15))) return -EFAULT; int e=boot_cmd(b); return e?e:(i64)n; }
  case DEV_SOCK: return sock_rw(f->sk,u,n,f->flags&O_NONBLOCK,1);
  case DEV_NET: { char b[96]={0}; if(copy_from_user(b,u,MIN(n,95))) return -EFAULT; int e=net_cmd(b); return e?e:(i64)n; } case DEV_RESOLV: case DEV_NETMON: case DEV_NETCON: return -EACCES;
  case DEV_HDA: if(!(BOOT->flags&BF_LIVE)) return -EACCES; /* 動いているディスクは直接書けない */ __attribute__((fallthrough));
  case DEV_SLOT: { i64 r=blk_write(i->dev==DEV_HDA?wr_hda:wr_slot,u,n,off>=0?(u64)off:f->pos); if(off<0&&r>0) f->pos+=r; return r; } case DEV_USB: case DEV_USB0: case DEV_HDB: case DEV_LIVE: return -EBADF;
  case DEV_KEYMAP: { char b[2]={0}; if(n&&copy_from_user(b,u,1)) return -EFAULT; if(*b=='j') keymap_jp=1; else if(*b=='u') keymap_jp=0; return n; } }
  u8*b=kmalloc(4096); if(!b) return -ENOMEM; if(off<0&&(f->flags&O_APPEND)) f->pos=i->size; u64 pos=off>=0?(u64)off:f->pos,k=0; i64 r=0;
  while(k<n){ u64 m=MIN(PGSZ-((pos+k)&4095),n-k); if(copy_from_user(b,u+k,m)){ r=-EFAULT; break; } r=inode_write(i,b,pos+k,m); if(r<0) break; k+=r; }
  kfree(b); if(off<0) f->pos+=k; return k?(i64)k:r;
}
int file_poll(struct file*f){
  if(f->pipe){ struct pipe*p=f->pipe; if(f->wr==2) return 4|(p->r!=p->w?1:0); if(f->wr) return !p->readers?8:(PIPESZ-(p->w-p->r)>=4096?4:0); return (p->r!=p->w?1:0)|(!p->writers?16:0); }
  switch(f->ino->dev){ case DEV_TTY: case DEV_CONS: case DEV_PTS: { struct tty*t=tty_of(f); return t?tty_poll(t):16; } case DEV_PTMX: return ptmx_poll(f->tty); case DEV_INPUT: return in_ready(); case DEV_SOCK: return sock_poll(f->sk); } return 5;
}
struct dent { u64 ino; i64 off; u16 len; u8 type; char name[]; } __attribute__((packed));
static int emit(u64 u,u64 n,u64*k,u64 ino,u64 off,int type,const char*name){
  u8 b[300]; struct dent*d=(void*)b; int l=(19+strlen(name)+1+7)&~7; if(*k+l>n) return -EINVAL; memset(b,0,sizeof b); d->ino=ino; d->off=off; d->len=l; d->type=type; strcpy(d->name,name);
  if(copy_to_user(u+*k,b,l)) return -EFAULT; *k+=l; return 0;
}
i64 sys_getdents(struct file*f,u64 u,u64 n){
  struct inode*d=f->ino; if(!d||d->type!=T_DIR) return -ENOTDIR; u64 k=0; int r=0;
#define EM(ino,seq,ty,nm) if((r=emit(u,n,&k,ino,seq,ty,nm))) goto out; f->pos=seq
  if(f->pos<1){ EM(d->num,1,T_DIR,"."); } if(f->pos<2){ EM(d->parent?d->parent->num:d->num,2,T_DIR,".."); }
  if(d->proc==1){
    for(int i=0;pr[i].n;i++) if(f->pos<3+(u64)i){ EM(100+i,3+i,T_REG,pr[i].n); }
    if(f->pos<50){ EM(99,50,T_LNK,"self"); }
    for(;;){ struct task*b=NULL; for(struct task*t=tasks;t;t=t->next) if(t->leader==t&&(u64)t->pid+100>f->pos&&(!b||t->pid<b->pid)) b=t; if(!b) break; char s[16]; ksnprintf(s,16,"%d",b->pid); EM(1000+b->pid,b->pid+100,T_DIR,s); }
  } else if(d->proc==2){ for(int i=0;pp[i].n;i++) if(f->pos<3+(u64)i){ EM(100+i,3+i,T_REG,pp[i].n); } }
  else for(struct dentry*e=d->kids;e;e=e->next) if(e->seq>f->pos){ EM(e->ino->num,e->seq,e->ino->type,e->name); }
out: return k?(i64)k:r;
}

// ---- 初期ツリー ----
static struct inode *mkdirs(const char*path){      // 参照は木が持つものを借りる
  struct inode*d=root; char n[256];
  while(*path){ while(*path=='/') path++; if(!*path) break; int k=0; while(*path&&*path!='/') n[k++]=*path++; n[k]=0; if(!strcmp(n,".")) continue;
    struct inode*c=dir_find(d,n); if(!c){ c=inode_new(T_DIR,0755); dir_add(d,n,c); } iput(c); d=c; }
  return d;
}
static void put_file(const char*path,int type,u32 mode,const u8*data,u64 size,const char*link){
  char dir[512]; strcpy(dir,path); int l=strlen(dir); while(l&&dir[l-1]=='/') dir[--l]=0; int s=l; while(s&&dir[s-1]!='/') s--;
  if(type==T_DIR){ struct inode*d=mkdirs(dir); d->mode=mode|T_DIR<<12; return; }
  char name[256]; strcpy(name,dir+s); dir[s]=0; struct inode*d=mkdirs(dir); dir_del(d,name);
  struct inode*i=inode_new(type,mode); if(link){ i->link=kmalloc(strlen(link)+1); strcpy(i->link,link); i->size=strlen(link); } else inode_write(i,data,0,size); dir_add(d,name,i); iput(i);
}
static u64 oct(const u8*s,int n){ u64 v=0; for(;n--&&*s;s++) if(*s>='0'&&*s<='7') v=v*8+*s-'0'; return v; }
void fs_load_tar(u8*t,u64 n){
  for(u64 o=0;o+512<=n&&t[o];){ u8*h=t+o; u64 sz=oct(h+124,12); char nm[260]={0}; if(h[345]){ memcpy(nm,h+345,155); int l=strlen(nm); nm[l]='/'; memcpy(nm+l+1,h,100); } else memcpy(nm,h,100);
    char lk[101]={0}; memcpy(lk,h+157,100); u32 m=oct(h+100,8)&07777;
    if(h[156]=='5') put_file(nm,T_DIR,m,NULL,0,NULL); else if(h[156]=='2') put_file(nm,T_LNK,0777,NULL,0,lk); else if(h[156]=='0'||!h[156]) put_file(nm,T_REG,m,h+512,sz,NULL);
    o+=512+((sz+511)&~511ULL); }
}
static void dev(const char*n,int k){ struct inode*d=mkdirs("dev"),*i=inode_new(T_CHR,0666); i->dev=k; dir_add(d,n,i); iput(i); }
void pts_node(int n,int add){ char b[8]; ksnprintf(b,8,"%d",n); struct inode*d=mkdirs("dev/pts"); if(!add){ dir_del(d,b); return; } struct inode*i=inode_new(T_CHR,0620); i->dev=DEV_PTS; i->pid=n; dir_add(d,b,i); iput(i); }
void fs_init(void){
  root=inode_new(T_DIR,0755); root->parent=root; root->nlink=1; mkdirs("tmp"); mkdirs("home"); mkdirs("etc"); mkdirs("bin");
  dev("null",DEV_NULL); dev("zero",DEV_ZERO); dev("full",DEV_FULL); dev("random",DEV_RANDOM); dev("urandom",DEV_RANDOM); dev("tty",DEV_TTY); dev("console",DEV_CONS); dev("ptmx",DEV_PTMX); dev("input",DEV_INPUT); mkdirs("dev/pts"); dev("keymap",DEV_KEYMAP); dev("display",DEV_DISPLAY); dev("boot",DEV_BOOT); dev("slot",DEV_SLOT); dev("usb",DEV_USB); dev("usb0",DEV_USB0); dev("hdb",DEV_HDB); dev("hda",DEV_HDA); dev("live",DEV_LIVE); dev("net",DEV_NET); dev("resolv",DEV_RESOLV); dev("netmon",DEV_NETMON); dev("netcon",DEV_NETCON);
  struct inode*p=mkdirs("proc"); p->proc=1;
}

// ---- /home の保存: 2 面を交互に使い、書き込み中に電源が切れても古い面が残る ----
// 目印の "KASANE1" は旧名 (KasaneOS)。変えると前に保存した /home が読めなくなるので、そのまま使う
struct hdr { char magic[8]; u64 gen,len,sum; };
struct rec { u32 type,mode,plen; u32 pad; u64 size,mtime; };
static u64 gen;
static u32 slot_lba(int s){ return BOOT->data_lba+s*(BOOT->data_secs/2); }
static u64 slot_max(void){ return BOOT->data_secs/2*512ULL; }
struct wr { u32 lba; u64 n,len,sum,max; u8*buf; int err; };
static void wput(struct wr*w,const void*d,u64 n){
  const u8*b=d; if(w->len+n>w->max-512){ w->err=1; return; } w->len+=n;
  while(n){ u64 m=MIN(n,65536-w->n); memcpy(w->buf+w->n,b,m); for(u64 i=0;i<m;i++) w->sum=(w->sum^b[i])*0x100000001b3ULL; w->n+=m; b+=m; n-=m;
    if(w->n==65536){ if(disk_rw(w->lba,w->buf,128,1)) w->err=1; w->lba+=128; w->n=0; } }
}
static void save_dir(struct wr*w,struct inode*d,char*path,int l){
  for(struct dentry*e=d->kids;e;e=e->next){ struct inode*i=e->ino; int k=strlen(e->name); if(l+k+2>1000) continue; if(l) path[l]='/'; int at=l?l+1:0; strcpy(path+at,e->name); int pl=at+k;
    if(i->type!=T_REG&&i->type!=T_DIR&&i->type!=T_LNK) continue;
    struct rec r={i->type,i->mode&07777,pl,0,i->type==T_REG?i->size:i->type==T_LNK?strlen(i->link):0,i->mtime}; wput(w,&r,sizeof r); wput(w,path,pl);
    if(i->type==T_LNK) wput(w,i->link,r.size);
    if(i->type==T_REG){ static const u8 z[4096]; for(u64 o=0;o<i->size;o+=PGSZ){ u64 p=inode_page(i,o>>12,0); wput(w,p?P2V(p):z,MIN(PGSZ,i->size-o)); } }
    if(i->type==T_DIR) save_dir(w,i,path,pl); }
}
int home_save(void){
  if(BOOT->flags&BF_LIVE) return 0;   // CD から試しているときは保存先がない
  if(!BOOT->data_secs){ kprintf("homefs: no IDE disk, /home was NOT saved\n"); return -EIO; } struct wr w={0}; int s=(gen+1)&1; w.lba=slot_lba(s)+1; w.max=slot_max(); w.sum=0xcbf29ce484222325ULL; w.buf=kmalloc(65536); char*path=kmalloc(1024); if(!w.buf||!path){ kfree(w.buf); kfree(path); kprintf("homefs: out of memory, /home was NOT saved\n"); return -ENOMEM; }
  save_dir(&w,mkdirs("home"),path,0);
  if(w.n&&!w.err&&disk_rw(w.lba,w.buf,(w.n+511)/512,1)) w.err=1;
  if(!w.err){ memset(w.buf,0,512); struct hdr*h=(void*)w.buf; memcpy(h->magic,"KASANE1",8); h->gen=gen+1; h->len=w.len; h->sum=w.sum; if(disk_rw(slot_lba(s),h,1,1)) w.err=1; else gen++; }
  if(w.err) kprintf("homefs: /home could not be saved (disk full or I/O error)\n"); kfree(w.buf); kfree(path); return w.err?-EIO:0;
}
void home_load(void){
  if(!BOOT->data_secs) return; struct hdr h[2]; u8*b=kmalloc(512);
  for(int s=0;s<2;s++){ if(disk_rw(slot_lba(s),b,1,0)){ kprintf("homefs: no IDE disk found, files in /home will be LOST at power off\n"); BOOT->data_secs=0; kfree(b); return; } memcpy(&h[s],b,sizeof h[s]); if(memcmp(h[s].magic,"KASANE1",8)||h[s].len>slot_max()-512) h[s].gen=0; }
  kfree(b);
  for(int t=0;t<2;t++){
    int s=h[0].gen>h[1].gen?0:1; if(!h[s].gen) return; u64 secs=(h[s].len+511)/512; struct inode*tmp=inode_new(T_REG,0); u8*c=kmalloc(65536); int bad=0;
    for(u64 o=0;o<secs&&!bad;o+=128){ u32 k=MIN(128,secs-o); if(disk_rw(slot_lba(s)+1+o,c,k,0)||inode_write(tmp,c,o*512,k*512)<0) bad=1; }
    u64 sum=0xcbf29ce484222325ULL; for(u64 o=0;o<h[s].len&&!bad;o+=65536){ u64 k=MIN(65536,h[s].len-o); inode_read(tmp,c,o,k); for(u64 i=0;i<k;i++) sum=(sum^c[i])*0x100000001b3ULL; }
    kfree(c);
    if(bad||sum!=h[s].sum){ kprintf("homefs: slot %d is damaged, trying the older one\n",s); h[s].gen=0; iput(tmp); continue; }
    char*p=kmalloc(1100),*lk=kmalloc(4097); strcpy(p,"home/");
    for(u64 o=0;o<h[s].len;){ struct rec r; inode_read(tmp,&r,o,sizeof r); o+=sizeof r; inode_read(tmp,p+5,o,MIN(r.plen,1000)); p[5+MIN(r.plen,1000)]=0; o+=r.plen; struct inode*i;
      if(r.type==T_LNK){ memset(lk,0,4097); inode_read(tmp,lk,o,MIN(r.size,4096)); put_file(p,T_LNK,0777,NULL,0,lk); }
      else { put_file(p,r.type,r.mode,NULL,0,NULL);
        if(!namei(root,p,0,&i)){ if(r.type==T_REG){ u8*x=kmalloc(4096); for(u64 q=0;q<r.size;q+=PGSZ){ u64 k=MIN(PGSZ,r.size-q); inode_read(tmp,x,o+q,k); inode_write(i,x,q,k); } kfree(x); } i->mtime=r.mtime; iput(i); } }
      o+=r.size; }
    gen=h[s].gen; kfree(p); kfree(lk); iput(tmp); return;
  }
}
