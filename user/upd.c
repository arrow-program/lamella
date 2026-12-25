#include "upd.h"
static u16 g2(const u8*p){ return p[0]|p[1]<<8; } static u32 g4(const u8*p){ return g2(p)|(u32)g2(p+2)<<16; } static u64 g8(const u8*p){ return g4(p)|(u64)g4(p+4)<<32; }
static int rdall(int fd,void*b,u64 n,u64 off){ u64 k=0; while(k<n){ i64 r=pread(fd,(u8*)b+k,n-k,off+k); if(r<=0) return -1; k+=r; } return 0; }
// Reads from off in the file. x holds its pieces on the device (neighbors are joined)
static int uread(struct upd*u,void*b,u64 n,u64 off){ for(int i=0;i<u->nx&&n;i++){ struct ext*e=&u->x[i]; if(off>=e->len){ off-=e->len; continue; } u64 m=MIN(n,e->len-off); if(rdall(u->fd,b,m,e->off+off)) return -1; b=(u8*)b+m; n-=m; off=0; } return n?-1:0; }
static void addx(struct upd*u,u64 off,u64 len){ if(u->nx&&u->x[u->nx-1].off+u->x[u->nx-1].len==off){ u->x[u->nx-1].len+=len; return; } if(u->nx%64==0) u->x=realloc(u->x,(u->nx+64)*sizeof*u->x); u->x[u->nx++]=(struct ext){off,len}; }
static u64 total(struct uhdr*h){ return 512*(1+(u64)h->ksecs+h->isecs); }
// Looks at a candidate and makes it best if it is the newest so far
static void consider(struct upd*c,struct upd*best){ struct uhdr h; if(c->size>=512&&!uread(c,&h,512,0)&&!memcmp(h.magic,"LAMUPD1",8)&&total(&h)<=c->size&&h.ksecs&&h.isecs&&(!best->x||h.build>best->h.build)){ free(best->x); h.ver[15]=0; h.note[255]=0; best->x=c->x; best->nx=c->nx; best->size=c->size; best->fd=c->fd; best->h=h; } else free(c->x); c->x=NULL; c->nx=0; }

// ---- Looks for *.upd in the top folder of FAT16 / FAT32 / exFAT ----
struct fat { int fd,type; u64 fatb,heap; u32 csz,ncl; u8 c[512]; u64 cat; };   // type: 16 / 32 / 64=exFAT
static u32 nextc(struct fat*f,u32 c){ u64 a=f->fatb+(u64)c*(f->type==16?2:4),s=a&~511ULL; if(f->cat!=s){ if(rdall(f->fd,f->c,512,s)){ f->cat=~0ULL; return 0; } f->cat=s; } const u8*p=f->c+(a&511); u32 n=f->type==16?g2(p):f->type==32?g4(p)&0x0fffffff:g4(p); return n<2||n>=f->ncl+2?0:n; }
static void chain(struct fat*f,struct upd*u,u32 c,u64 size,int solid){ if(c<2||c>=f->ncl+2) return; for(u32 k=0;c&&k<f->ncl&&size;k++){ u64 m=MIN(size,f->csz); addx(u,f->heap+(u64)(c-2)*f->csz,m); size-=m; c=solid?(c+1<f->ncl+2?c+1:0):nextc(f,c); } }
static void dirscan(struct fat*f,struct upd*dir,struct upd*best){
  u8 e[32]; u32 cl=0; u64 sz=0; int solid=0; char nm[260]; int nl=0,want=0;
  for(u64 o=0;o<4*1024*1024&&!uread(dir,e,32,o);o+=32){ if(!e[0]) break; struct upd c={0}; c.fd=f->fd;
    if(f->type!=64){ if(e[0]==0xe5||(e[11]&0x18)||(e[11]&15)==15||memcmp(e+8,"UPD",3)) continue; c.size=g4(e+28); chain(f,&c,g2(e+26)|(f->type==32?(u32)g2(e+20)<<16:0),c.size,0); consider(&c,best); continue; }
    if(e[0]==0x85){ nl=0; cl=0; want=0; continue; } if(e[0]==0xc0){ solid=e[1]&2; want=e[3]; cl=g4(e+20); sz=g8(e+24); nl=0; continue; }
    if(e[0]==0xc1&&cl&&nl<want){ for(int i=0;i<15&&nl<want;i++){ u16 ch=g2(e+2+i*2); nm[nl++]=ch<128?ch:'?'; } if(nl==want){ nm[nl]=0; if(nl>4&&!strcasecmp(nm+nl-4,".upd")){ c.size=sz; chain(f,&c,cl,sz,solid); consider(&c,best); } cl=0; } } } }
