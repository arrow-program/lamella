// Installing to the disk, shared by the text version (inst.c) and the one with pictures (card.c)
#pragma once
#include "upd.h"
enum { NP=5 }; extern const struct part { u32 g; const char*key,*name,*brief; } P[NP];
struct dinfo { u32 unit,secs; char where[24],model[41]; };                         // Same as in kernel/k.h
int inst_disks(struct dinfo*,int max);                                              // The disks of this computer
struct inst { struct upd u; u64 size,z[NP+1]; int fd,mine,saved,old,used; char where[24],model[41]; u32 w[7]; u8*bt; };   // z: bytes of each part, the last one is what always goes in  mine: has our /home  old: of 0.3 and older, cannot be kept  used: has data
const char*inst_open(struct inst*,int n);   // n: which one of inst_disks
 const char*inst_run(struct inst*,u32 skip,int keep,const char*setup,void(*cb)(int,const char*));   // setup: lines for /etc/setup (init.c), or NULL
extern void(*upd_part)(u32 group,int bytes);   // Called while copying, for every 512 bytes (upd.c)
