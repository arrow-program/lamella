// ネットワークの道具: 名前引き、TLS 1.3、HTTP、暗号の部品
#pragma once
#include "upd.h"
int ct_diff(const void*,const void*,u64); void sha512(const u8*,u64,const u8*,u64,const u8*,u64,u8 o[64]); void hmac(const u8*k,u64 kn,const u8*a,u64 an,const u8*b,u64 bn,u8 o[32]);
void hkdf_label(const u8 sec[32],const char*label,const u8*ctx,u64 cn,u8*o,u64 n);
void aead_seal(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,u8*p,u64 n);        // p の後ろに 16 バイトの印を付ける
int aead_open(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,u8*p,u64 n);         // n は印を含む。0=正しい
void x25519(u8 o[32],const u8 k[32],const u8 u[32]); int ed25519_ok(const u8 sig[64],const u8*m,u64 n,const u8 pub[32]);
struct tkey { u8 sec[32],key[32],iv[12]; u64 seq; };
struct tls { int fd,on,eof; struct tkey rx,tx; u8*rec; u32 at,len; u8*hs; u32 hn; };        // on: 0=そのまま 1=暗号化。rec: 復号した中身
const char*tls_open(struct tls*,int fd,const char*host,int secure); i64 tls_read(struct tls*,void*,u64); int tls_write(struct tls*,const void*,u64); void tls_close(struct tls*);   // tls_read: 0=終わり -1=誤り
int net_wait(int sec);                                 // 住所が決まるのを待つ。0=使える
int resolve(const char*host,u32*ip,int max);           // 見つかった数。ip は上位から並ぶ数
const char*http_get(const char*url,u64 off,u64 n,int(*sink)(void*,const u8*,u64),void*ctx);   // off から n バイト。NULL=成功
int net_main(int c,char**v); int ping_main(int c,char**v);