static int volume(int fd,u64 base,struct upd*best){
  u8 b[512]; if(rdall(fd,b,512,base)) return 0; struct upd d={0}; d.fd=fd;
  if(!memcmp(b,"LAMUPD1",8)){ struct uhdr*h=(void*)b; d.size=total(h); addx(&d,base,d.size); consider(&d,best); return 1; }   // An update file used directly as a disk
  if(b[510]!=0x55||b[511]!=0xaa) return 0; struct fat f={0}; f.fd=fd; f.cat=~0ULL; u32 root;
  if(!memcmp(b+3,"EXFAT   ",8)){ if(b[108]<9||b[108]>12||b[109]>16) return 0; int ss=b[108]; f.type=64; f.csz=1u<<(ss+b[109]); f.fatb=base+((u64)g4(b+80)<<ss); f.heap=base+((u64)g4(b+88)<<ss); f.ncl=g4(b+92); root=g4(b+96); chain(&f,&d,root,4*1024*1024,0); }
  else { u32 bs=g2(b+11),sc=b[13],rs=g2(b+14),nf=b[16],re=g2(b+17),ts=g2(b+19),fs=g2(b+22); if((bs!=512&&bs!=1024&&bs!=2048&&bs!=4096)||!sc||(sc&(sc-1))||!rs||!nf||nf>2) return 0; if(!ts) ts=g4(b+32); if(!fs) fs=g4(b+36);
    u32 rd=(re*32+bs-1)/bs,ds=rs+nf*fs+rd; if(!fs||ts<=ds) return 0; f.ncl=(ts-ds)/sc; if(f.ncl<4085) return 1; f.type=f.ncl<65525?16:32; f.csz=bs*sc; f.fatb=base+(u64)rs*bs; f.heap=base+(u64)ds*bs;
    if(f.type==16) addx(&d,base+(u64)(rs+nf*fs)*bs,re*32); else chain(&f,&d,g4(b+44),4*1024*1024,0); }
  dirscan(&f,&d,best); free(d.x); return 1; }
static void device(int fd,struct upd*best){
  if(volume(fd,0,best)) return; u8 b[512],g[512]; if(rdall(fd,b,512,0)||b[510]!=0x55||b[511]!=0xaa) return;
  for(int i=0;i<4;i++){ u8*p=b+446+i*16; if(!p[4]) continue; if(p[4]!=0xee){ volume(fd,(u64)g4(p+8)*512,best); continue; }
    if(rdall(fd,g,512,512)||memcmp(g,"EFI PART",8)) continue; u64 at=g8(g+72)*512; u32 n=MIN(g4(g+80),128),sz=g4(g+84); if(sz<128||sz>512) continue; for(u32 k=0;k<n;k++){ u8 e[64]; if(rdall(fd,e,64,at+(u64)k*sz)) break; if(g8(e)|g8(e+8)) volume(fd,g8(e+32)*512,best); } } }
int upd_find(struct upd*u,const char*path){
  memset(u,0,sizeof*u); u->fd=-1; struct { const char*p,*n; } L[]={{path?path:"/dev/usb0",path?path:"the USB memory"},{"/dev/hdb","the second disk"}};
  for(int i=0;i<(path?1:2);i++){ i64 f=open(L[i].p,O_CLOEXEC,0); if(f<0) continue; struct upd b={0}; if(path){ struct st s; if(SC(5,f,&s,0,0)>=0&&(s.mode&0170000)==0100000){ struct upd c={0}; c.fd=f; c.size=s.size; addx(&c,0,s.size); consider(&c,&b); } else device(f,&b); } else device(f,&b);
    if(b.x){ *u=b; u->fd=f; snprintf(u->from,64,"%s",L[i].n); return 0; } close(f); }
  return -1; }
