// Installs a Lamella started from a CD or similar to the first IDE disk
#include "upd.h"
static const struct { u32 g; const char*key,*name; } P[]={{G_DESK,"desktop","Desktop (windows, mouse, apps)"},{G_FONT,"fonts","Smooth fonts and Japanese text"},{G_WIN,"windows","Windows programs (.exe)"},{G_LINUX,"linux","BusyBox (extra Linux commands)"},{G_APT,"apt","Debian packages from the net (apt)"}}; enum { NP=5 };
static char line[64]; static const char*ask(const char*q){ printf("%s",q); flush(); char*l=readline_fd(0,NULL); if(!l){ printf("\n"); return NULL; } snprintf(line,64,"%s",l); free(l); char*e=strchr(line,'\n'); if(e) *e=0; return line; }
static void sizes(struct upd*u,u64*z){ u64 o=512*(1+(u64)u->h.ksecs),end=o+u->h.isecs*512ULL; z[NP]=o; u8 b[512]; while(o<end&&!upd_read(u,b,512,o)&&b[0]){ char n[101]={0}; memcpy(n,b,100); u64 s=0; for(int i=124;i<136&&b[i];i++) if(b[i]>='0'&&b[i]<='7') s=s*8+b[i]-'0'; s=512+((s+511)&~511ULL); u32 g=upd_group(n); int k=NP; for(int i=0;i<NP;i++) if(P[i].g==g) k=i; z[k]+=s; o+=s; } }
static int home_at(int f,u32 lba){ u8 b[512]; return pread(f,b,512,lba*512ULL)==512&&!memcmp(b,"KASANE1",8); }   // Mark of the /home of 0.3 and older
static int saved_at(int f,u32 lba){ static u8 b[16*512]; if(pread(f,b,sizeof b,64*512)!=sizeof b) return 0; for(int k=0;k<8192;k+=4096){ u32 at; memcpy(&at,b+k+12,4); if(!memcmp(b+k,"LAMFS1",7)&&at==lba) return 1; } return 0; }   // Saved data in the current format (kernel/disk.c)
int install_main(int c,char**v){
  int yes=0,keep=-1; u32 skip=0; for(int i=1;i<c;i++){ if(!strcmp(v[i],"--yes-erase-disk")) yes=1; else if(!strcmp(v[i],"--erase-home")) keep=0; else if(!strncmp(v[i],"--without=",10)){ for(int k=0;k<NP;k++) if(strstr(v[i]+10,P[k].key)) skip|=P[k].g; } else { eprintf("usage: install [--without=desktop,fonts,windows,linux,apt] [--erase-home] [--yes-erase-disk]\n"); return 1; } }
  struct cur k; if(upd_cur(&k)||strcmp(k.state,"live")){ eprintf("install: start the computer from the Lamella CD to install.\n"); return 1; }
  i64 f=open("/dev/hda",O_RDWR,0); if(f<0){ eprintf("install: no IDE disk was found.\nIn a virtual machine, attach the disk to an IDE controller. SATA disks are not supported yet.\n"); return 1; }
  u64 size=0; ioctl(f,0x80081272,&size); static u8 bt[58*512],o[1024]; i64 bf=open("/lamella/boot.bin",0,0); if(bf<0||read(bf,bt,sizeof bt)!=sizeof bt){ eprintf("install: /lamella/boot.bin is missing\n"); return 1; } close(bf);
  u32 w[7],x[7]; memcpy(w,bt+516,28); u64 need=(w[5]+(u64)w[6])*512; if(size<need){ eprintf("install: the disk is too small (%d MB). %d MB is needed.\n",(int)(size>>20),(int)((need+1048575)>>20)); return 1; }
  struct upd u; if(upd_find(&u,"/dev/live")){ eprintf("install: the system on the CD cannot be read\n"); return 1; } u64 z[NP+1]={0}; sizes(&u,z);   // Groups that are not on the CD are not put in skip (so that they arrive if a later version adds them)
  if(pread(f,o,1024,0)!=1024){ eprintf("install: cannot read the disk\n"); return 1; } memcpy(x,o+516,28); int saved=saved_at(f,w[5]),mine=saved||(x[5]==w[5]&&x[6]==w[6]&&(home_at(f,w[5])||home_at(f,w[5]+w[6]/2))),old=!mine&&x[5]==8192&&home_at(f,8192),used=o[510]==0x55&&o[511]==0xaa;
  static const char*const at[]={"primary master","primary slave","secondary master","secondary slave"}; const char*where=at[ioctl(f,0x4c01,0)&3];
  printf("\033[1mInstall Lamella %s\033[0m\n\nDisk: IDE %s, %d MB%s\n",u.h.ver,where,(int)(size>>20),mine?" (has Lamella)":old?" (has an older Lamella)":used?" (has data on it)":"");
  while(!yes){ u64 t=z[NP]; printf("\nWhat to install:\n      Kernel, shell and basic commands  %d KB\n",(int)(z[NP]>>10)); for(int i=0;i<NP;i++) if(z[i]){ int on=!(skip&P[i].g); if(on) t+=z[i]; printf("  %d [%c] %-34s %d KB\n",i+1,on?'x':' ',P[i].name,(int)(z[i]>>10)); }
    const char*l=ask("\nNumber to turn on or off, Enter to go on, q to quit: "); if(!l||*l=='q') goto no; if(!*l) break; int i=atoi(l)-1; if(i<0||i>=NP||!z[i]){ printf("Please type a number from the list.\n"); continue; } skip^=P[i].g; }
  if(keep<0) keep=mine; if(mine&&keep&&!yes){ const char*l=ask("Keep the files in /home from the old installation? [Y/n] "); if(!l) goto no; keep=(l[0]|32)!='n'; }
  if(!yes){ printf("\n\033[1;31mEverything on this disk will be erased%s.\033[0m\n",mine&&keep?", except /home":""); if(old) printf("The /home of the older Lamella cannot be kept.\n"); const char*l=ask("Type yes to start: "); if(!l||strcmp(l,"yes")) goto no; }
  const char*e=NULL; static u8 zero[512]; if(pwrite(f,zero,512,0)!=512) e="cannot write to the disk";   // Do not let it start until everything is done
  if(!e) e=upd_put(&u,f,w[0]*512ULL,skip,upd_bar); if(!e&&pwrite(f,zero,512,w[1]*512ULL)!=512) e="cannot write to the disk"; if(!e&&!(mine&&keep)) for(int i=0;i<2;i++) if(pwrite(f,zero,512,(w[5]+w[6]/2*(u64)i)*512)!=512) e="cannot write to the disk";
  if(!e){ static u8 z[17*512]; if(mine&&keep){ if(saved){ u32 q[2]={0,1}; memcpy(z,"LAMREQ1",8); memcpy(z+8,q,8); if(pwrite(f,z,512,80*512)!=512) e="cannot write to the disk"; } }   // At the next start, keep only /home and drop changes to system files
    else if(pwrite(f,z,sizeof z,64*512)!=sizeof z) e="cannot write to the disk"; }
  if(!e&&(pwrite(f,bt+512,sizeof bt-512,512)!=(i64)sizeof bt-512||pwrite(f,bt,512,0)!=512)) e="cannot write to the disk"; close(f); if(e){ eprintf("\ninstall: %s\n",e); return 1; } upd_bar(100,"Done");
  printf("\nLamella is installed. Take out the CD, then type: reboot\n"); return 0;
no: printf("Nothing was changed.\n"); return 0; }
