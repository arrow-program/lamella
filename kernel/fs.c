// File system: the folder tree + /dev + /proc + pipes. File contents and saving are in kernel/disk.c
#include "k.h"
struct inode *root; static u64 inum=1; static int building=1;   // building: while the contents of the system are being listed
struct inode *inode_new(int type,u32 mode){
  struct inode*i=kmalloc(sizeof*i); if(!i) return NULL; i->type=type; i->mode=mode|type<<12; i->refs=1; i->num=++inum; i->mtime=wall_ns(); i->seq=2; if(current) i->uid=current->fsuid,i->gid=current->fsgid; return i;
}
// ---- Permissions. The user 0 (root) may do everything ----
int in_group(u32 g){ if(current->fsgid==g) return 1; for(int k=0;k<current->ngrp;k++) if(current->grp[k]==g) return 1; return 0; }
int owns(struct inode*i){ return !current||!current->fsuid||current->fsuid==i->uid; }
int perm(struct inode*i,int m){ if(!current||!current->fsuid) return (m&1)&&i->type==T_REG&&!(i->mode&0111)?-EACCES:0; u32 b=current->fsuid==i->uid?i->mode>>6:in_group(i->gid)?i->mode>>3:i->mode; return (b&m)==(u32)m?0:-EACCES; }
int can_del(struct inode*d,struct inode*i){ int e=perm(d,3); return e?e:(d->mode&01000)&&!owns(d)&&!owns(i)?-EPERM:0; }   // In a folder with the sticky bit (/tmp), only things of your own
struct inode *iget(struct inode*i){ if(i) i->refs++; return i; }
void iput(struct inode*i){
  if(!i||--i->refs) return;
  inode_free(i); if(i->link) kfree(i->link); kfree(i);
}

// ---- Directories ----
int dir_add(struct inode*d,const char*n,struct inode*i){
  if(!d->nlink) return -ENOENT; int r; if(!building&&d->vol!=i->vol&&(r=fs_move(i,d->vol))) return r;
  struct dentry*e=kmalloc(sizeof*e+strlen(n)+1); if(!e) return -ENOMEM; strcpy(e->name,n); e->ino=iget(i); e->seq=++d->seq; e->sys=building;
  if(d->last) d->last->next=e; else d->kids=e; d->last=e; i->nlink++; d->mtime=wall_ns(); if(i->type==T_DIR) i->parent=d; fs_touch(i); return 0;
}
int dir_del(struct inode*d,const char*n){
  struct dentry*b=NULL; for(struct dentry*e=d->kids;e;b=e,e=e->next) if(!strcmp(e->name,n)){
    if(e->sys&&!building&&!e->ino->vol){ struct gone*g=kmalloc(sizeof*g+strlen(n)+1); if(!g) return -ENOMEM; strcpy(g->name,n); g->next=d->gone; d->gone=g; }   // Remember that a system file was deleted
    if(b) b->next=e->next; else d->kids=e->next; if(d->last==e) d->last=b; fs_touch(e->ino); struct inode*i=e->ino; i->nlink--; if(i->type==T_DIR){ i->parent=NULL; if(i->refs==1) while(i->kids){ i->kids->sys=0; struct inode*k=i->kids->ino; if(k->type==T_DIR&&k->kids){ struct dentry*x=i->kids; i->kids=x->next; k->parent=NULL; if(i->last==x) i->last=NULL; x->next=NULL; struct dentry*t=k->kids; while(t->next) t=t->next; t->next=i->kids; if(!i->last) i->last=t; i->kids=k->kids; k->kids=k->last=NULL; k->nlink--; iput(k); kfree(x); } else dir_del(i,i->kids->name); } }
    iput(i); kfree(e); d->mtime=wall_ns(); return 0; }
  return -ENOENT;
}

// ---- /proc: contents are made when opened. proc=1 is /proc itself, 2 is /proc/PID, 10 and up are files ----
static const struct { const char*n; int k; } pr[]={{"meminfo",10},{"uptime",11},{"version",12},{"mounts",13},{"cpuinfo",14},{"loadavg",15},{"stat",16},{"filesystems",17},{"missing",18},{NULL,0}},
  pp[]={{"stat",20},{"status",21},{"cmdline",22},{"maps",23},{"comm",24},{"statm",25},{NULL,0}}, pd[]={{"task",4},{"fd",5},{NULL,0}};   // pd: folders inside /proc/PID
