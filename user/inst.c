// Installs a Lamella started from a CD or similar to a disk (IDE, SATA or NVMe)
#include "inst.h"
#include "acct.h"
const struct part P[NP]={{G_DESK,"desktop","Desktop (windows, mouse, apps)","Desktop"},{G_FONT,"fonts","Smooth fonts and Japanese text","Fonts and Japanese"},{G_WIN,"windows","Windows programs (.exe)","Windows programs"},{G_LINUX,"linux","BusyBox (extra Linux commands)","BusyBox"},{G_APT,"apt","Debian packages from the net (apt)","Debian packages (apt)"}};
static char line[64]; static const char*ask(const char*q){ printf("%s",q); flush(); char*l=readline_fd(0,NULL); if(!l){ printf("\n"); return NULL; } snprintf(line,64,"%s",l); free(l); char*e=strchr(line,'\n'); if(e) *e=0; return line; }
static void sizes(struct upd*u,u64*z){ u64 o=512*(1+(u64)u->h.ksecs),end=o+u->h.isecs*512ULL; z[NP]=o; u8 b[512]; while(o<end&&!upd_read(u,b,512,o)&&b[0]){ char n[101]={0}; memcpy(n,b,100); u64 s=0; for(int i=124;i<136&&b[i];i++) if(b[i]>='0'&&b[i]<='7') s=s*8+b[i]-'0'; s=512+((s+511)&~511ULL); u32 g=upd_group(n); if(g==G_BOOT){ o+=s; continue; } int k=NP; for(int i=0;i<NP;i++) if(P[i].g==g) k=i; z[k]+=s; o+=s; } }
static int home_at(int f,u32 lba){ u8 b[512]; return pread(f,b,512,lba*512ULL)==512&&!memcmp(b,"KASANE1",8); }   // Mark of the /home of 0.3 and older
static int saved_at(int f,u32 lba){ static u8 b[16*512]; if(pread(f,b,sizeof b,64*512)!=sizeof b) return 0; for(int k=0;k<8192;k+=4096){ u32 at; memcpy(&at,b+k+12,4); if(!memcmp(b+k,"LAMFS1",7)&&at==lba) return 1; } return 0; }   // Saved data in the current format (kernel/disk.c)
static char eb[240];
int inst_disks(struct dinfo*d,int max){ i64 f=open("/dev/hda",O_RDWR|O_CLOEXEC,0); int n=0; if(f<0) return 0; while(n<max&&ioctl(f,0x4d00+n,d+n)>=0) n++; close(f); return n; }
const char*inst_open(struct inst*I,int n){
  memset(I,0,sizeof*I); I->fd=-1; struct dinfo di; struct cur k; if(upd_cur(&k)||strcmp(k.state,"live")) return "start the computer from the Lamella CD to install.";
  i64 f=open("/dev/hda",O_RDWR,0); if(f<0||ioctl(f,0x4d00+n,&di)<0||ioctl(f,0x4e00+n,0)<0){ if(f>=0) close(f); return "no disk was found.\nIDE, SATA (AHCI) and NVMe disks can be used. If the firmware has a setting for SATA, choose AHCI, not RAID."; } close(f); f=open("/dev/hda",O_RDWR,0); if(f<0) return "cannot read the disk"; I->fd=f; strcpy(I->where,di.where); strcpy(I->model,di.model);
  ioctl(f,0x80081272,&I->size); static u8 bt[58*512],o[1024]; i64 bf=open("/lamella/boot.bin",0,0); if(bf<0||read(bf,bt,sizeof bt)!=sizeof bt) return "/lamella/boot.bin is missing"; close(bf); I->bt=bt;
  u32*w=I->w,x[7]; memcpy(w,bt+516,28); u64 need=(w[5]+(u64)w[6])*512; if(I->size<need){ snprintf(eb,240,"the disk is too small (%d MB). %d MB is needed.",(int)(I->size>>20),(int)((need+1048575)>>20)); return eb; }
  if(upd_find(&I->u,"/dev/live")) return "the system on the CD cannot be read"; sizes(&I->u,I->z);   // Groups that are not on the CD are not put in skip (so that they arrive if a later version adds them)
  if(pread(f,o,1024,0)!=1024) return "cannot read the disk"; memcpy(x,o+516,28); I->saved=saved_at(f,w[5]); I->mine=I->saved||(x[5]==w[5]&&x[6]==w[6]&&(home_at(f,w[5])||home_at(f,w[5]+w[6]/2))); I->old=!I->mine&&x[5]==8192&&home_at(f,8192); I->used=o[510]==0x55&&o[511]==0xaa;
  return NULL; }
