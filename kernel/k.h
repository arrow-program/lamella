// Common definitions of the Lamella kernel. Note: long is 32-bit in MinGW, so always use u64/i64.
#pragma once
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64;
typedef signed char i8; typedef short i16; typedef int i32; typedef long long i64;
#define NULL ((void*)0)
#define PGSZ 4096ULL
#define PHYS 0xffff800000000000ULL
#define KBASE 0xffffffff80000000ULL
#define VMAP 0xffffc00000000000ULL   // kbig
#define P2V(p) ((void*)((u64)(p) + PHYS))
#define V2P(v) ((u64)(v) - PHYS)
#define UTOP 0x800000000000ULL
#define PGUP(x) (((u64)(x) + 4095) & ~4095ULL)
#define PGDN(x) ((u64)(x) & ~4095ULL)
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define HZ 100

enum { EPERM=1, ENOENT=2, ESRCH=3, EINTR=4, EIO=5, ENXIO=6, E2BIG=7, ENOEXEC=8, EBADF=9, ECHILD=10, EAGAIN=11,
  ENOMEM=12, EACCES=13, EFAULT=14, EBUSY=16, EEXIST=17, EXDEV=18, ENODEV=19, ENOTDIR=20, EISDIR=21, EINVAL=22, EMFILE=24,
  ENOTTY=25, EFBIG=27, ENOSPC=28, ESPIPE=29, EROFS=30, EPIPE=32, ERANGE=34, ENAMETOOLONG=36, ENOSYS=38, ENOTEMPTY=39,
  ELOOP=40, ENOTSOCK=88, EDESTADDRREQ=89, EMSGSIZE=90, EPROTOTYPE=91, EPROTONOSUPPORT=93, EOPNOTSUPP=95, EAFNOSUPPORT=97, EADDRINUSE=98, EADDRNOTAVAIL=99, ENETDOWN=100, ENETUNREACH=101,
  ECONNRESET=104, EISCONN=106, ENOTCONN=107, ETIMEDOUT=110, ECONNREFUSED=111, EALREADY=114, EINPROGRESS=115, ERESTART=512 };

enum { SIGHUP=1, SIGINT=2, SIGQUIT=3, SIGILL=4, SIGTRAP=5, SIGABRT=6, SIGBUS=7, SIGFPE=8, SIGKILL=9, SIGUSR1=10, SIGSEGV=11, SIGPIPE=13,
  SIGALRM=14, SIGTERM=15, SIGCHLD=17, SIGCONT=18, SIGSTOP=19, SIGTSTP=20, SIGTTIN=21, SIGTTOU=22, SIGURG=23, SIGWINCH=28 };
#define SIGBIT(s) (1ULL << ((s)-1))

struct regs { u64 r15,r14,r13,r12,rbp,rbx,r11,r10,r9,r8,rax,rcx,rdx,rsi,rdi,vec,err,rip,cs,rflags,rsp,ss; };