static struct inode *pnode(int type,int proc,int pid){ struct inode*i=inode_new(type,type==T_DIR?0555:type==T_LNK?0777:0444); if(i){ struct task*t=pid?find_task(pid):NULL; i->uid=t?t->euid:0; i->gid=t?t->egid:0; if(proc==5) i->mode=0500|T_DIR<<12; if(proc==23) i->mode=0400|T_REG<<12; i->proc=proc; i->pid=pid; i->nlink=1; i->num=0x10000000ULL+pid*256+proc; } return i; }
static void file_name(struct file*f,char*b,int max){ if(f->ino&&f->ino->type==T_DIR&&inode_path(f->ino,b,max)>0) return; if(f->ino&&f->ino->dev==DEV_PTS) ksnprintf(b,max,"/dev/pts/%d",f->ino->pid); else if(f->ino&&(f->ino->dev==DEV_CONS||f->ino->dev==DEV_TTY)) ksnprintf(b,max,"/dev/%s",f->ino->dev==DEV_CONS?"console":"tty"); else ksnprintf(b,max,"%s:[%lu]",f->pipe?"pipe":f->ux||f->sk?"socket":"file",f->ino?f->ino->num:0); }
static struct inode *proc_find(struct inode*d,const char*n){
  if(d->proc==1){
    if(!strcmp(n,"self")){ struct inode*i=pnode(T_LNK,3,0); if(i){ i->link=kmalloc(16); ksnprintf(i->link,16,"%d",current->tgid); } return i; }
    if(*n>='0'&&*n<='9'){ int p=0; for(;*n;n++){ if(*n<'0'||*n>'9') return NULL; p=p*10+*n-'0'; } struct task*t=find_task(p); if(!t||t->leader!=t) return NULL; struct inode*i=pnode(T_DIR,2,p); if(i) i->parent=d; return i; }
    for(int k=0;pr[k].n;k++) if(!strcmp(pr[k].n,n)) return pnode(T_REG,pr[k].k,0);
  } else if(d->proc==4||d->proc==5){ int p=0; if(!*n) return NULL; for(;*n;n++){ if(*n<'0'||*n>'9'||p>9999999) return NULL; p=p*10+*n-'0'; } struct task*t=find_task(d->pid),*q; struct inode*i=NULL;
    if(d->proc==4){ if(t&&(q=find_task(p))&&q->tgid==t->tgid&&(i=pnode(T_DIR,2,p))) i->parent=d; } else if(t&&t->files&&p<t->files->n&&t->files->fd[p]&&(i=pnode(T_LNK,3,0))){ i->link=kmalloc(256); if(!i->link){ iput(i); return NULL; } file_name(t->files->fd[p],i->link,256); i->size=strlen(i->link); } return i;
  } else {
    for(int k=0;pd[k].n;k++) if(!strcmp(pd[k].n,n)){ struct inode*i=pnode(T_DIR,pd[k].k,d->pid); if(i) i->parent=d->parent; return i; }
    if(!strcmp(n,"cwd")||!strcmp(n,"root")){ struct task*t=find_task(d->pid); struct inode*i=pnode(T_LNK,3,0); if(i){ i->link=kmalloc(4096); strcpy(i->link,"/"); if(*n=='c'&&t&&t->files&&inode_path(t->files->cwd,i->link,4096)<0) strcpy(i->link,"/"); } return i; }
    if(!strcmp(n,"exe")){ struct task*t=find_task(d->pid); struct inode*i=pnode(T_LNK,3,0); if(i){ i->link=kmalloc(512); strcpy(i->link,t?t->exe:""); } return i; }
    for(int k=0;pp[k].n;k++) if(!strcmp(pp[k].n,n)) return pnode(T_REG,pp[k].k,d->pid);
  }
  return NULL;
}
static void cpuid(u32 l,u32*r){ __asm__("cpuid":"=a"(r[0]),"=b"(r[1]),"=c"(r[2]),"=d"(r[3]):"a"(l),"c"(0)); }
static int cpuinfo(char*b,int max,int c){   // What this CPU really has. Start scripts and programs look for names in "flags"
  static const struct { u8 w,bit,avx; const char*n; } f[]={{0,0,0,"fpu"},{0,4,0,"tsc"},{0,5,0,"msr"},{0,6,0,"pae"},{0,8,0,"cx8"},{0,9,0,"apic"},{0,11,0,"sep"},{0,13,0,"pge"},{0,15,0,"cmov"},{0,16,0,"pat"},{0,19,0,"clflush"},{0,23,0,"mmx"},{0,24,0,"fxsr"},{0,25,0,"sse"},{0,26,0,"sse2"},{3,11,0,"syscall"},{3,20,0,"nx"},{3,29,0,"lm"},{1,0,0,"pni"},{1,1,0,"pclmulqdq"},{1,9,0,"ssse3"},{1,12,1,"fma"},{1,13,0,"cx16"},{1,19,0,"sse4_1"},{1,20,0,"sse4_2"},{1,22,0,"movbe"},{1,23,0,"popcnt"},{1,25,0,"aes"},{1,26,1,"xsave"},{1,28,1,"avx"},{1,29,1,"f16c"},{1,30,0,"rdrand"},{4,0,0,"lahf_lm"},{4,5,0,"abm"},{2,3,0,"bmi1"},{2,5,1,"avx2"},{2,8,0,"bmi2"},{2,9,0,"erms"},{2,18,0,"rdseed"},{2,19,0,"adx"},{2,29,0,"sha_ni"}};
  u32 a[4],v[4],x[4],s[4]={0},e[4],w[5]; char ven[13]={0},name[49]={0}; cpuid(0,v); memcpy(ven,&v[1],4); memcpy(ven+4,&v[3],4); memcpy(ven+8,&v[2],4); cpuid(1,a); if(v[0]>=7) cpuid(7,s); cpuid(0x80000000,x); cpuid(0x80000001,e); if(x[0]>=0x80000004) for(int i=0;i<3;i++) cpuid(0x80000002+i,x),memcpy(name+i*16,x,16); w[0]=a[3]; w[1]=a[2]; w[2]=s[1]; w[3]=e[3]; w[4]=e[2];
  int fam=a[0]>>8&15,mod=a[0]>>4&15; if(fam==6||fam==15) mod|=a[0]>>12&0xf0; if(fam==15) fam+=a[0]>>20&255; char*nm=name; while(*nm==' ') nm++; int n=ksnprintf(b,max,"processor\t: %d\nvendor_id\t: %s\nrun family\t: %d\nmodel\t\t: %d\nmodel name\t: %s\nstepping\t: %d\nphysical id\t: 0\nsiblings\t: %d\ncore id\t\t: %d\nrun cores\t: %d\nflags\t\t:",c,ven,fam,mod,*nm?nm:"x86-64 CPU",a[0]&15,nrun,c,nrun);
  for(int i=0;i<(int)(sizeof f/sizeof*f);i++) if((w[f[i].w]>>f[i].bit&1)&&(!f[i].avx||(a[2]>>27&1))) n+=ksnprintf(b+n,max-n," %s",f[i].n); return n+ksnprintf(b+n,max-n,"\n\n"); }
