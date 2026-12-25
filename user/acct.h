// Users: /etc/passwd, /etc/group, /etc/shadow (same format as Linux) and /etc/login
#pragma once
#include "ulib.h"
#define SYSTMP "/dev/.sys"             // Temporary files of root. Nobody else can enter
#define PATH_ "/usr/local/bin:/usr/bin:/bin:/usr/sbin:/linux"
struct acct { char name[33],full[64],home[128],shell[64]; u32 uid,gid; };
enum { AC_MAX=32 };
int ac_find(const char*name,i64 uid,struct acct*); int ac_list(struct acct*,int max);   // By name, or by number when name is NULL. 0=found -1=no  /  Ordinary users (numbers from 1000). Returns how many
int ac_in(const char*name,const char*group); int ac_group(const char*name,i64 gid,char*out); int ac_auto(char*name);   // ac_group: the number of a group, or its name in out. -1=no
int ac_check(const char*name,const char*pw); int ac_open(const char*name); void ac_crypt(const char*pw,const char*set,char o[128]); void ac_hash(const char*pw,char o[128]);   // ac_open: has no password. ac_crypt: the $6$ form of glibc
const char*ac_bad(const char*name); const char*ac_add(const char*name,const char*full,const char*hash,int admin); const char*ac_del(const char*name,int home); const char*ac_pass(const char*name,const char*hash); const char*ac_admin(const char*name,int on); const char*ac_setauto(const char*name);   // NULL=done, otherwise what went wrong. For root
const char*host_bad(const char*); const char*host_set(const char*);   // Name of the computer: /etc/hostname
int ac_become(const struct acct*); char**ac_env(const struct acct*); int ac_prompt(int fd,const char*q,char*b,int n,int show); int ac_line(int fd,char*b,int n);   // ac_prompt: without showing what is typed. -1=stopped. ac_line: not one byte more than the line
