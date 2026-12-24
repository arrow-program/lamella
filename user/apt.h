// Shared only inside apt. index.c = getting and indexing the lists, solve.c = dependencies, apt.c = install, remove, commands
#pragma once
#include "net.h"
#include "unpack.h"
#define DB "/var/lib/dpkg"
#define LS "/var/lib/apt"
#define CACHE "/var/cache/apt"
enum { F_NAME, F_VER, F_ARCH, F_DEP, F_PROV, F_CONF, F_BRK, F_REPL, F_REC, F_SIZE, F_ISIZE, F_SHA, F_FILE, F_DESC, F_SECT, F_HOME, NF };
struct pk { struct pk*next; int src; u32 off; char*raw; const char*f[NF],*local; int user; };      // One entry of a list. local: a .deb on this machine
struct in { const char*name,*ver,*dep,*prov,*conf,*brk,*repl,*desc,*isize; char*para; int ok,autoi,gone; struct pk*up; };   // What is installed. ok=0: stopped halfway
struct dep { char name[128],op[3],ver[128]; int alt; };                       // alt: the next one is an alternative ("or")
struct source { char uri[256],suite[64],comp[32],id[128]; };
extern struct in*I; extern int ni; extern struct pk*P[2048]; extern int np,no; extern struct pk*O[2048]; extern char why[512]; extern int nospace;   // P: decided to install O: order of installing
// index.c
int vcmp(const char*a,const char*b); int vok(const char*v,const char*op,const char*want); const char*dep_next(const char*s,struct dep*d); int prov_has(const char*prov,const struct dep*d);
int sources(struct source**); int find(const char*name,struct pk**o,int max); struct pk*best(const struct dep*d); int scan(int(*cb)(struct pk*,void*),void*ctx); int update(void); struct pk*pk_from(char*para);
const char*fetch(const char*url,u64 size,const char*sha,const char*to,const char*label); void mkdirs(const char*path); int hexsha(const u8 d[32],char o[65]); int sha_file(const char*p,char o[65]); char*field_of(const char*para,const char*key);
// solve.c
int assumed(const char*n); int refused(const char*n); struct in*inst(const char*name); int met(const struct dep*d); int plan(struct pk*p); int settle(void); void drop_to(int n,int o); int groups(const char*dep,int(*f)(const char*group,void*),void*c); int gmet(const char*g);
