// Network tools: name lookup, TLS 1.3, HTTP, cryptography
#pragma once
#include "upd.h"
int ct_diff(const void*,const void*,u64); void sha512(const u8*,u64,const u8*,u64,const u8*,u64,u8 o[64]); void hmac(const u8*k,u64 kn,const u8*a,u64 an,const u8*b,u64 bn,u8 o[32]);
void hkdf_label(const u8 sec[32],const char*label,const u8*ctx,u64 cn,u8*o,u64 n);
void aead_seal(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,u8*p,u64 n);        // Adds a mark of 16 bytes after p
int aead_open(const u8 key[32],const u8 nonce[12],const u8*aad,u64 an,u8*p,u64 n);         // n includes the mark. 0=right
void x25519(u8 o[32],const u8 k[32],const u8 u[32]); int ed25519_ok(const u8 sig[64],const u8*m,u64 n,const u8 pub[32]);
struct tkey { u8 sec[32],key[32],iv[12]; u64 seq; };
struct tls { int fd,on,eof; struct tkey rx,tx; u8*rec; u32 at,len; u8*hs; u32 hn; };        // on: 0=plain 1=encrypted. rec: decrypted contents
const char*tls_open(struct tls*,int fd,const char*host,int secure); i64 tls_read(struct tls*,void*,u64); int tls_write(struct tls*,const void*,u64); void tls_close(struct tls*);   // tls_read: 0=end -1=error
int net_wait(int sec);                                 // Wait until there is an address. 0=ready
int resolve(const char*host,u32*ip,int max);           // Returns how many were found. ip has the highest part first
const char*http_get(const char*url,u64 off,u64 n,int(*sink)(void*,const u8*,u64),void*ctx);   // n bytes from off (n=0: all of it). NULL=success
int net_main(int c,char**v); int ping_main(int c,char**v);
int rsa_ok(const u8*mod,int mn,const u8*sig,int sn,const u8 hash[32]); const char*pgp_text(char*t,u64 n,const char*keys,u64 now,char who[40]);   // user/pgp.c
