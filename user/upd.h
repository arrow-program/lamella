// 更新ファイルを探して、動いていない側のスロットへ入れる
#pragma once
#include "ulib.h"
struct sha { u32 h[8]; u64 n; u8 b[64]; }; void sha_init(struct sha*); void sha_add(struct sha*,const void*,u64); void sha_end(struct sha*,u8 out[32]); double root(double x,int n);
struct uhdr { char magic[8]; u32 build,proto,ksecs,isecs,ibytes,sum; u8 sha[32]; char ver[16],note[256]; u8 sig[64]; u32 skip,fs,splash,test; u8 pad[96]; };   // kernel/k.h と同じ
struct upd { struct uhdr h; int fd; char from[64]; struct ext { u64 off,len; } *x; int nx; u64 size; int net; };   // net: ネットで見つけただけで、まだ取っていない
// 入れるかどうかを選べる組。skip の各ビットが立っている組は書かない
enum { G_DESK=1, G_FONT=2, G_WIN=4, G_LINUX=8, G_BOOT=128 };   // BOOT: インストール用の起動部分 (ディスクの中には入れない)
u32 upd_group(const char*name);
struct cur { u32 build,obuild,skip,oldfs; char ver[16],over[16],state[16]; };   // 今の版と、もう片方 (obuild 0 = 無い)
int upd_cur(struct cur*);
int upd_find(struct upd*,const char*path);   // 0=見つけた。path が NULL なら USB メモリ、2 台目のディスクの順に探す
const char*upd_install(struct upd*,void(*cb)(int pct,const char*what));   // NULL=成功。それ以外は誤りの説明
const char*upd_put(struct upd*,int fd,u64 base,u32 skip,void(*cb)(int,const char*));   // fd の base から OS 本体を書く
void upd_bar(int pct,const char*what); int upd_read(struct upd*,void*,u64 n,u64 off);
const char*upd_switch(void);                 // 次の起動でもう片方を試す
void upd_close(struct upd*);
const char*upd_net_find(struct upd*); const char*upd_net_load(struct upd*,void(*cb)(int,const char*)); int upd_signed(const struct uhdr*);   // user/net.c。signed: 1=本物 0=署名なし -1=おかしい
int update_main(int c,char**v); int install_main(int c,char**v);