void upd_close(struct upd*u){ if(u->fd>=0) close(u->fd); free(u->x); u->x=NULL; u->fd=-1; }
int upd_cur(struct cur*c){ memset(c,0,sizeof*c); i64 f=open("/dev/boot",0,0); if(f<0) return -1; char b[200]={0}; read(f,b,199); close(f); char*p;
#define WORD(d) ({ int i=0; while(*p&&*p!='\n'&&*p!=' '&&i<15) d[i++]=*p++; d[i]=0; if(*p) p++; })
  char n[16]; if((p=strstr(b,"skip "))) c->skip=atoi(p+5); if((p=strstr(b,"state "))){ p+=6; WORD(c->state); } if((p=strstr(b,"this "))){ p+=5; WORD(n); c->build=atoi(n); WORD(c->ver); } if((p=strstr(b,"other "))){ p+=6; WORD(n); c->obuild=atoi(n); WORD(c->over); } c->oldfs=!!strstr(b,"oldfs"); return 0; }
static int boot_write(const char*s){ i64 f=open("/dev/boot",O_WR,0); if(f<0) return f; i64 r=write(f,s,strlen(s)); close(f); return r<0?r:0; }
const char*upd_switch(void){ return boot_write("try")?"cannot write the boot record":NULL; }
static u8 buf[65536];
static void hsum(struct sha*s,struct uhdr h){ memset(h.sha,0,32); memset(h.sig,0,64); sha_init(s); sha_add(s,&h,512); }
u32 upd_group(const char*n){ static const struct { u32 g; const char*p; } L[]={{G_DESK,"bin/desktop"},{G_DESK,"bin/term"},{G_DESK,"bin/files"},{G_DESK,"bin/settings"},{G_DESK,"bin/updater"},{G_DESK,"bin/network"},{G_DESK,"bin/fps"},{G_DESK,"bin/tasks"},{G_DESK,"bin/x11"},{G_DESK,"bin/setup"},{G_DESK,"bin/login"},{G_DESK,"bin/ask"},{G_DESK,"bin/newuser"},{G_DESK,"bin/newpass"},{G_DESK,"bin/region"},{G_DESK,"lamella/icons.bin"},{G_DESK,"lamella/lang/"},{G_FONT,"lamella/fonts/"},{G_WIN,"bin/winrun"},{G_WIN,"windows/"},{G_LINUX,"linux/"},{G_APT,"bin/apt"},{G_APT,"bin/dpkg"},{G_APT,"etc/apt/"},{G_BOOT,"lamella/boot.bin"}}; for(int i=0;i<(int)(sizeof L/sizeof*L);i++) if(!strncmp(n,L[i].p,strlen(L[i].p))) return L[i].g; return 0; }
int upd_read(struct upd*u,void*b,u64 n,u64 off){ return uread(u,b,n,off); }
// Goes through the system files (tar) in steps of 512 bytes and skips files of unwanted groups
struct filt { u32 skip; u64 left; int keep; u32 g; }; void(*upd_part)(u32 group,int bytes);
static int keepb(struct filt*f,const u8*b){ if(f->left){ f->left--; return f->keep; } if(!b[0]) return 1; char n[260]={0}; int l=0; if(b[345]){ memcpy(n,b+345,155); l=strlen(n); n[l++]='/'; } memcpy(n+l,b,100); u64 z=0; for(int i=124;i<136&&b[i];i++) if(b[i]>='0'&&b[i]<='7') z=z*8+b[i]-'0'; f->left=(z+511)/512; f->g=upd_group(n); return f->keep=!(f->g&(f->skip|G_BOOT)); }
const char*upd_put(struct upd*u,int fd,u64 base,u32 skip,void(*cb)(int,const char*)){
  struct uhdr h=u->h; u64 n=total(&h),ks=512*(1+(u64)h.ksecs),out=ks; if(h.proto!=1) return "this update needs a newer boot loader"; if(n>16*1024*1024) return "the file is too large"; struct sha s; u8 d[32]; u32 sum=0,sum2=0;
  memset(buf,0,512); if(pwrite(fd,buf,512,base)!=512) return "cannot write to the system disk (an IDE disk is needed)";   // First mark it as not complete
  struct filt f={skip}; hsum(&s,h); for(u64 o=512;o<n;){ u64 m=MIN(65536,n-o); if(uread(u,buf,m,o)) return "cannot read the update file"; sha_add(&s,buf,m); for(u64 i=0;i<m;i+=512){ if(o+i>=ks){ if(!keepb(&f,buf+i)) continue; out+=512; } for(int q=0;q<128;q++) sum+=((u32*)(buf+i))[q]; } o+=m; cb(o*30/n,"Checking"); }   // 1: check the source file and decide how much to write
  sha_end(&s,d); if(memcmp(d,u->h.sha,32)) return "the update file is damaged";
  h.isecs=(out-ks)/512; h.ibytes=out-ks; h.sum=sum; h.skip=skip; memset(h.sig,0,64); hsum(&s,h); f=(struct filt){skip}; u64 w=512;
  for(u64 o=512;o<n;){ u64 m=MIN(65536,n-o),k=0; if(uread(u,buf,m,o)) return "cannot read the update file"; for(u64 i=0;i<m;i+=512){ if(o+i>=ks&&!keepb(&f,buf+i)) continue; if(upd_part) upd_part(o+i>=ks?f.g:0,512); for(int q=0;q<128;q++) sum2+=((u32*)(buf+i))[q]; if(k!=i) memcpy(buf+k,buf+i,512); k+=512; } sha_add(&s,buf,k); if(w+k>out||pwrite(fd,buf,k,base+w)!=(i64)k) return "cannot write to the system disk"; w+=k; o+=m; cb(30+o*45/n,"Copying"); }   // 2: write
  sha_end(&s,h.sha); if(w!=out||sum!=sum2) return "the update file changed while reading"; hsum(&s,h);
  for(u64 o=512;o<out;){ u64 m=MIN(65536,out-o); if(rdall(fd,buf,m,base+o)) return "cannot read back the system disk"; sha_add(&s,buf,m); o+=m; cb(75+o*24/out,"Verifying"); }   // 3: read it back and check
  sha_end(&s,d); if(memcmp(d,h.sha,32)) return "the system disk did not keep the data"; return pwrite(fd,&h,512,base)==512?NULL:"cannot write to the system disk"; }
