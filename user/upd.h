// Finds an update file and installs it to the slot that is not running
#pragma once
const char*lang_get(unsigned char**records,unsigned long long*len);
#include "ulib.h"
struct sha { u32 h[8]; u64 n; u8 b[64]; }; void sha_init(struct sha*); void sha_add(struct sha*,const void*,u64); void sha_end(struct sha*,u8 out[32]); double root(double x,int n);
struct uhdr { char magic[8]; u32 build,proto,ksecs,isecs,ibytes,sum; u8 sha[32]; char ver[16],note[256]; u8 sig[64]; u32 skip,fs,splash,test; u8 pad[96]; };   // Same as kernel/k.h
struct upd { struct uhdr h; int fd; char from[64]; struct ext { u64 off,len; } *x; int nx; u64 size; int net; };   // net: only found on the internet, not downloaded yet
// Groups that can be left out. A group is not written if its bit in skip is set
enum { G_DESK=1, G_FONT=2, G_WIN=4, G_LINUX=8, G_APT=16, G_BOOT=128 };   // BOOT: boot part for the installer (not put on the disk)
u32 upd_group(const char*name);
struct cur { u32 build,obuild,skip,oldfs; char ver[16],over[16],state[16]; };   // This version and the other one (obuild 0 = none)
int upd_cur(struct cur*);
int upd_find(struct upd*,const char*path);   // 0=found. If path is NULL, looks at USB sticks, then at the second disk
const char*upd_install(struct upd*,void(*cb)(int pct,const char*what));   // NULL=success. Otherwise explains the error
const char*upd_put(struct upd*,int fd,u64 base,u32 skip,void(*cb)(int,const char*));   // Writes the system from base in fd
void upd_bar(int pct,const char*what); int upd_read(struct upd*,void*,u64 n,u64 off);
const char*upd_switch(void);                 // Try the other one at the next start
void upd_close(struct upd*);
const char*upd_net_find(struct upd*); const char*upd_net_load(struct upd*,void(*cb)(int,const char*)); int upd_signed(const struct uhdr*);   // user/net.c. signed: 1=genuine 0=no signature -1=bad
int update_main(int c,char**v); int install_main(int c,char**v);
