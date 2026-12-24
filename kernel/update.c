// The two places for the system (slots). Only the one not running can be written, and the next start tries it. The layout of the boot record is in boot/stage2.S
#include "k.h"
struct ctl { u32 magic,gen,active,trying,tries,sum; };
#define CTL_LBA 56
static u32 csum(struct ctl*c){ return ~(c->magic+c->gen+c->active+c->trying+c->tries); }
static int usable(void){ return BOOT->slot_secs&&BOOT->data_secs; }   // fs_boot_disk sets data_secs to 0 if there is no IDE disk
static int ctl_get(struct ctl*o){ int k=-1; u8*b=kmalloc(512); if(!b) return -ENOMEM; for(int i=0;i<2;i++){ if(disk_rw(CTL_LBA+i,b,1,0)) continue; struct ctl*c=(void*)b; if(c->magic==0x424d414c&&c->sum==csum(c)&&(k<0||c->gen>o->gen)) *o=*c,k=i; } kfree(b); if(k<0){ *o=(struct ctl){0x424d414c,0,BOOT->slot,~0u,0,0}; return 1; } return k; }
static int ctl_put(struct ctl*c,int k){ u8*b=kmalloc(512); if(!b) return -ENOMEM; memset(b,0,512); c->gen++; c->sum=csum(c); memcpy(b,c,sizeof*c); int e=disk_rw(CTL_LBA+(k^1),b,1,1); kfree(b); return e; }
int slot_rw(u32 lba,void*b,u32 n,int wr){ if(!usable()) return -ENODEV; if(lba>=BOOT->slot_secs||n>BOOT->slot_secs-lba) return -ENOSPC; return disk_rw(BOOT->slot_lba[BOOT->slot^1]+lba,b,n,wr); }
static int other(struct uhdr*h){ int e=slot_rw(0,h,1,0); return e?e:memcmp(h->magic,"LAMUPD1",8)||h->proto!=1?-ENOENT:0; }
int boot_info(char*b,int n){
  struct uhdr*h=kmalloc(512); if(!h) return 0; int f=BOOT->flags,k=ksnprintf(b,n,"slot %d\nskip %u\nstate %s\nthis %u %s\n",BOOT->slot,BOOTHDR->skip,f&BF_LIVE?"live":!usable()?"fixed":f&BF_TRIAL?"trial":f&BF_ONCE?"once":f&BF_FELL?"fellback":"ok",BOOTHDR->build,BOOTHDR->ver); if(f&BF_ESC) k+=ksnprintf(b+k,n-k,"esc\n");
  if(!other(h)){ h->ver[15]=0; k+=ksnprintf(b+k,n-k,"other %u %s\n%s",h->build,h->ver,h->fs?"":"oldfs\n"); } kfree(h); return k; }
int boot_cmd(const char*s){
  if(!usable()) return -ENODEV; if(!strncmp(s,"confirm",7)) fs_confirm(); struct ctl c; int k=ctl_get(&c); if(k<0) return k;
  if(!strncmp(s,"confirm",7)){ if(!(BOOT->flags&(BF_TRIAL|BF_FELL))||c.trying==~0u) return 0; if(BOOT->flags&BF_TRIAL) c.active=BOOT->slot,BOOT->flags=0; c.trying=~0u; c.tries=0; return ctl_put(&c,k); }   // The start is complete
  if(!strncmp(s,"keep",4)){ c.active=BOOT->slot; c.trying=~0u; c.tries=0; BOOT->flags=0; return ctl_put(&c,k); }
  if(!strncmp(s,"try",3)){ struct uhdr*h=kmalloc(512); if(!h) return -ENOMEM; int e=other(h); kfree(h); if(e) return e; c.active=BOOT->slot; c.trying=BOOT->slot^1; c.tries=1; return ctl_put(&c,k); }
  return -EINVAL; }