const char*upd_install(struct upd*u,void(*cb)(int,const char*)){ struct cur k; upd_cur(&k); if(u->h.fs<1) return "that version is too old to read the files saved on this disk"; i64 s=open("/dev/slot",O_RDWR|O_CLOEXEC,0); if(s<0) return "cannot open the system disk"; const char*e=upd_put(u,s,0,k.skip,cb); close(s); if(!e) e=upd_switch(); if(!e) cb(100,"Done"); return e; }

// ---- The update command ----
void upd_bar(int p,const char*w){ static int last=-1; if(p==last) return; last=p; printf("\r%s %d%%  ",w,p); if(p==100) printf("\n"); flush(); }
static int isdesk(void){ i64 f=open("/tmp/.gui/server",O_WR|04000,0); if(f<0) return 0; close(f); return 1; }
static void spawn(char*const*a){ if(fork()==0){ struct st g; if(stat("/tmp/.gui",&g)>=0&&g.uid&&!SC(107,0,0,0,0)){ char*b[]={"ask","updater",NULL}; SC(116,0,0,0,0); SC(106,g.gid,0,0,0); if(SC(105,g.uid,0,0,0)<0) exit_now(1); SC(112,0,0,0,0); execve("/bin/ask",b,environ); exit_now(127); }   // Someone signed in: ask for the password of an administrator first
    SC(112,0,0,0,0); i64 z=open("/dev/null",O_RDWR,0); dup2(z,0); dup2(z,1); dup2(z,2); execve("/bin/updater",a,environ); exit_now(127); } }