// ---- I/O instructions ----
static inline void outb(u16 p, u8 v){ __asm__ volatile("outb %0,%1"::"a"(v),"Nd"(p)); }
static inline void outw(u16 p, u16 v){ __asm__ volatile("outw %0,%1"::"a"(v),"Nd"(p)); }
static inline void outl(u16 p, u32 v){ __asm__ volatile("outl %0,%1"::"a"(v),"Nd"(p)); }
static inline u32 inl(u16 p){ u32 v; __asm__ volatile("inl %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u8 inb(u16 p){ u8 v; __asm__ volatile("inb %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline u16 inw(u16 p){ u16 v; __asm__ volatile("inw %1,%0":"=a"(v):"Nd"(p)); return v; }
static inline void wrmsr(u32 m, u64 v){ __asm__ volatile("wrmsr"::"c"(m),"a"((u32)v),"d"((u32)(v>>32))); }
static inline u64 rdmsr(u32 m){ u32 a,d; __asm__ volatile("rdmsr":"=a"(a),"=d"(d):"c"(m)); return (u64)d<<32|a; }
static inline u64 rdtsc_raw(void){ u32 a,d; __asm__ volatile("rdtsc":"=a"(a),"=d"(d)); return ((u64)d<<32)|a; }
// The time on the first core. The counters of the others can differ a lot: after a restart of the machine, VirtualBox puts only the first one back to 0
extern int smp_on; static inline u64 rdtsc(void){ u64 o=0; if(smp_on) __asm__ volatile("swapgs; mov %%gs:24,%0; swapgs":"=r"(o)); return rdtsc_raw()+o; }
static inline void setcr3(u64 v){ __asm__ volatile("mov %0,%%cr3"::"r"(v):"memory"); }
#define MSR_FS 0xc0000100
#define MSR_GS 0xc0000101
#define MSR_KGS 0xc0000102

// ---- lib.c ----
void *memset(void*,int,u64); void *memcpy(void*,const void*,u64); void *memmove(void*,const void*,u64);
int memcmp(const void*,const void*,u64); u64 strlen(const char*); int strcmp(const char*,const char*);
int strncmp(const char*,const char*,u64); char *strstr(const char*,const char*); char *strcpy(char*,const char*);
int vfmt(char*, int, const char*, __builtin_va_list); int ksnprintf(char*,int,const char*,...); void kprintf(const char*,...); void panic(const char*,...);

// ---- mm.c ----
struct page { u32 ref; u8 order, free, slab, priv; };   // priv: has been shown to a program directly, with the promise to copy on write. 2: there is a copy in kernel/swap.c, tell it before writing (swap_untie)
extern struct page *pages; extern u64 npages, free_pages_count, total_pages_count;
void mm_init(void);
// kernel/swap.c
void *kbig(u64 n); void vmap_init(void); void swap_init(void); u32 swap_put(const void *page); void swap_write(void *const *page, u32 *num, u32 n); int swap_get(u32 i, void *page, int more); void swap_hold(u32 i); u32 swap_twin(u64 pa); void swap_tie(u32 i, u64 pa); void swap_untie(u64 pa); u64 swap_page(u32 i); void swap_drop(u32 i); void swap_info(u64 *five); void chacha(const u32 *key, u64 num, void*, u64 n);
u32 fs_swap_new(u32 want, u32 *got); void fs_swap_free(u32 blk); u32 fs_swap_ahead(u32 blk, u32 n); int fs_swap_rw(u32 blk, void*, u32 n, int write); u64 fs_swap_room(void);
#define LOW_MEM MIN(total_pages_count/32,8192)   // With fewer free pages than this (at most 32 MB), start putting things away
#define KEPT MAX(LOW_MEM/8,64)
int mm_swap(int hard); static inline int mem_low(void){ extern u64 free_pages_count, total_pages_count; return free_pages_count<LOW_MEM; }
u64 alloc_pages(int order); u64 alloc_range(u64 n); void free_range(u64 p, u64 n);            // Physical address (0 = out of memory). Filled with zeros
void free_pages(u64 phys);
#define alloc_page() alloc_pages(0)
static inline struct page *pg(u64 phys){ return &pages[phys>>12]; }
void put_page(u64 phys);
void *kmalloc(u64); void kfree(void*);

struct inode;
struct vma { u64 start,end; int prot,flags; struct inode *ino; u64 off, fend; struct vma *next; };
struct mm { u64 cr3; int refs; struct vma *vmas, *hint; u64 brk0, brk, rss; };   // hint: the area found last  rss: how many pages it has
enum { PROT_R=1, PROT_W=2, PROT_X=4, MAP_SHARED=1, MAP_PRIVATE=2, MAP_FIXED=0x10, MAP_ANON=0x20, MAP_NOREPLACE=0x100000, MAP_NORESERVE=0x4000, MAP_RO=1<<30 };   // MAP_RO: shared, from a file opened only for reading. It never becomes writable
struct mm *mm_new(void); struct mm *mm_fork(struct mm*); void mm_put(struct mm*); void mm_switch(struct mm*);
i64 mm_map(struct mm*, u64 addr, u64 len, int prot, int flags, struct inode*, u64 off, u64 fend);
int mm_unmap(struct mm*, u64 s, u64 e); int mm_protect(struct mm*, u64 s, u64 e, int prot);
struct vma *mm_find(struct mm*, u64 a); int mm_fault(struct mm*, u64 va, int write, int exec, int last);
int mm_there(struct mm*, u64 va); int mm_full(void); u64 mm_phys(struct mm*, u64 va); void mm_zap(struct mm*, u64 s, u64 e);
int copy_from_user(void*, u64, u64); int copy_to_user(u64, const void*, u64); i64 str_from_user(char*, u64, u64 max);
int zero_user(u64, u64);

// ---- fs.c ----
enum { T_REG=8, T_DIR=4, T_LNK=10, T_CHR=2, T_FIFO=1, T_SOCK=12 };
enum { DEV_NULL=1, DEV_ZERO, DEV_RANDOM, DEV_TTY, DEV_KEYMAP, DEV_FULL, DEV_DISPLAY, DEV_CONS, DEV_PTMX, DEV_PTS, DEV_INPUT, DEV_BOOT, DEV_SLOT, DEV_USB, DEV_USB0, DEV_HDB, DEV_HDA, DEV_LIVE, DEV_NET, DEV_RESOLV, DEV_SOCK, DEV_NETMON, DEV_NETCON, DEV_DISK, DEV_CHANGES, DEV_BOOTLOG, DEV_EVENT, DEV_CLIP };
struct dentry { struct dentry *next; struct inode *ino; u64 seq; u8 sys; char name[]; };   // sys: a name that came with the system
struct ext { u32 at, blk, n; }; struct gone { struct gone *next; char name[]; };   // n pages of a file from page at are in blocks from blk / name of a deleted system file
struct inode { int type; u32 mode, uid, gid, refs, nlink; u64 num, size, mtime; struct inode *parent; struct dentry *kids; u64 seq;
  u64 *pgs; u64 npgs; char *link; int dev; int proc, pid; struct pipe *pipe;
  struct dentry *last, *cur; struct gone *gone; struct ext *ext; u32 nx, cx, nd, chgs, hid; u8 seal, vol, base, mod, attr, ins, hom, pkg; u32 sys; u8 *mem; u64 bsz; struct inode *ln, *lp; };   // seal: what may no longer be done to a memfd (F_SEAL_*)  vol: never saved  base: the first bsz bytes are inside the system (from sys on the disk, or mem). The rest is in kernel/disk.c
struct pipe { u8 *buf; u32 r, w, readers, writers; };
#define PIPESZ 65536
struct tty; struct file { struct tty *tty; int refs, flags; struct inode *ino; u64 pos; struct pipe *pipe; int wr; char *text; u64 textlen; struct sock *sk; struct ux *ux; struct ev *ev; int watched; };   // watched: how many epolls watch it
#define NFD 4096   // The most open files of one process. The table starts with 64 and grows
struct files { int refs, n; struct file **fd; u8 *cloexec; struct inode *cwd; u32 umask; }; int fd_room(struct files*, u32 n); struct files *files_new(const struct files *from);
extern struct inode *root;
struct task; int perm(struct inode*, int want); int owns(struct inode*); int in_group(u32 gid); int can_del(struct inode *dir, struct inode*); int can_signal(struct task*);   // want: 4=read 2=write 1=run or enter
void fs_init(void); int fs_load_tar(u8*, u64, u32 lba); void fs_built(void);
struct inode *inode_new(int type, u32 mode); void iput(struct inode*); struct inode *iget(struct inode*);
int namei(struct inode *base, const char *path, int follow, struct inode **out);
int nameip(struct inode *base, const char *path, struct inode **parent, char *last);
struct inode *dir_find(struct inode*, const char*); int dir_add(struct inode*, const char*, struct inode*); int dir_del(struct inode*, const char*);
#define PGERR 1ULL
u64 inode_page(struct inode*, u64 idx, int alloc); u64 inode_wpage(struct inode*, u64 idx); i64 inode_read(struct inode*, void*, u64 off, u64 n);
i64 inode_write(struct inode*, const void*, u64 off, u64 n); int inode_trunc(struct inode*, u64); void inode_free(struct inode*);
int inode_path(struct inode*, char*, int max);
i64 file_read(struct file*, u64 ubuf, u64 n, i64 off); i64 file_write(struct file*, u64 ubuf, u64 n, i64 off);
int file_poll(struct file*); void file_put(struct file*); struct file *file_new(void);
i64 sys_open(struct inode*, const char*, int flags, u32 mode); i64 sys_getdents(struct file*, u64, u64); i64 sys_pipe(u64, int);
void put_file(const char *path, int type, u32 mode, const char *link);
// ---- disk.c ----
int fs_boot_disk(void); void fs_mount(void); int fs_sync(void); void fs_tick(int idle); void fs_touch(struct inode*); int fs_move(struct inode*, int vol); void fs_confirm(void); void fs_good(void);
u64 fs_reclaim(u64 pages); u64 fs_cached(void); u64 fs_free(u64 *total); int fs_info(char*, int); int fs_changes(char*, int); int fs_cmd(const char*);

// ---- proc.c ----
enum { RUN, SLEEP, STOPPED, ZOMBIE };
struct sigact { u64 handler, flags, restorer, mask; };
struct sighand { int refs; struct sigact a[65]; };
struct task { struct task *next; int pid, tgid, pgid, sid, tty, state, live, code, dead; struct task *parent, *leader;
  u64 kstack, rsp; struct mm *mm; struct files *files; struct sighand *sig; void *chan; u64 wake, wns; int timedout, hot; u64 caps;
  u64 pending, blocked, saved_mask; int has_saved, stopsig, stop_reported, killed, group_code, in_group_exit;
  u64 fs, gs, clear_tid, alt_sp, alt_size; int alt_flags; struct task *vfork_parent; int vforked; u64 alarm;
  u64 utime, stime, cutime, start; char name[16]; char cmd[256], exe[512]; int cmdlen;
  u32 uid, euid, suid, fsuid, gid, egid, sgid, fsgid, grp[32]; int ngrp, nnp, on, last; struct task *rn, *rp, *wn, *wp, *tn, *tp; int rq, wq; u64 keys; u8 fpu[832+64]; };   // Who runs it. Files are checked with fsuid and fsgid. on: the core it runs on right now + 1  last: the one it ran on last  nnp: no new privileges (setuid programs do not change the user)  rn,rp,rq / wn,wp,wq / tn,tp: places in the lists of who can run, who waits for what, and who waits for a time (kernel/proc.c)  keys: what a poll waits for
#define KSTK 2     // Kernel stack of each process: 16KB
extern struct task *current, *tasks; extern u64 ticks; extern u64 ticks_was;
#define EVERY(n) (ticks/(n)!=ticks_was/(n))   // At a tick: did a multiple of n just go by? (ticks can move by more than 1)

#define FPU(t) ((void*)(((u64)(t)->fpu + 63) & ~63ULL))
// Registers for calculating: x87 and SSE, and with AVX also the upper halves (xsave). fpu_n: how many bytes are used
extern int fpu_n; void fpu_init(void); void fpu_reset(void);
static inline void fpu_save(void*p){ if(fpu_n>512) __asm__ volatile("xsave64 (%0)"::"r"(p),"a"(7),"d"(0):"memory"); else __asm__ volatile("fxsave64 (%0)"::"r"(p):"memory"); }
static inline void fpu_load(void*p){ if(fpu_n>512) __asm__ volatile("xrstor64 (%0)"::"r"(p),"a"(7),"d"(0):"memory"); else __asm__ volatile("fxrstor64 (%0)"::"r"(p):"memory"); }
void sched_init(void); void schedule(void); void sched_fair(void); extern int resched; int sleep_on(void *chan, u64 deadline); int sleep_ns(void *chan, u64 ns); int poll_sleep(u64 ns); void set_run(struct task*); extern struct task *timed; void timer_arm(void); void wakeup(void*); int wakeup_n(void*, int);
void poll_wake(void); void poll_poke(const void*); void poll_wake_on(const void*); extern int poll_chan; extern u64 poll_keys;
// Whoever polls notes a bit for each thing that is looked at. Something that happens to one thing then wakes only those with its bit (two things may share a bit: then somebody looks once too often)
static inline u64 poll_key(const void*p){ return 1ULL<<((u64)p*0x9e3779b97f4a7c15ULL>>58); }
i64 do_clone(struct regs*, u64 flags, u64 stack, u64 ptid, u64 ctid, u64 tls); void do_exit(int code) __attribute__((noreturn));
void do_exit_group(int code) __attribute__((noreturn)); i64 do_wait(int pid, u64 ustat, int opt, u64 ru);
i64 do_execve(struct regs*, const char *path, u64 uargv, u64 uenvp); void start_init(void);
void send_sig(struct task*, int); void send_proc(struct task*, int); int kill_group(int pgid, int sig); void force_sig(int); int sig_pending(void); void sig_deliver(struct regs*, int in_syscall);
i64 sig_return(struct regs*); struct task *find_task(int); i64 do_kill(int,int); i64 do_futex(u64,int,u32,u64,u32); void set_fault_addr(u64);
u64 now_ns(void); u64 wall_ns(void); void time_init(void);

// ---- gfx.c ----
struct gfx { u32 *fb; int w, h; }; int gfx_get(struct gfx*); void gfx_push(int x, int y, int w, int h); const u8 *gfx_glyph(int c);   // gfx_get: 1=can draw dots 0=text screen -1=no screen
extern int splash_on; void splash_start(u64 mem); void splash_redraw(void); void splash_tick(void); void splash_end(void); void splash_key(void); int boot_say(const char*); int boot_log(char*, int); extern int boot_irq; void boot_early(const char*); void boot_mark_on(void); void boot_alive(void); void boot_tick(struct regs*); void boot_stop(struct regs*, u64 sp, const char*msg);   // splash.c
void step(int depth, const char *name); void step_note(const char*, ...); void step_bg(const char *name); void step_done(const char *name, const char *info); u64 tsc_khz(void); u64 tsc_us(u64 d); int tsc_ok(void);   // Steps of the start
void gfx_init(void); void con_flush(int cur, int force); int con_pending(void);
int gfx_mode(int w, int h); int gfx_want(int *w, int *h); int gfx_hint(int *w, int *h); int gfx_info(char*, int);
void gfx_size(int *w, int *h); i64 gfx_ioctl(u64, u64); void gfx_redraw(void); int vbox_port(void); int vbox_mouse_on(int on); int vbox_mouse(u32 *x, u32 *y, int force);

// ---- dev.c ----
void con_tick(void); const char *disk_kind(void); extern int disk_busy; int ser_key(void); void ser_puts(const char*); void fs_req_safe(void); int con_mode(int, int); void con_redraw(void);
struct termios { u32 i,o,c,l; u8 line,cc[19]; };
// One terminal. id 0 = screen and serial, 1 and up = virtual terminal (the /dev/ptmx side reads the output collected in out)
struct tty { int id, refs, slaves, opened, dead, fgpg; u16 winr, winc; struct termios tio; u16 rb[4096]; u32 rr, rw; int lines, ln; u8 lb[1024]; u8 *out; u32 or, ow; };
#define OUTSZ 16384
struct tty *tty_of(struct file*); void tty_put(struct tty*); int ptmx_open(struct file*); int pts_open(struct file*, int noctty); void pts_close(struct tty*); void ptmx_close(struct tty*);
i64 ptmx_read(struct tty*, u64, u64, int); i64 ptmx_write(struct tty*, u64, u64, int nb); int ptmx_poll(struct tty*);

// ---- input.c ----
enum { IE_KEY=1, IE_MOVE, IE_BTN, IE_WHEEL, IE_SIZE, IE_UP };
extern int in_open, kmods; void in_push(int type, int code, int x, int y); int in_ready(void); i64 in_read(u64, u64, int); int in_start(void); void in_stop(void); void in_tick(int force); extern u64 in_poll; void mouse_byte(u8);
void con_init(void); void con_write(const char*, u64); void tty_input(int c); i64 tty_read(struct tty*, u64, u64, int nonblock); i64 tty_write(struct tty*, u64, u64, int nonblock);
int tty_poll(struct tty*); i64 tty_ioctl(struct tty*, u64, u64); void kbd_irq(void); void serial_irq(void); extern int keymap_jp;
int disk_rw(u32 lba, void*, u32 n, int write); /* write: 1=make sure it is written 2=disk_flush_go later */ void disk_flush_go(void); int disk_flush_done(void); int disk_flush_end(void); int hdb_find(void); int hdb_read(u32 lba, void*, u32 n); extern u32 hdb_secs, hda_secs; struct dinfo { u32 unit, secs; char where[24], model[41]; }; int disk_nth(int n, struct dinfo*, int pick); int hda_find(void); int hda_match(u32 lba, const void *want, void *buf); int hda_unit(void); int hda_read(u32 lba, void*, u32 n); void poweroff(void); void reboot(void);
struct bootinfo { u32 ne820, initrd, initrd_size, data_lba, data_secs, slot, flags, slot_lba[2], slot_secs, mark, pad; u64 t[5]; u8 gap[40]; /* from here on only with BF_EFI */ u32 efi, fmt; u64 fb; u32 w, h, line, z; u64 rsdp; };
enum { BF_TRIAL=1, BF_ONCE=2, BF_FELL=4, BF_LIVE=8, BF_ESC=16, BF_EFI=32 };   // Trying / Shift, just once / the new version failed, went back / from a CD / Esc on the start screen / started by UEFI (boot/efi.c)
struct uhdr { char magic[8]; u32 build, proto, ksecs, isecs, ibytes, sum; u8 sha[32]; char ver[16], note[256]; u8 sig[64]; u32 skip, fs, splash, test; u8 pad[96]; };   // skip: groups left out (user/upd.h) fs: save format it can read (0=up to 0.3 1=kernel/disk.c) splash: knows the start screen test: for tests
// Start of an update file and of a slot
#define BOOTHDR ((struct uhdr*)P2V(0x5200))
#define BOOT ((struct bootinfo*)P2V(0x5000))
static inline u64 boot_mem(void){ return BOOT->initrd_size+(BOOT->flags&BF_LIVE?((struct uhdr*)P2V(0x5200))->ksecs*512ULL:0); }   // Sizes of the things stage2 placed
void trap_init(void); void set_kstack(u64);

// ---- nic.c / net.c / rand.c ----
extern u32 nic_pci, nic_rx, nic_tx, nic_drop; extern u8 nic_mac[6]; extern const char *nic_name; int nic_id(u32 id); int nic_init(void); int nic_link(void); void nic_send(const void*, u32 n); void nic_poll(void (*in)(u8*, u32));
struct sock; struct msg { u64 name; u32 nlen, p; u64 iov, niov, ctl, cl; u32 fl, p2; };   // Same layout as msghdr in Linux
void net_init(void); void net_tick(void); void net_poll(void); extern u64 net_next; extern int net_cpu; int net_info(char*, int); int net_resolv(char*, int); int net_cons(char*, int); i64 net_mon(u64 *pos, u64, u64 n); int net_cmd(const char*);
struct sock *sock_new(int type, int proto, int *err); void sock_close(struct sock*); i64 sock_connect(struct sock*, u64, u32, int nb); int sock_poll(struct sock*); i64 sock_rw(struct sock*, u64, u64, int nb, int w);
i64 sock_send(struct sock*, u64 um, struct msg*, int fl, int nb); i64 sock_recv(struct sock*, u64 um, struct msg*, u64 nl, int fl, int nb); i64 sock_ctl(struct sock*, int nr, u64, u64, u64, u64, int nb);
extern u8 sys_missing[64];
// ---- event.c ----
extern u32 poll_gen; extern u64 poll_next; struct ev; void ev_close(struct ev*); void ev_forget(struct file*); i64 ev_fd(u32, int); i64 ev_mem(int); int ev_poll(struct ev*); i64 ev_read(struct ev*, u64, u64, int nb); i64 ev_write(struct ev*, u64, u64, int nb);
i64 tm_new(int clk, int fl); i64 tm_set(struct ev*, int fl, u64, u64 old); i64 tm_get(struct ev*, u64); i64 ep_new(int fl); i64 ep_ctl(struct ev*, int op, int fd, u64); i64 ep_wait(struct ev*, u64, int max, i64 ns);
// ---- unix.c ----
int net_addr(u32*a,u8*mac); int ev_netlink(struct ev*); void nl_tick(void); i64 nl_new(int type,int proto); i64 nl_call(struct ev*,int nr,u64,u64,u64,u64,u64,int nb); i64 if_ioctl(u64 c,u64 u); i64 in_new(int fl); i64 in_add(struct ev*);
struct ux; i64 ux_socket(int type, u64 pair); void ux_close(struct ux*); i64 ux_send(struct ux*, u64 um, struct msg*, int fl, int nb); i64 ux_recv(struct ux*, u64 um, struct msg*, u64 nl, int fl, int nb); i64 ux_rw(struct ux*, u64, u64, int nb, int w); int ux_poll(struct ux*); int ux_ready(struct ux*); i64 ux_ctl(struct ux*, int nr, u64, u64, u64, u64, int nb);
int fd_alloc(struct file*, int cloexec); int fd_link(const char *path, char*, int max);
void krand(void*, u64); void rand_mix(u64);

// ---- sd.c: SATA and NVMe disks ----
extern u32 ahci_pcis[4], nvme_pcis[8]; extern int ahci_n, nvme_n, sd_n; void sd_scan(void); int sd_rw(int u, u32 lba, void*, u32 n, int write); int sd_flush_go(int u); int sd_flush_done(int u); int sd_flush_end(int u); u32 sd_size(int u); void sd_name(int u, char*, int, char*, int); const char *sd_kind(int u); void sd_stop(void);
#ifdef PROF
void sym_name(u64, char*, int); void prof_dump(void);
#endif
// ---- smp.c ----
enum { MAXCPU=32, IPI_TLB=49, IPI_RUN=50, IPI_TICK=51, IPI_SPUR=63, VECS=64 };   // Numbers of interrupts after those of the devices (32-47). 39 and 47 also come when a device changed its mind
struct cpu { u64 kstack, user, id, toff; struct task *cur, *idlet; struct mm *mm; volatile int flush, idle; u64 idle_top, ut, tick, armed; };   // entry.S uses the first two  toff: what to add to its counter to get that of the first core  cur: what runs on it  idlet: what runs when there is nothing  mm: the memory it sees  flush: it has to forget old addresses  idle: 1 it sleeps, 2 it waits awake  ut: ticks spent in programs  tick: when its next tick is due  armed: when its timer rings
extern struct cpu cpus[MAXCPU]; extern int ncpu, nrun, cpu, smp_on; extern volatile int smp_probe; /* nrun: how many cores run programs */ int klock(void); void kunlock(void); void krelax(void); int smp_irq(int vec); void smp_kick(struct task*); void smp_balance(void); int smp_shared(struct mm*); void smp_flush(struct mm*); u64 smp_rate(void); void core_tick(int on); void smp_first(void); void smp_start(void);
void idle_main(void); void sched_idle(void); void finish_switch(void); void cpu_setup(int c); int lapic_on(int first); int lapic_x2(void); u32 lapic_r(int); void lapic_w(int, u32); u32 lapic_id(void); u32 lapic_timer(void); int acpi_cpus(u32*, int max); void fs_tick(int idle);
// ---- shm.c ----
i64 shm_get(int key, u64 size, int fl); i64 shm_at(int id, u64 at, int fl); i64 shm_dt(u64 at); i64 shm_ctl(int id, int cmd, u64 u); void shm_sweep(void);
// ---- acpi.c ----
void acpi_init(void); int acpi_us(u32 us, u64 *tsc); void acpi_off(void); extern u32 pm_port;
// ---- update.c / usb.c ----
int boot_info(char*, int); int boot_cmd(const char*); int slot_rw(u32 lba, void*, u32 n, int write);
void kbd_scan(u8 c); void in_mouse(int abs, int b, int x, int y, int z); i64 in_speed(u64 percent);
void clip_tick(void); void clip_open(struct file*); i64 clip_read(struct file*, u64, u64); i64 clip_write(struct file*, u64, u64); i64 clip_ioctl(struct file*, u64, u64); int clip_poll(struct file*);   // clip.c
extern u32 usb_pcis[4], usb_seq, usb_secs; extern int usb_npci; int usb_start(char*,int); void usb_poll(void);
enum { USB_STICK=1, HID_KBD, HID_MOUSE, HID_TABLET, USB_HUB }; struct usbif { int kind,ifn,in,out,min,mout,iv; }; int usb_parse(const u8*, int n, struct usbif*); void hid_report(int kind, u8 *last, const u8*, int n); void hid_gone(int kind, u8 *last); void hid_tick(void); int hid_tablet_ok(const u8*);
extern u32 usb2_pcis[16]; extern int usb2_n; struct udev2; int usb2_init(void); int usb2_scan(void); int usb2_poll(void); int usb2_kinds(void); struct udev2 *usb2_stick(void); int usb2_bulk(struct udev2*, int in, u64 p, u32 n);   // USB 1.1 and 2.0 (kernel/usb2.c)
int usb_init(void); int usb_open(void); int usb_read(u32 lba, void*, u32 n); void usb_tick(void);
u32 pci_r(u32 d, int o); void pci_w(u32 d, int o, u32 v); u64 pci_bar(u32 d, int n); void *pci_map(u64 a, u64 n);