static int proc_text(struct inode*i,char*b,int max){
  struct task*t=i->pid?find_task(i->pid):NULL; if(i->proc>=20&&!t) return -ESRCH;
  static const char st[]="RSTZ"; u64 up=now_ns(); int n=0;
  int state=t?(t->state==RUN?'R':st[t->state]):0; u64 rss=t&&t->mm?t->mm->rss:0,vs=0; if(t&&t->mm) for(struct vma*v=t->mm->vmas;v;v=v->next) vs+=v->end-v->start;
  switch(i->proc){
  case 10: { u64 w[5]; swap_info(w); return ksnprintf(b,max,"MemTotal:       %8lu kB\nMemFree:        %8lu kB\nMemAvailable:   %8lu kB\nBuffers:               0 kB\nCached:         %8lu kB\nSwapCached:            0 kB\nShmem:                 0 kB\nSReclaimable:          0 kB\nSwapTotal:      %8lu kB\nSwapFree:       %8lu kB\nZswap:          %8lu kB\nZswapped:       %8lu kB\n",total_pages_count*4,free_pages_count*4,(free_pages_count+fs_cached())*4,fs_cached()*4,w[0]*4,(w[0]-w[1])*4,w[3]*4,w[2]*4); }
  case 11: return ksnprintf(b,max,"%lu.%02lu 0.00\n",up/1000000000,up/10000000%100);
  case 12: return ksnprintf(b,max,"Lamella version %s (Linux ABI 6.1.0 compatible)\n",VERSION);
  case 13: return ksnprintf(b,max,"lamfs / lamfs rw 0 0\nproc /proc proc rw 0 0\ndevfs /dev devfs rw 0 0\ntmpfs /tmp tmpfs rw 0 0\n");
  case 14: for(int c=0;c<nrun&&max-n>1600;c++) n+=cpuinfo(b+n,max-n,c); return n;
  case 15: return ksnprintf(b,max,"0.00 0.00 0.00 1/1 1\n");
  case 16: { u64 u=0,s=0; for(struct task*q=tasks;q;q=q->next) u+=q->utime,s+=q->stime; u64 all=ticks*nrun; n=ksnprintf(b,max,"cpu  %lu 0 %lu %lu 0 0 0 0 0 0\n",u,s,all>u+s?all-u-s:0); for(int c=0;c<nrun;c++){ u64 a=cpus[c].ut,k=c?0:s; n+=ksnprintf(b+n,max-n,"cpu%d %lu 0 %lu %lu 0 0 0 0 0 0\n",c,a,k,ticks>a+k?ticks-a-k:0); } return n+ksnprintf(b+n,max-n,"btime %lu\n",(wall_ns()-up)/1000000000); }
  case 18: for(int k=0;k<512;k++) if(sys_missing[k>>3]>>(k&7)&1) n+=ksnprintf(b+n,max-n,"%d\n",k); return n;
  case 17: return ksnprintf(b,max,"\tlamfs\nnodev\tproc\nnodev\ttmpfs\n");
  case 20: return ksnprintf(b,max,"%d (%s) %c %d %d %d 1025 0 0 0 0 0 0 %lu %lu 0 0 20 0 %d 0 %lu %lu %lu 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 0 0 0 0 0 0\n",t->pid,t->name,state,t->parent?t->parent->pid:0,t->pgid,t->sid,t->utime,t->stime,t->live,t->start,vs,rss);
  case 21: return ksnprintf(b,max,"Name:\t%s\nState:\t%c\nTgid:\t%d\nPid:\t%d\nPPid:\t%d\nUid:\t%d\t%d\t%d\t%d\nGid:\t%d\t%d\t%d\t%d\nVmSize:\t%lu kB\nVmRSS:\t%lu kB\nThreads:\t%d\n",t->name,state,t->tgid,t->pid,t->parent?t->parent->pid:0,t->uid,t->euid,t->suid,t->fsuid,t->gid,t->egid,t->sgid,t->fsgid,vs/1024,rss*4,t->live);
  case 22: n=MIN(t->cmdlen,max); memcpy(b,t->cmd,n); return n;
  case 23: if(t->mm) for(struct vma*v=t->mm->vmas;v&&n<max-100;v=v->next) n+=ksnprintf(b+n,max-n,"%012lx-%012lx %c%c%c%c %08lx 00:00 0\n",v->start,v->end,v->prot&1?'r':'-',v->prot&2?'w':'-',v->prot&4?'x':'-',v->flags&1?'s':'p',v->off); return n;
  case 24: return ksnprintf(b,max,"%s\n",t->name);
  case 25: return ksnprintf(b,max,"%lu %lu 0 0 0 0 0\n",vs/4096,rss);
  }
  return -EINVAL;
}
// If found, adds one reference and returns it
struct inode *dir_find(struct inode*d,const char*n){
  if(d->proc) return proc_find(d,n);
  for(struct dentry*e=d->kids;e;e=e->next) if(!strcmp(e->name,n)) return iget(e->ino);
  return NULL;
}

// ---- Resolving paths ----
static struct inode*usr_bin(struct inode*d,const char*n){   // If it is not in /bin, look in /usr/bin (Debian puts things in /usr, and scripts say #!/bin/bash and so on)
  if(d->parent!=root) return NULL; struct inode*b=dir_find(root,"bin"),*u=NULL,*x=NULL,*r=NULL; if(b==d&&(u=dir_find(root,"usr"))&&u->type==T_DIR&&(x=dir_find(u,"bin"))&&x->type==T_DIR) r=dir_find(x,n); iput(b); iput(u); iput(x); return r; }