static void notify(int console){ struct upd u; struct cur c; char*a[]={"updater",NULL}; if(upd_cur(&c)) return; int f=!upd_find(&u,NULL)&&u.h.build>c.build; if(f){ if(isdesk()) spawn(a); else if(console){ i64 t=open("/dev/console",O_WR,0); char b[160]; snprintf(b,160,"\n[update] Lamella %s is on %s. Type: update\n",u.h.ver,u.from); write(t,b,strlen(b)); close(t); } } upd_close(&u); }
int update_main(int c,char**v){
  int yes=0,force=0,netonly=0,check=0; const char*file=NULL,*op=""; for(int i=1;i<c;i++){ if(!strcmp(v[i],"-y")) yes=1; else if(!strcmp(v[i],"-f")) force=1; else if(!strcmp(v[i],"--net")) netonly=1; else if(!strcmp(v[i],"--check")) check=1; else if(v[i][0]=='-') op=v[i]; else file=v[i]; } struct cur k; if(upd_cur(&k)){ eprintf("update: /dev/boot is missing\n"); return 1; }
  if(!strcmp(op,"--watch")){ if(!strcmp(k.state,"live")){ printf("\nThis is Lamella %s running from the CD. Try it, or type \033[1minstall\033[0m to put it on the disk.\n",k.ver); flush(); return 0; } if(!strcmp(k.state,"trial")||!strcmp(k.state,"fellback")) boot_write("confirm"); if(!strcmp(k.state,"trial")) printf("[update] Now running Lamella %s.\n",k.ver); if(!strcmp(k.state,"fellback")) printf("[update] The new version did not start. Lamella went back to %s.\n",k.ver); flush();
    i64 f=open("/dev/usb",O_CLOEXEC,0); if(f<0) return 0; char x; while(read(f,&x,1)==1){ u64 t[2]={0,300000000}; SC(35,t,0,0,0); notify(1); int st; while(waitpid(-1,&st,1)>0); } return 0; }
  if(!strcmp(k.state,"live")){ eprintf("update: this system runs from the CD. Type: install\n"); return 1; }
  if(!strcmp(op,"--notify")){ notify(0); return 0; }
  if(!strcmp(op,"--status")){ printf("this system  %s (build %u)\n",k.ver,k.build); if(k.obuild) printf("other copy   %s (build %u)\n",k.over,k.obuild); else printf("other copy   none\n"); printf("state        %s\n",k.state); return 0; }
  if(!strcmp(op,"--rollback")){ if(!k.obuild){ eprintf("update: there is no other version on this disk\n"); return 1; } const char*e=upd_switch(); if(e){ eprintf("update: %s\n",e); return 1; } printf("Lamella %s starts next time. Type: reboot\n",k.over); if(k.oldfs) printf("Note: %s keeps its own copy of /home, as it was when you moved to %s.\nYour newer files stay safe and come back when you return to %s.\n",k.over,k.ver,k.ver); return 0; }
  if(op[0]){ eprintf("usage: update [-y] [-f] [FILE]    install a newer version (USB memory, then the internet)\n       update --net                look only on the internet\n       update --check              only look, do not install\n       update --status | --rollback\n"); return 1; }
  if(SC(107,0,0,0,0)&&!check){ eprintf("This changes the system. Type: sudo update\n"); return 1; } struct upd u,n; int have=netonly?0:!upd_find(&u,file); const char*ne=NULL;
  if(!file&&(!have||(u.h.build<=k.build&&!force))){ printf("Looking on the internet...\n"); flush(); ne=upd_net_find(&n); if(!ne&&(!have||n.h.build>u.h.build)){ if(have) upd_close(&u); u=n; have=1; } }
  if(!have){ if(file) eprintf("update: no update file found in %s\n",file); else eprintf("update: no update file found\n  internet    %s\n  USB memory  put lamella.upd on it (FAT32 or exFAT) and plug it in\n",ne); return 1; }
  int sg=upd_signed(&u.h); if(sg<0){ eprintf("update: %s has a wrong signature. It was not installed.\n",u.h.ver); upd_close(&u); return 1; }
  printf("This system  %s (build %u)\nFound        %s (build %u) on %s, %s\n%s\n",k.ver,k.build,u.h.ver,u.h.build,u.from,sg?"signed":"NOT signed",u.h.note); if(u.h.build<=k.build&&!force){ printf("This system is already up to date. (-f installs it anyway)\n"); upd_close(&u); return 0; }
  if(check){ printf("Type: update\n"); upd_close(&u); return 0; } if(!sg) printf("Nobody signed this file. Install it only if you know where it came from.\n");
  if(!yes){ printf("Install it now? [y/N] "); flush(); char*l=readline_fd(0,NULL); if(!l||(l[0]|32)!='y'){ printf("Nothing was changed.\n"); upd_close(&u); return 0; } }
  const char*e=u.net?upd_net_load(&u,upd_bar):NULL; if(!e) e=upd_install(&u,upd_bar); upd_close(&u); if(e){ eprintf("\nupdate: %s. The running system was not changed.\n",e); return 1; } printf("Ready. The new version starts next time. Type: reboot\n"); return 0; }
