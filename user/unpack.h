// Unpacking: gzip, xz (LZMA2), tar, ar. Reads and passes on a little at a time, so it only needs memory for the dictionary (usually 8MB for xz)
#pragma once
#include "ulib.h"
typedef int (*sink_t)(void*,const u8*,u64);                       // Stops if it returns anything but 0
struct src { i64(*get)(void*,u8*,u64,u64); void*ctx; u64 at,end; u32 p,n; u8 b[65536]; };   // get(ctx, where to, length, position)
const char*unpack(struct src*,sink_t,void*);                      // The format is decided by looking at the contents (gzip / xz / plain). NULL=success
int ar_find(struct src*,const char*name,char*full);               // Sets at and end to the member of an ar whose name begins with name. 0=found
struct tent { char*name,*link; int type; u32 mode; u64 size; i64 mtime; };   // type: '0' file '1' hard link '2' link '5' folder
struct tar { void*ctx; const char*(*ent)(void*,struct tent*); const char*(*data)(void*,const u8*,u64); const char*(*end)(void*); const char*err; u8 h[512]; u32 hn; u64 left,pad; int mode,done; char*lname,*llink,*ext; u64 en; };
int tar_sink(void*tar,const u8*,u64); void tar_free(struct tar*);
