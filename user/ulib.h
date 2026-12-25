// The small user library of Lamella (instead of libc)
#pragma once
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64; typedef long long i64; typedef int i32; typedef short i16;
#define NULL ((void*)0)
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
static inline i64 sys6(i64 n,i64 a,i64 b,i64 c,i64 d,i64 e,i64 f){ i64 r; register i64 r10 __asm__("r10")=d,r8 __asm__("r8")=e,r9 __asm__("r9")=f; __asm__ volatile("syscall":"=a"(r):"a"(n),"D"(a),"S"(b),"d"(c),"r"(r10),"r"(r8),"r"(r9):"rcx","r11","memory"); return r; }
#define SC(n,a,b,c,d) sys6(n,(i64)(a),(i64)(b),(i64)(c),(i64)(d),0,0)
#define read(f,b,n) SC(0,f,b,n,0)
#define write(f,b,n) SC(1,f,b,n,0)
#define open(p,f,m) SC(2,p,f,m,0)
#define close(f) SC(3,f,0,0,0)
#define stat(p,s) SC(4,p,s,0,0)
#define lstat(p,s) SC(6,p,s,0,0)
#define pread(f,b,n,o) SC(17,f,b,n,o)
#define pwrite(f,b,n,o) SC(18,f,b,n,o)
#define lseek(f,o,w) SC(8,f,o,w,0)
#define ioctl(f,c,a) SC(16,f,c,a,0)
#define pipe(p) SC(22,p,0,0,0)
#define dup2(a,b) SC(33,a,b,0,0)
#define getpid() SC(39,0,0,0,0)
#define fork() SC(57,0,0,0,0)
#define execve(p,a,e) SC(59,p,a,e,0)
#define exit_now(c) SC(231,c,0,0,0)
#define waitpid(p,s,o) SC(61,p,s,o,0)
#define kill(p,s) SC(62,p,s,0,0)
#define getcwd(b,n) SC(79,b,n,0,0)
#define chdir(p) SC(80,p,0,0,0)
#define rename(a,b) SC(82,a,b,0,0)
#define mkdir(p,m) SC(83,p,m,0,0)
#define rmdir(p) SC(84,p,0,0,0)
#define unlink(p) SC(87,p,0,0,0)
#define readlink(p,b,n) SC(89,p,b,n,0)
#define chmod(p,m) SC(90,p,m,0,0)
#define setpgid(a,b) SC(109,a,b,0,0)
#define getdents(f,b,n) SC(217,f,b,n,0)
enum { O_WR=1, O_RDWR=2, O_CREAT=0100, O_TRUNC=01000, O_APPEND=02000, O_CLOEXEC=02000000 };
struct st { u64 dev,ino,nlink; u32 mode,uid,gid,pad; u64 rdev; i64 size,blksize,blocks; i64 atime,an,mtime,mn,ctime,cn,un[3]; };
struct dent { u64 ino; i64 off; u16 len; u8 type; char name[]; };
#define ISDIR(m) (((m)&0170000)==0040000)
#define ISLNK(m) (((m)&0170000)==0120000)
struct tio { u32 i,o,c,l; u8 line,cc[19]; };
extern char **environ;
void *memset(void*,int,u64); void *memcpy(void*,const void*,u64); void *memmove(void*,const void*,u64); int memcmp(const void*,const void*,u64);
u64 strlen(const char*); int strcmp(const char*,const char*); int strncmp(const char*,const char*,u64); char *strcpy(char*,const char*); char *strchr(const char*,int); char *strrchr(const char*,int); char *strstr(const char*,const char*); char *strdup(const char*); int strcasecmp(const char*,const char*);
struct mark { void*a; char*p; }; extern int m_tmp; struct mark m_mark(void); void m_drop(struct mark); i64 atoi(const char*); void *malloc(u64); void free(void*); void *realloc(void*,u64);
typedef __builtin_va_list va_list;
int vfmt(void(*put)(void*,char),void*ctx,const char*f,va_list ap);
int snprintf(char*,u64,const char*,...); int printf(const char*,...); int eprintf(const char*,...); void putch(char); void puts_(const char*); void outn(const void*,u64); void flush(void); void exit(int) __attribute__((noreturn));
// tz_off: seconds to add to t for the local time. The rule is in /etc/TZ, as POSIX writes it (EST5EDT,M3.2.0,M11.1.0)
char *getenv(const char*); const char*homef(const char*n); i64 tz_off(i64 t); void tz_load(void); void sigset(int s,void*h); int tty_raw(struct tio*save,int on); const char *errstr(i64); char *readline_fd(int fd,int *len); // Returns one line from malloc (with its newline). NULL at the end
char *slurp(int fd,u64*len); u64 now_ms(void); int glob_match(const char*p,const char*s); void sort_ptrs(char**,int,int(*)(const char*,const char*));
int main(int,char**);