// A language from the internet goes along in the free space before the first system (sectors 96 to 1535). init puts it in its place at the first start
static int inst_lang(int f,const char*setup){
  static const char dir[]="/lamella/lang/"; static u8 z[512]; memset(z,0,512); const char*p=setup?strstr(setup,"\nlang "):NULL; char c[8]={0},q[64]; for(int i=0;p&&i<7&&p[6+i]>' ';i++) c[i]=p[6+i]; if(c[0]&&strcmp(c,"en")&&strcmp(c,"ja")&&strcmp(c,"zh")&&strcmp(c,"ko")){
    u32 n[2]={0,0}; u64 at=97; for(int k=0;k<2;k++){ snprintf(q,64,"%s%s.%s",dir,c,k?"ttf":"txt"); i64 s=open(q,O_CLOEXEC,0); if(s<0) continue; u64 l; char*b=slurp(s,&l); close(s); u64 r=(l+511)&~511ULL; if(at+r/512>1536){ free(b); continue; } u8*t=malloc(r+1); memset(t,0,r+1); memcpy(t,b,l); free(b); int bad=l&&pwrite(f,t,r,at*512)!=(i64)r; free(t); if(bad) return -1; n[k]=l; at+=r/512; }
    memcpy(z,"LAMLNG1",8); memcpy(z+8,c,8); memcpy(z+16,n,8); }
  return pwrite(f,z,512,96*512)!=512; }
const char*inst_run(struct inst*I,u32 skip,int keep,const char*setup,void(*cb)(int,const char*)){
  int f=I->fd; u32*w=I->w; const char*e=NULL,*bad="cannot write to the disk"; keep=keep&&I->mine; static u8 zero[512]; if(pwrite(f,zero,512,0)!=512) return bad;   // Do not let it start until everything is done
  if((e=upd_put(&I->u,f,w[0]*512ULL,skip,cb))) return e; if(pwrite(f,zero,512,w[1]*512ULL)!=512) return bad; if(!keep) for(int i=0;i<2;i++) if(pwrite(f,zero,512,(w[5]+w[6]/2*(u64)i)*512)!=512) return bad;
  static u8 z[17*512]; memset(z,0,sizeof z); if(keep){ if(I->saved){ u32 q[2]={0,1}; memcpy(z,"LAMREQ1",8); memcpy(z+8,q,8); if(pwrite(f,z,512,80*512)!=512) return bad; } }   // At the next start, keep only /home and drop changes to system files
  else if(pwrite(f,z,sizeof z,64*512)!=sizeof z) return bad;
  memset(z,0,512); if(setup) snprintf((char*)z,512,"LAMSET1\n%s",setup); if(pwrite(f,z,512,81*512)!=512) return bad;   // The kernel hands it to init (kernel/disk.c)
  if(inst_lang(f,setup)) return bad;
  { u32 at; memcpy(&at,I->bt+470,4); i64 s=open("/lamella/boot.esp",O_CLOEXEC,0); if(s>=0){ u64 l; char*b=slurp(s,&l); close(s); int k=!at||l>(2048-at)*512ULL||(l&511)||pwrite(f,b,l,at*512ULL)!=(i64)l; free(b); if(k) return bad; } }   // The partition UEFI starts from
  if(pwrite(f,I->bt+512,57*512,512)!=57*512||pwrite(f,I->bt,512,0)!=512) return bad; memset(z,0,512); cb(100,"Done"); return NULL; }