static int walk_path(struct inode*base,const char*path,int follow,struct inode**out,struct inode**par,char*last){
  char*buf=kmalloc(8192); if(!buf) return -ENOMEM; char*p=buf; int links=0,r=0; if(strlen(path)>=4096){ kfree(buf); return -ENAMETOOLONG; }
  strcpy(buf,path); struct inode*cur=iget(*p=='/'?root:base); if(!*p){ r=-ENOENT; goto err; }
  for(;;){
    while(*p=='/') p++;
    if(!*p){ if(par){ r=-EEXIST; goto err; } break; }
    char name[256]; int n=0; while(*p&&*p!='/'){ if(n>=255){ r=-ENAMETOOLONG; goto err; } name[n++]=*p++; } name[n]=0;
    int slash=*p=='/'; char*q=p; while(*q=='/') q++; int final=!*q;
    if(cur->type!=T_DIR){ r=-ENOTDIR; goto err; } if((r=perm(cur,1))) goto err;
    if(par&&final){ if(!strcmp(name,".")||!strcmp(name,"..")){ r=-EINVAL; goto err; } strcpy(last,name); *par=cur; kfree(buf); return 0; }
    struct inode*nx;
    if(!strcmp(name,".")) continue;
    if(!strcmp(name,"..")) nx=iget(cur->parent?cur->parent:cur); else if(!(nx=dir_find(cur,name))) nx=usr_bin(cur,name);
    if(!nx){ r=-ENOENT; goto err; }
    if(nx->type==T_LNK&&(!final||follow||slash)){
      if((cur->mode&01002)==01002&&current&&nx->uid!=current->fsuid&&nx->uid!=cur->uid){ iput(nx); r=-EACCES; goto err; }   // In /tmp, links made by someone else are not followed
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

// ---- Open files ----
struct file *file_new(void){ struct file*f=kmalloc(sizeof*f); if(f) f->refs=1; return f; }
void file_put(struct file*f){
  if(!f||--f->refs) return; if(f->watched) ev_forget(f); if(f->ev) ev_close(f->ev);
  if(f->pipe){ struct pipe*p=f->pipe; if(f->wr) p->writers--; if(f->wr!=1) p->readers--; wakeup(p); poll_wake_on(p); if(!p->readers&&!p->writers){ if(f->ino) f->ino->pipe=NULL; kfree(p->buf); kfree(p); } }
  if(f->tty){ if(f->ino->dev==DEV_PTMX) ptmx_close(f->tty); else pts_close(f->tty); } if(f->ino&&f->ino->dev==DEV_INPUT&&f->wr) in_stop();
  if(f->sk) sock_close(f->sk); if(f->ux) ux_close(f->ux); iput(f->ino); if(f->text) kfree(f->text); kfree(f);
}
int fd_room(struct files*fs,u32 n){   // Makes the table large enough for n files
  if(n<=(u32)fs->n) return 0; if(n>NFD) return -EMFILE; int k=MAX(fs->n,64); while((u32)k<n) k*=2; struct file**a=kmalloc(k*9ULL); if(!a) return -ENOMEM; memset(a,0,k*9ULL); if(fs->n){ memcpy(a,fs->fd,fs->n*8); memcpy((u8*)(a+k),fs->cloexec,fs->n); kfree(fs->fd); } fs->fd=a; fs->cloexec=(u8*)(a+k); fs->n=k; return 0; }
struct files*files_new(const struct files*o){ struct files*f=kmalloc(sizeof*f); if(!f) return NULL; memset(f,0,sizeof*f); f->refs=1; f->umask=o?o->umask:022; if(fd_room(f,o?o->n:64)){ kfree(f); return NULL; } if(o){ memcpy(f->fd,o->fd,o->n*8); memcpy(f->cloexec,o->cloexec,o->n); for(int i=0;i<o->n;i++) if(f->fd[i]) f->fd[i]->refs++; } f->cwd=iget(o?o->cwd:root); return f; }
int fd_alloc(struct file*f,int cloexec){ struct files*fs=current->files; int i=0; while(i<fs->n&&fs->fd[i]) i++; if(i==fs->n){ int e=fd_room(fs,i+1); if(e) return e; } fs->fd[i]=f; fs->cloexec[i]=cloexec; return i; }
enum { O_CREAT=0100, O_EXCL=0200, O_TRUNC=01000, O_APPEND=02000, O_NONBLOCK=04000, O_DIRECTORY=0200000, O_NOFOLLOW=0400000, O_CLOEXEC=02000000 };
i64 sys_socket(int fam,int type,int proto){
  if(fam==1) return ux_socket(type,0); if(fam!=2) return -EAFNOSUPPORT; int e=0; struct sock*s=sock_new(type&15,proto,&e); if(!s) return e; struct file*f=file_new(); struct inode*i=inode_new(T_SOCK,0777); if(!f||!i){ sock_close(s); if(f) kfree(f); iput(i); return -ENOMEM; }
  i->dev=DEV_SOCK; f->ino=i; f->sk=s; f->flags=2|(type&O_NONBLOCK); int fd=fd_alloc(f,!!(type&O_CLOEXEC)); if(fd<0) file_put(f); return fd; }
// Named pipe. f->wr: 0=read 1=write 2=both. Waits for the other side to open it (not with O_NONBLOCK)
static int fifo_open(struct file*f){
  struct inode*i=f->ino; struct pipe*p=i->pipe; int m=f->flags&3;
  if(m==1&&(f->flags&O_NONBLOCK)&&(!p||!p->readers)) return -ENXIO;
  if(!p){ p=kmalloc(sizeof*p); if(!p) return -ENOMEM; p->buf=kbig(PIPESZ); if(!p->buf){ kfree(p); return -ENOMEM; } i->pipe=p; }
  f->pipe=p; f->wr=m; if(m) p->writers++; if(m!=1) p->readers++; wakeup(p); poll_wake_on(p); if(f->flags&O_NONBLOCK) return 0;
  while(m==0?!p->writers&&p->r==p->w:m==1&&!p->readers) if(sleep_on(p,0)==-EINTR) return -EINTR;
  return 0; }
static int fd_path(const char*p){   // The number that /dev/fd/3 or /dev/stdin points to. -1 if it is something else
  static const char*const h[]={"/dev/fd/","/proc/self/fd/","/dev/stdin","/dev/stdout","/dev/stderr"}; for(int k=0;k<5;k++){ int l=strlen(h[k]); if(strncmp(p,h[k],l)) continue; p+=l; if(k>1) return *p?-1:k-2; int v=0; if(!*p) return -1; for(;*p>='0'&&*p<='9'&&v<NFD;p++) v=v*10+*p-'0'; return *p||v>=NFD?-1:v; } return -1; }
int fd_link(const char*p,char*b,int max){ int n=fd_path(p); struct file*f=n<0||n>=current->files->n?NULL:current->files->fd[n]; if(!f||*p!='/'||p[1]!='p') return n<0?-EINVAL:-ENOENT; file_name(f,b,max); return strlen(b); }
i64 sys_open(struct inode*base,const char*path,int fl,u32 mode){
  int dn=fd_path(path); if(dn>=0){ struct file*o=dn<current->files->n?current->files->fd[dn]:NULL; if(!o) return -ENOENT;
    if(o->ino&&o->ino->type==T_REG&&!o->ino->proc&&!o->text){ int pe=perm(o->ino,(fl&3)==0?4:(fl&3)==1?2:6); if(pe) return pe; if((fl&O_TRUNC)&&(fl&3)){ int e=inode_trunc(o->ino,0); if(e) return e; } struct file*f=file_new(); if(!f) return -ENOMEM; f->ino=iget(o->ino); f->flags=fl&~(O_CREAT|O_EXCL|O_TRUNC|O_CLOEXEC); int fd=fd_alloc(f,!!(fl&O_CLOEXEC)); if(fd<0) file_put(f); return fd; }   // A file is opened anew: its own position, and only as asked for (reading, writing)
    o->refs++; int fd=fd_alloc(o,!!(fl&O_CLOEXEC)); if(fd<0) file_put(o); return fd; }
  struct inode*i=NULL; int r=namei(base,path,!(fl&O_NOFOLLOW)&&(fl&(O_CREAT|O_EXCL))!=(O_CREAT|O_EXCL),&i);
  if(!r&&(fl&O_CREAT)&&(fl&O_EXCL)){ iput(i); return -EEXIST; }
  if(r==-ENOENT&&(fl&O_CREAT)){
    struct inode*d; char last[256]; r=nameip(base,path,&d,last); if(r) return r;
    if(d->proc||perm(d,3)){ iput(d); return -EACCES; }
    i=inode_new(T_REG,mode&07777&~current->files->umask); if(i&&(d->mode&02000)) i->gid=d->gid; r=i?dir_add(d,last,i):-ENOMEM; iput(d); if(r){ iput(i); return r; }
  } else if(r) return r;
  else if(i->type!=T_LNK&&(r=perm(i,(fl&3)==0?4:(fl&3)==1?2:6))){ iput(i); return r; }
  else if((fl&O_TRUNC)&&i->type==T_REG&&!i->proc&&(fl&3)&&(r=inode_trunc(i,0))){ iput(i); return r; }
  if(i->type==T_LNK){ iput(i); return -ELOOP; } if(i->type==T_SOCK){ iput(i); return -ENXIO; }
  if((fl&O_DIRECTORY)&&i->type!=T_DIR){ iput(i); return -ENOTDIR; }
  if(i->type==T_DIR&&(fl&3)){ iput(i); return -EISDIR; }
  if(i->proc>=10&&(fl&3)){ iput(i); return -EACCES; }
  if((fl&3)&&i->type==T_REG&&(i->mode&06000)&&current->fsuid) i->mode&=~06000;   // Changed by someone else than root: it may no longer run as its owner
  struct file*f=file_new(); if(!f){ iput(i); return -ENOMEM; } f->ino=i; f->flags=fl&~(O_CREAT|O_EXCL|O_TRUNC|O_CLOEXEC);
  if(i->proc>=10){ int z=i->proc==14?65536:16384; f->text=kmalloc(z); int n=f->text?proc_text(i,f->text,z):-ENOMEM; if(n<0){ file_put(f); return n; }  f->textlen=n; }
  if(i->dev==DEV_DISK||i->dev==DEV_CHANGES||i->dev==DEV_BOOTLOG){ f->text=kbig(16384); if(!f->text){ file_put(f); return -ENOMEM; } f->textlen=i->dev==DEV_BOOTLOG?boot_log(f->text,16384):i->dev==DEV_DISK?fs_info(f->text,16384):fs_changes(f->text,16384); }
  int e=0; if(i->type==T_FIFO) e=fifo_open(f); else if(i->dev==DEV_PTMX) e=ptmx_open(f); else if(i->dev==DEV_PTS) e=pts_open(f,fl&0400); else if(i->dev==DEV_INPUT){ e=in_start(); f->wr=!e; } else if(i->dev==DEV_TTY&&!tty_of(f)) e=-ENXIO; else if(i->dev==DEV_CLIP) clip_open(f); else if(i->dev==DEV_USB) e=usb_init(); else if(i->dev==DEV_USB0) e=usb_open(); else if(i->dev==DEV_HDB) e=hdb_find(); else if(i->dev==DEV_HDA) e=hda_find(); else if(i->dev==DEV_LIVE&&!(BOOT->flags&BF_LIVE)) e=-ENXIO;
  if(e){ file_put(f); return e; }
  int fd=fd_alloc(f,!!(fl&O_CLOEXEC)); if(fd<0) file_put(f); return fd;
}
i64 sys_pipe(u64 u,int fl){
  struct pipe*p=kmalloc(sizeof*p); if(!p) return -ENOMEM; p->buf=kbig(PIPESZ); struct file*a=file_new(),*b=file_new();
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
  wakeup(p); poll_wake_on(p); return k;
}
static i64 pipe_write(struct file*f,u64 u,u64 n){
  struct pipe*p=f->pipe; u64 k=0;
  while(k<n){
    if(!p->readers){ send_sig(current,SIGPIPE); return k?(i64)k:-EPIPE; }
    u32 room=PIPESZ-(p->w-p->r);
    if(!room||(n<=4096&&room<n-k)){ if(f->flags&O_NONBLOCK) return k?(i64)k:-EAGAIN; if(sleep_on(p,0)==-EINTR) return k?(i64)k:-ERESTART; continue; }
    u32 o=p->w%PIPESZ; u64 m=MIN(MIN(n-k,room),PIPESZ-o); if(copy_from_user(p->buf+o,u+k,m)) return k?(i64)k:-EFAULT; p->w+=m; k+=m; wakeup(p); poll_wake_on(p);
  }
  return k;
}
// Reads a device that works in sectors as a file of bytes
static i64 blk_read(int(*rd)(u32,void*,u32),u32 secs,u64 u,u64 n,u64 pos){
  u64 end=(u64)secs*512,k=0; if(pos>=end) return 0; n=MIN(n,end-pos); u8*b=kmalloc(65536); if(!b) return -ENOMEM; i64 r=0;
  while(k<n){ u64 a=pos+k; u32 o=a&511,m=MIN(n-k,65536-o); if((r=rd(a>>9,b,(o+m+511)/512))) break; if(copy_to_user(u+k,b+o,m)){ r=-EFAULT; break; } k+=m; }
  kfree(b); return k?(i64)k:r; }
static int rd_live(u32 l,void*b,u32 n){ struct uhdr*h=BOOTHDR; u8*k=P2V(BOOT->initrd+h->isecs*512ULL),*i=P2V(BOOT->initrd); for(u8*o=b;n--;l++,o+=512) memcpy(o,!l?(u8*)h:l<=h->ksecs?k+(l-1)*512ULL:i+(l-1-h->ksecs)*512ULL,512); return 0; }   // The system read from the CD (it is in memory)
static int wr_hda(u32 l,void*b,u32 n){ return l>=hda_secs||n>hda_secs-l?-ENOSPC:disk_rw(l,b,n,1); } static int wr_slot(u32 l,void*b,u32 n){ struct uhdr*h=b; if(!l&&!memcmp(h->magic,"LAMUPD1",8)&&h->fs<1) return -EPERM; /* do not install an old version that does not know the save format */ return slot_rw(l,b,n,1); }
static int rd_slot(u32 l,void*b,u32 n){ return slot_rw(l,b,n,0); }
static i64 blk_write(int(*wr)(u32,void*,u32),u64 u,u64 n,u64 pos){ if((pos|n)&511) return -EINVAL; u8*b=kmalloc(65536); if(!b) return -ENOMEM; u64 k=0; i64 r=0; while(k<n){ u32 m=MIN(n-k,65536); if(copy_from_user(b,u+k,m)){ r=-EFAULT; break; } if((r=wr((pos+k)>>9,b,m/512))) break; k+=m; } kfree(b); return k?(i64)k:r; }
i64 file_read(struct file*f,u64 u,u64 n,i64 off){
  if((f->flags&3)==1) return -EBADF; if(f->pipe) return off>=0?-ESPIPE:pipe_read(f,u,n);
  struct inode*i=f->ino; if(i->type==T_DIR) return -EISDIR; if(n>0x7ffff000) n=0x7ffff000;
  switch(i->dev){
  case DEV_NULL: return 0; case DEV_FULL: case DEV_ZERO: return zero_user(u,n)?-EFAULT:(i64)n; case DEV_PTMX: return ptmx_read(f->tty,u,n,f->flags&O_NONBLOCK); case DEV_INPUT: return in_read(u,n,f->flags&O_NONBLOCK); case DEV_CLIP: return clip_read(f,u,n);
  case DEV_TTY: case DEV_CONS: case DEV_PTS: { struct tty*t=tty_of(f); if(!t) return -EIO; t->refs++; i64 r=tty_read(t,u,n,f->flags&O_NONBLOCK); tty_put(t); return r; }
  case DEV_DISPLAY: { char b[80]; u64 l=gfx_info(b,80); if(f->pos>=l) return 0; n=MIN(n,l-f->pos); if(copy_to_user(u,b+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  case DEV_BOOT: { char b[160]; u64 l=boot_info(b,160); if(f->pos>=l) return 0; n=MIN(n,l-f->pos); if(copy_to_user(u,b+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  case DEV_USB: { u32 s; while((s=usb_seq|0x80000000)==f->pos){ if(f->flags&O_NONBLOCK) return -EAGAIN; if(sleep_on(&usb_seq,0)==-EINTR) return -ERESTART; } f->pos=s; return n&&copy_to_user(u,"\n",1)?-EFAULT:(i64)MIN(n,1); }   // Wait until something is plugged in or pulled out
  case DEV_SLOT: case DEV_USB0: case DEV_HDB: case DEV_HDA: case DEV_LIVE: { u64 p=off>=0?(u64)off:f->pos; i64 r=i->dev==DEV_SLOT?blk_read(rd_slot,BOOT->slot_secs,u,n,p):i->dev==DEV_USB0?blk_read(usb_read,usb_secs,u,n,p):i->dev==DEV_HDB?blk_read(hdb_read,hdb_secs,u,n,p):i->dev==DEV_HDA?blk_read(hda_read,hda_secs,u,n,p):blk_read(rd_live,1+BOOTHDR->ksecs+BOOTHDR->isecs,u,n,p); if(off<0&&r>0) f->pos+=r; return r; }
  case DEV_KEYMAP: { const char*m=keymap_jp?"jp\n":"us\n"; if(f->pos>=3) return 0; n=MIN(n,3-f->pos); if(copy_to_user(u,m+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  case DEV_RANDOM: for(u64 k=0;k<n;){ u8 b[256]; u64 m=MIN(n-k,256); krand(b,m); if(copy_to_user(u+k,b,m)) return -EFAULT; k+=m; } return n;
  case DEV_SOCK: return f->ux?ux_rw(f->ux,u,n,f->flags&O_NONBLOCK,0):sock_rw(f->sk,u,n,f->flags&O_NONBLOCK,0);
  case DEV_EVENT: return ev_read(f->ev,u,n,f->flags&O_NONBLOCK); case DEV_NETMON: return net_mon(&f->pos,u,n);
  case DEV_NETCON: { char*b=kmalloc(4096); if(!b) return -ENOMEM; u64 l=net_cons(b,4096); i64 r=0; if(f->pos<l){ n=MIN(n,l-f->pos); r=copy_to_user(u,b+f->pos,n)?-EFAULT:(i64)n; if(r>0) f->pos+=r; } kfree(b); return r; }
  case DEV_NET: case DEV_RESOLV: { char b[400]; u64 l=i->dev==DEV_NET?net_info(b,400):net_resolv(b,400); if(f->pos>=l) return 0; n=MIN(n,l-f->pos); if(copy_to_user(u,b+f->pos,n)) return -EFAULT; f->pos+=n; return n; }
  }
  u64 pos=off>=0?(u64)off:f->pos,k=0,size=f->text?f->textlen:i->size;
  while(k<n&&pos+k<size){ u64 o=(pos+k)&4095,m=MIN(MIN(PGSZ-o,n-k),size-pos-k); int e;
    if(f->text) e=copy_to_user(u+k,f->text+pos+k,m); else { u64 p=inode_page(i,(pos+k)>>12,0); if(p==PGERR) return k?(i64)k:-EIO; if(p){ pg(p)->ref++; e=copy_to_user(u+k,(u8*)P2V(p)+o,m); put_page(p); } else e=zero_user(u+k,m); }
    if(e) return -EFAULT; k+=m; }
  if(off<0) f->pos+=k; return k;
}
i64 file_write(struct file*f,u64 u,u64 n,i64 off){
  if(!(f->flags&3)) return -EBADF; if(f->pipe) return off>=0?-ESPIPE:pipe_write(f,u,n);
  struct inode*i=f->ino; if(n>0x7ffff000) n=0x7ffff000;
  switch(i->dev){ case DEV_NULL: case DEV_ZERO: case DEV_RANDOM: return n; case DEV_FULL: return -ENOSPC; case DEV_PTMX: return ptmx_write(f->tty,u,n,f->flags&O_NONBLOCK); case DEV_CLIP: return clip_write(f,u,n);
  case DEV_TTY: case DEV_CONS: case DEV_PTS: { struct tty*t=tty_of(f); if(!t) return -EIO; t->refs++; i64 r=tty_write(t,u,n,f->flags&O_NONBLOCK); tty_put(t); return r; }
  case DEV_DISPLAY: { char b[16]={0}; int v[2]={0},k=0; if(copy_from_user(b,u,MIN(n,15))) return -EFAULT; for(char*p=b;*p;p++) if(*p>='0'&&*p<='9') v[k]=v[k]*10+*p-'0'; else if(*p=='x'&&!k) k=1; int e=strncmp(b,"auto",4)?0:gfx_hint(v,v+1); if(!e) e=con_mode(v[0],v[1]); return e?e:(i64)n; }   // auto: fit the size of the window
  case DEV_BOOTLOG: { char b[64]={0}; if(copy_from_user(b,u,MIN(n,63))) return -EFAULT; int e=boot_say(b); return e?e:(i64)n; }
  case DEV_BOOT: { char b[16]={0}; if(copy_from_user(b,u,MIN(n,15))) return -EFAULT; int e=boot_cmd(b); return e?e:(i64)n; }
  case DEV_EVENT: return ev_write(f->ev,u,n,f->flags&O_NONBLOCK); case DEV_SOCK: return f->ux?ux_rw(f->ux,u,n,f->flags&O_NONBLOCK,1):sock_rw(f->sk,u,n,f->flags&O_NONBLOCK,1);
  case DEV_NET: { char b[96]={0}; if(copy_from_user(b,u,MIN(n,95))) return -EFAULT; int e=net_cmd(b); return e?e:(i64)n; } case DEV_RESOLV: case DEV_NETMON: case DEV_NETCON: case DEV_CHANGES: return -EACCES;
  case DEV_DISK: { char b[16]={0}; if(copy_from_user(b,u,MIN(n,15))) return -EFAULT; int e=fs_cmd(b); return e?e:(i64)n; }
  case DEV_HDA: if(!(BOOT->flags&BF_LIVE)) return -EACCES; /* a disk in use cannot be written directly */ __attribute__((fallthrough));
  case DEV_SLOT: { i64 r=blk_write(i->dev==DEV_HDA?wr_hda:wr_slot,u,n,off>=0?(u64)off:f->pos); if(off<0&&r>0) f->pos+=r; return r; } case DEV_USB: case DEV_USB0: case DEV_HDB: case DEV_LIVE: return -EBADF;
  case DEV_KEYMAP: { char b[2]={0}; if(n&&copy_from_user(b,u,1)) return -EFAULT; if(*b=='j') keymap_jp=1; else if(*b=='u') keymap_jp=0; return n; } }
  u8*b=kmalloc(4096); if(!b) return -ENOMEM; if(off<0&&(f->flags&O_APPEND)) f->pos=i->size; u64 pos=off>=0?(u64)off:f->pos,k=0; i64 r=0;
  while(k<n){ u64 m=MIN(PGSZ-((pos+k)&4095),n-k); if(copy_from_user(b,u+k,m)){ r=-EFAULT; break; } if(mem_low()) mm_swap(0); r=inode_write(i,b,pos+k,m); if(r==-ENOMEM){ mm_swap(1); r=inode_write(i,b,pos+k,m); } if(r<0) break; k+=r; }
  kfree(b); if(off<0) f->pos+=k; return k?(i64)k:r;
}
int file_poll(struct file*f){
  if(f->pipe){ struct pipe*p=f->pipe; poll_keys|=poll_key(p); if(f->wr==2) return 4|(p->r!=p->w?1:0); if(f->wr) return !p->readers?8:(PIPESZ-(p->w-p->r)>=4096?4:0); return (p->r!=p->w?1:0)|(!p->writers?16:0); }
  switch(f->ino->dev){ case DEV_TTY: case DEV_CONS: case DEV_PTS: { struct tty*t=tty_of(f); return t?tty_poll(t):16; } case DEV_PTMX: return ptmx_poll(f->tty); case DEV_INPUT: return in_ready(); case DEV_CLIP: return clip_poll(f); case DEV_EVENT: return ev_poll(f->ev); case DEV_SOCK: return f->ux?ux_poll(f->ux):sock_poll(f->sk); } return 5;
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
  } else if(d->proc==2){ for(int i=0;pp[i].n;i++) if(f->pos<3+(u64)i){ EM(100+i,3+i,T_REG,pp[i].n); } for(int i=0;pd[i].n;i++) if(f->pos<20+(u64)i){ EM(120+i,20+i,T_DIR,pd[i].n); } }
  else if(d->proc==4||d->proc==5){ struct task*t=find_task(d->pid); char s[16]; if(!t) return -ENOENT; if(d->proc==5){ for(int i=0;t->files&&i<t->files->n;i++) if(t->files->fd[i]&&f->pos<3+(u64)i){ ksnprintf(s,16,"%d",i); EM(200+i,3+i,T_LNK,s); } }
    else for(;;){ struct task*b=NULL; for(struct task*q=tasks;q;q=q->next) if(q->tgid==t->tgid&&(u64)q->pid+100>f->pos&&(!b||q->pid<b->pid)) b=q; if(!b) break; ksnprintf(s,16,"%d",b->pid); EM(1000+b->pid,b->pid+100,T_DIR,s); } }
  else for(struct dentry*e=d->kids;e;e=e->next) if(e->seq>f->pos){ EM(e->ino->num,e->seq,e->ino->type,e->name); }
out: return k?(i64)k:r;
}

// ---- The first tree ----
static struct inode *mkdirs(const char*path){      // Borrows the reference that the tree holds
  struct inode*d=root; char n[256];
  while(*path){ while(*path=='/') path++; if(!*path) break; int k=0; while(*path&&*path!='/') n[k++]=*path++; n[k]=0; if(!strcmp(n,".")) continue;
    struct inode*c=dir_find(d,n); if(!c){ c=inode_new(T_DIR,0755); dir_add(d,n,c); } iput(c); d=c; }
  return d;
}
void put_file(const char*path,int type,u32 mode,const char*link){   // The tree holds the reference
  char dir[1400]; strcpy(dir,path); int l=strlen(dir); while(l&&dir[l-1]=='/') dir[--l]=0; int s=l; while(s&&dir[s-1]!='/') s--;
  if(type==T_DIR){ struct inode*d=mkdirs(dir); d->mode=mode|T_DIR<<12; return; }
  char name[256]; strcpy(name,dir+s); dir[s]=0; struct inode*d=mkdirs(dir); dir_del(d,name);
  struct inode*i=inode_new(type,mode); if(!i) return; if(link){ i->link=kmalloc(strlen(link)+1); strcpy(i->link,link); i->size=strlen(link); } dir_add(d,name,i); iput(i);
}
static u64 oct(const u8*s,int n){ u64 v=0; for(;n--&&*s;s++) if(*s>='0'&&*s<='7') v=v*8+*s-'0'; return v; }
int fs_load_tar(u8*t,u64 n,u32 lba){ int cnt=0;   // lba: where it is on the disk (0: use t in memory as it is). The contents are read when used
  for(u64 o=0;o+512<=n&&t[o];){ u8*h=t+o; u64 sz=oct(h+124,12); char nm[260]={0}; if(h[345]){ memcpy(nm,h+345,155); int l=strlen(nm); nm[l]='/'; memcpy(nm+l+1,h,100); } else memcpy(nm,h,100);
    char lk[101]={0}; memcpy(lk,h+157,100); u32 m=oct(h+100,8)&07777; struct inode*i;
    cnt++; if(h[156]=='5') put_file(nm,T_DIR,m,NULL); else if(h[156]=='2') put_file(nm,T_LNK,0777,lk);
    else if(h[156]=='0'||!h[156]){ put_file(nm,T_REG,m,NULL); if(!namei(root,nm,0,&i)){ i->size=i->bsz=sz; i->base=1; if(lba) i->sys=lba+(o+512)/512; else i->mem=h+512; iput(i); } }
    o+=512+((sz+511)&~511ULL); }
  return cnt; }
static void dev(const char*n,int k){ static const char pub[]=" null zero full random urandom tty ptmx ",ro[]=" keymap boot bootlog usb net resolv disk changes "; char w[16]; ksnprintf(w,16," %s ",n); struct inode*d=mkdirs("dev"),*i=inode_new(T_CHR,strstr(pub,w)?0666:strstr(ro,w)?0644:0600);   // The screen, the keyboard and so on are given to whoever signs in (user/sudo.c)
  i->dev=k; dir_add(d,n,i); iput(i); }
void pts_node(int n,int add){ char b[8]; ksnprintf(b,8,"%d",n); struct inode*d=mkdirs("dev/pts"); if(!add){ dir_del(d,b); return; } struct inode*i=inode_new(T_CHR,0620); i->dev=DEV_PTS; i->pid=n; dir_add(d,b,i); iput(i); }
void fs_init(void){
  root=inode_new(T_DIR,0755); root->parent=root; root->nlink=1; mkdirs("tmp"); mkdirs("home"); mkdirs("etc"); mkdirs("bin");
  dev("null",DEV_NULL); dev("zero",DEV_ZERO); dev("full",DEV_FULL); dev("random",DEV_RANDOM); dev("urandom",DEV_RANDOM); dev("tty",DEV_TTY); dev("console",DEV_CONS); dev("ptmx",DEV_PTMX); dev("input",DEV_INPUT); dev("clip",DEV_CLIP); mkdirs("dev/pts"); dev("keymap",DEV_KEYMAP); dev("display",DEV_DISPLAY); dev("boot",DEV_BOOT); dev("bootlog",DEV_BOOTLOG); dev("slot",DEV_SLOT); dev("usb",DEV_USB); dev("usb0",DEV_USB0); dev("hdb",DEV_HDB); dev("hda",DEV_HDA); dev("live",DEV_LIVE); dev("net",DEV_NET); dev("resolv",DEV_RESOLV); dev("netmon",DEV_NETMON); dev("netcon",DEV_NETCON); dev("disk",DEV_DISK); dev("changes",DEV_CHANGES);
  struct inode*p=mkdirs("proc"); p->proc=1; p->vol=1; mkdirs("dev")->vol=1; mkdirs("dev/pts")->vol=1; mkdirs("dev/shm")->vol=1; mkdirs("tmp")->vol=1; mkdirs("dev/.sys")->vol=1; mkdirs("dev/.sys")->mode=0700|T_DIR<<12; /* temporary files of root */ mkdirs("tmp")->mode=mkdirs("dev/shm")->mode=01777|T_DIR<<12;
}
void fs_built(void){ building=0; }