int install_main(int c,char**v){
  int yes=0,keep=-1,desk=-1,dn=-1; u32 skip=0; static char set[480],name[40],pw[160],pw2[160],hash[128]; for(int i=1;i<c;i++){ if(!strcmp(v[i],"--yes-erase-disk")) yes=1; else if(!strcmp(v[i],"--erase-home")) keep=0; else if(!strncmp(v[i],"--without=",10)){ for(int k=0;k<NP;k++) if(strstr(v[i]+10,P[k].key)) skip|=P[k].g; } else if(!strncmp(v[i],"--disk=",7)&&v[i][7]>'0'&&v[i][7]<='9') dn=atoi(v[i]+7)-1; else if(!strcmp(v[i],"--start=desktop")) desk=1; else if(!strcmp(v[i],"--start=shell")) desk=0; else { eprintf("usage: install [--disk=N] [--start=desktop|shell] [--without=desktop,fonts,windows,linux,apt] [--erase-home] [--yes-erase-disk]\n"); return 1; } }
  static struct dinfo L[9]; int nd=inst_disks(L,9); if(nd>1&&dn<0){   // Never guess which one may be erased
    printf("This computer has %d disks:\n",nd); for(int i=0;i<nd;i++) printf("  %d  %-22s %7u MB  %s\n",i+1,L[i].where,L[i].secs/2048,L[i].model); if(yes){ eprintf("install: say which one, for example --disk=1\n"); return 1; }
    while(dn<0){ const char*l=ask("\nWhich disk is for Lamella? Everything on it will be erased. Number, or q to quit: "); if(!l||*l=='q') goto no; int k=atoi(l); if(k>=1&&k<=nd) dn=k-1; } printf("\n"); }
  static struct inst I; const char*e=inst_open(&I,MAX(dn,0)); if(e){ eprintf("install: %s\n",e); return 1; } u64*z=I.z; int mine=I.mine;
  printf("\033[1mInstall Lamella %s\033[0m\n\nDisk: %s, %d MB%s%s%s\n",I.u.h.ver,I.where,(int)(I.size>>20),I.model[0]?", ":"",I.model,mine?" (has Lamella)":I.old?" (has an older Lamella)":I.used?" (has data on it)":"");
  if(!yes&&desk<0){ printf("\nHow do you use it?\n  1  Desktop: windows, mouse and apps open at the start\n  2  Command line, with the desktop ready (type: desktop)\n  3  Command line only, no desktop. For very old or slow computers\n"); for(;;){ const char*l=ask("\nNumber (Enter: 1), q to quit: "); if(!l||*l=='q') goto no; if(*l&&(*l<'1'||*l>'3')) continue; desk=!*l||*l=='1'; if(*l=='3') skip|=G_DESK|G_FONT; break; } }
  while(!yes){ u64 t=z[NP]; printf("\nWhat to install:\n      Kernel, shell and basic commands  %d KB\n",(int)(z[NP]>>10)); for(int i=0;i<NP;i++) if(z[i]){ int on=!(skip&P[i].g); if(on) t+=z[i]; printf("  %d [%c] %-34s %d KB\n",i+1,on?'x':' ',P[i].name,(int)(z[i]>>10)); }
    const char*l=ask("\nNumber to turn on or off, Enter to go on, q to quit: "); if(!l||*l=='q') goto no; if(!*l) break; int i=atoi(l)-1; if(i<0||i>=NP||!z[i]){ printf("Please type a number from the list.\n"); continue; } skip^=P[i].g; }
  if(keep<0) keep=mine; if(mine&&keep&&!yes){ const char*l=ask("Keep the files in /home from the old installation? [Y/n] "); if(!l) goto no; keep=(l[0]|32)!='n'; }
  while(!yes){ const char*l=ask("Your name, small letters (Enter: no user, everything runs as root): "); if(!l) goto no; if(!*l) break; const char*b=ac_bad(l); if(b){ printf("%s\n",b); continue; } if(ac_prompt(0,"Password (Enter: none): ",pw,129,0)<0||ac_prompt(0,"Again: ",pw2,129,0)<0) goto no; if(strcmp(pw,pw2)){ printf("The two are not the same.\n"); continue; } strcpy(name,l); ac_hash(pw,hash); memset(pw,0,160); memset(pw2,0,160); break; }
  if(!yes){ printf("\n\033[1;31mEverything on this disk will be erased%s.\033[0m\n",mine&&keep?", except /home":""); if(I.old) printf("The /home of the older Lamella cannot be kept.\n"); const char*l=ask("Type yes to start: "); if(!l||strcmp(l,"yes")) goto no; }
  if(skip&G_DESK) desk=0; { int n=0; char k[4]={0}; i64 h=open("/dev/keymap",0,0); if(h>=0){ read(h,k,2); close(h); } if(name[0]) n=snprintf(set,480,"user %s %s ask\n",name,hash[0]?hash:"-"); snprintf(set+n,480-n,"start %s\nkeymap %s\n",desk==1?"desktop":"shell",k[0]=='u'?"us":"jp"); }
  if((e=inst_run(&I,skip,keep,set,upd_bar))){ eprintf("\ninstall: %s\n",e); return 1; }
  printf("\nLamella is installed. Take out the CD, then type: reboot\nLater you can change: useradd NAME, startup desktop|shell, hostname NAME\n"); return 0;
no: printf("Nothing was changed.\n"); return 0; }
