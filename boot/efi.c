// Boot loader for UEFI: EFI/BOOT/BOOTX64.EFI on the small partition before the first system, and on the CD.
// Does the same as stage2.S: chooses the slot with the boot record, loads the kernel and the system files, and hands over the same table (struct bootinfo) at the same place.
// Afterwards nothing of the firmware is used any more.
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef unsigned long long u64; typedef u64 st; typedef void*H;
struct guid { u32 a; u16 b,c; u8 d[8]; };
struct dp { u8 type,sub,l,h; };
struct media { u32 id; u8 removable,present,logical,readonly,wcache; u32 bs,align; u64 last; };
struct bio { u64 rev; struct media*m; void*reset; st(*read)(struct bio*,u32 id,u64 lba,u64 n,void*); st(*write)(struct bio*,u32 id,u64 lba,u64 n,const void*); st(*flush)(struct bio*); };
struct out { void*reset; st(*put)(struct out*,const u16*); void*x[4]; st(*clear)(struct out*); };
struct in { void*reset; st(*key)(struct in*,u16*); };
struct gi { u32 ver,w,h,fmt,mask[4],line; };
struct gop { st(*query)(struct gop*,u32,u64*,struct gi**); st(*set)(struct gop*,u32); void*blt; struct { u32 max,mode; struct gi*i; u64 isz,fb,fbsz; }*m; };
struct md { u32 type,pad; u64 pa,va,n,attr; };
struct li { u32 rev; H parent; void*sys; H dev; };
struct bs { u8 h[24]; void*tpl[2]; st(*alloc)(int how,int type,u64 n,u64*pa); st(*free)(u64,u64); st(*map)(u64*sz,void*,u64*key,u64*dsz,u32*ver); void*p1[11]; st(*proto)(H,const struct guid*,void*); void*p2[9]; st(*exit)(H,u64 key); void*p3[2]; st(*watchdog)(u64,u64,u64,void*); void*p4[6]; st(*handles)(int how,const struct guid*,void*,u64*n,H**); st(*locate)(const struct guid*,void*,void*); };
struct sys { u8 h[24]; u16*vendor; u32 rev; H hin; struct in*in; H hout; struct out*out; H herr; struct out*err; void*rt; struct bs*bs; u64 ncfg; struct { struct guid g; void*p; }*cfg; };
_Static_assert(__builtin_offsetof(struct bs,proto)==152&&__builtin_offsetof(struct bs,exit)==232&&__builtin_offsetof(struct bs,watchdog)==256&&__builtin_offsetof(struct bs,handles)==312&&__builtin_offsetof(struct bs,locate)==320,"boot services");
_Static_assert(__builtin_offsetof(struct sys,bs)==96&&sizeof(struct md)==40&&__builtin_offsetof(struct media,bs)==12&&__builtin_offsetof(struct media,last)==24,"tables");
static const struct guid LI={0x5b1b31a1,0x9562,0x11d2,{0x8e,0x3f,0,0xa0,0xc9,0x69,0x72,0x3b}},DP={0x09576e91,0x6d3f,0x11d2,{0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}},BIO={0x964e5b21,0x6459,0x11d2,{0x8e,0x39,0,0xa0,0xc9,0x69,0x72,0x3b}},GOP={0x9042a9de,0x23dc,0x4a38,{0x96,0xfb,0x7a,0xde,0xd0,0x80,0x51,0x6a}},ACPI2={0x8868e871,0xe4f1,0x11d3,{0xbc,0x22,0,0x80,0xc7,0x3c,0x88,0x81}},ACPI1={0xeb9d2d30,0x2d88,0x11d3,{0x9a,0x16,0,0x90,0x27,0x3f,0xc1,0x4d}};
struct uhdr { char magic[8]; u32 build,proto,ksecs,isecs,ibytes,sum; u8 sha[32]; char ver[16]; u8 rest[432]; };       // kernel/k.h
struct ctl { u32 magic,gen,active,trying,tries,sum; };                                                                // kernel/update.c
struct place { u32 slot[2],slot_secs,z0,z1,data_lba,data_secs; };                                                     // the start of stage2, filled in by build.py
struct info { u32 ne820,initrd,initrd_size,data_lba,data_secs,slot,flags,slot_lba[2],slot_secs,mark,pad; u64 t[5]; u8 gap[40]; u32 efi,fmt; u64 fb; u32 w,h,line,z; u64 rsdp; };   // kernel/k.h
_Static_assert(__builtin_offsetof(struct info,t)==48&&__builtin_offsetof(struct info,efi)==128,"info");
struct e820 { u64 base,len; u32 type,ext; };
enum { TRIAL=1, ONCE=2, FELL=4, LIVE=8, ESC=16, EFI=32 };
void*memset(void*d,int c,u64 n){ void*r=d; __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return r; }
void*memcpy(void*d,const void*s,u64 n){ void*r=d; __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }
static int same(const void*a,const void*b,u64 n){ const u8*x=a,*y=b; while(n--) if(*x++!=*y++) return 0; return 1; }
static u64 tsc(void){ u32 a,d; __asm__ volatile("rdtsc":"=a"(a),"=d"(d)); return a|(u64)d<<32; }
static struct sys*S; static struct bs*B; static struct bio*D; static u8*tmp; static H me;
enum { TMP=128 };                                                                                                      // sectors in tmp
static void say(const char*s){ u16 b[2]={0,0}; for(;*s;s++){ if(*s=='\n'){ b[0]='\r'; S->out->put(S->out,b); } b[0]=(u8)*s; S->out->put(S->out,b); } }
static void die(const char*why){ say("\nLamella cannot start: "); say(why); say("\nHelp: github.com/arrow-program/lamella/blob/main/BOOT.md\n\nPress a key to go back.\n"); u16 k[2]; while(!S->in->key(S->in,k)); while(S->in->key(S->in,k)); }
static u64 pages(u64 bytes,int code){ u64 a=0xffffffff; return B->alloc(1,code?1:2,(bytes+4095)>>12,&a)?0:a; }
// n sectors of 512 bytes. The disk may have larger ones (a CD has 2048)
static int rd(u32 lba,void*to,u32 n){
  u32 q=D->m->bs/512; u8*o=to; while(n){ u32 k=n>TMP?TMP:n,o0=lba%q; if(k>TMP-o0) k=TMP-o0; if(D->read(D,D->m->id,lba/q,((o0+k+q-1)/q)*(u64)D->m->bs,tmp)) return 1; memcpy(o,tmp+o0*512,k*512); o+=k*512; lba+=k; n-=k; } return 0; }
static u32 csum(const struct ctl*c){ return ~(c->magic+c->gen+c->active+c->trying+c->tries); }
static int is_sys(const struct uhdr*h){ return same(h->magic,"LAMUPD1",8)&&h->proto==1; }
static u8 head[64*512]; static struct place P; static struct uhdr hdr;
static int ours(struct bio*b){   // Is Lamella on this disk
  if(!b->m->present||b->m->logical||b->m->bs<512||b->m->bs>4096) return 0; D=b; if(rd(0,head,64)) return 0; memcpy(&P,head+516,sizeof P); return P.slot[0]>=64&&((!rd(P.slot[0],&hdr,1)&&is_sys(&hdr))||(P.slot[1]!=P.slot[0]&&!rd(P.slot[1],&hdr,1)&&is_sys(&hdr))); }
static struct dp*path(H h){ struct dp*p=0; return B->proto(h,&DP,&p)?0:p; }
static u64 plen(struct dp*p){ u64 n=0; while(p&&p->type!=0x7f&&(p->l|p->h<<8)>=4){ u32 l=p->l|p->h<<8; n+=l; p=(void*)((u8*)p+l); } return n; }
static int find(void){   // The disk or CD this program came from. If it was started from somewhere else, any with Lamella on it
  struct li*l=0; H*h; u64 n; if(B->proto(me,&LI,&l)||B->handles(2,&BIO,0,&n,&h)) return 0; struct dp*mine=path(l->dev);
  for(int pass=0;pass<2;pass++) for(u64 i=0;i<n;i++){ struct bio*b; if(B->proto(h[i],&BIO,&b)) continue; struct dp*p=path(h[i]); u64 k=plen(p); int up=mine&&p&&k&&k<=plen(mine)&&same(mine,p,k); if(up==!pass&&ours(b)) return 1; } return 0; }
static void screen(struct info*I){
  struct gop*g; if(B->locate(&GOP,0,&g)) return; int best=-1; u64 area=0; struct gi*i=g->m->i;
  if(i->w>2560||i->h>1600||i->fmt>1||i->w<640||i->h<480){ for(u32 k=0;k<g->m->max;k++){ u64 z; if(g->query(g,k,&z,&i)) continue; if(i->fmt<2&&i->w<=2560&&i->h<=1600&&i->w>=640&&i->h>=400&&(u64)i->w*i->h>area) area=(u64)i->w*i->h,best=k; } if(best>=0) g->set(g,best); }
  i=g->m->i; if(i->fmt>1||!g->m->fb) return; I->fb=g->m->fb; I->w=i->w; I->h=i->h; I->line=i->line; I->fmt=i->fmt; }
static int ram(u32 t){ return t==7||(t>=1&&t<=4); }
static u8 mm[65536]; static u64 mkey,mdsz,mlen;
static int getmap(void){ u32 v; mlen=sizeof mm; return B->map(&mlen,mm,&mkey,&mdsz,&v)!=0; }
static int usable(u64 a,u64 b){ while(a<b){ int k=0; for(u64 o=0;o<mlen;o+=mdsz){ struct md*m=(void*)(mm+o); if(ram(m->type)&&a>=m->pa&&a<m->pa+m->n*4096){ a=m->pa+m->n*4096; k=1; break; } } if(!k) return 0; } return 1; }
// The last step. It runs from its own page with its own tables, because the places that are written to may still hold those of the firmware
struct jump { u64 cr3,stack; struct { u16 l; u64 b; } __attribute__((packed)) gdtr; u8 pad[6]; u64 gdt[4]; struct { u64 to,from,n; } c[4]; };
extern const u8 go_[],go_end[];
__asm__(".text\n.balign 16\ngo_:\n cli\n cld\n mov %rcx,%rbx\n mov 8(%rbx),%rsp\n lgdt 16(%rbx)\n lea 64(%rbx),%rdx\n mov $4,%r8d\n1: mov (%rdx),%rdi\n mov 8(%rdx),%rsi\n mov 16(%rdx),%rcx\n rep movsb\n add $24,%rdx\n dec %r8d\n jnz 1b\n"
  " mov $0xc0000080,%ecx\n rdmsr\n or $0x901,%eax\n wrmsr\n mov $0x620,%eax\n mov %rax,%cr4\n mov $0x70000,%eax\n mov %rax,%cr3\n mov $0x80010033,%eax\n mov %rax,%cr0\n mov $0x10,%eax\n mov %eax,%ds\n mov %eax,%es\n mov %eax,%ss\n"
  " movabs $0xffffffff80100000,%rax\n pushq $0x18\n push %rax\n lretq\ngo_end:\n");
_Static_assert(__builtin_offsetof(struct jump,gdt)==32&&__builtin_offsetof(struct jump,c)==64,"jump");
static void tables(u64*t,u64 at){   // Same as in stage2.S: 0-4GB at 0, at 0xffff8000_00000000 and in the top 2GB
  memset(t,0,7*4096); t[0]=t[256]=at+0x1003; t[511]=at+0x2003; for(int i=0;i<4;i++) t[512+i]=at+0x3003+i*4096; t[1024+510]=at+0x3003; for(u64 i=0;i<2048;i++) t[1536+i]=i<<21|0x83; }
st efi_main(H img,struct sys*sys){
  u64 t0=tsc(); S=sys; B=S->bs; me=img; B->watchdog(0,0,0,0); say("Lamella\n"); u64 a; __asm__ volatile("mov %%cr4,%0":"=r"(a)); if(a>>12&1){ die("5-level paging is on. Turn it off in the settings of the firmware."); return 1; }
  if(!(a=pages(TMP*512+4096,0))){ die("not enough memory."); return 1; } tmp=(void*)a; if(!find()){ die("no usable system was found on the disk. Install it again."); return 1; }
  u64 ip=pages(3*4096,0); if(!ip){ die("not enough memory."); return 1; } memset((void*)ip,0,3*4096); struct info*I=(void*)ip; I->t[0]=t0; I->mark=0x4b52414d; I->efi=0x31494645;
  u32 slot=0,flags=EFI; struct ctl*c[2]={(void*)(head+56*512),(void*)(head+57*512)},*b=0; int bi=0; for(int i=0;i<2;i++) if(c[i]->magic==0x424d414c&&c[i]->sum==csum(c[i])&&(!b||c[i]->gen>b->gen)) b=c[i],bi=i;
  u16 k[2]; int other=0; while(!S->in->key(S->in,k)){ if(k[0]==0x17) flags|=ESC; if((k[1]|32)=='o') other=1; }
  if(!P.slot_secs) flags|=LIVE; else if(b){
    slot=b->active&1; if(other) slot^=1,flags|=ONCE; else if(b->trying!=~0u){ flags|=FELL; if(b->tries){   // Write down that there is one try less before trying
      b->tries--; b->gen++; b->sum=csum(b); if(D->m->bs==512&&(memcpy(tmp,head+(56+bi)*512,512),!D->write(D,D->m->id,56+(bi^1),512,tmp))){ D->flush(D); flags=(flags&~FELL)|TRIAL; slot=b->trying&1; } } } }
  u64 kp=0,sp=0,sn=0; u32 top=0; if(getmap()){ die("no memory map."); return 1; } for(u64 o=0;o<mlen;o+=mdsz){ struct md*m=(void*)(mm+o); u64 e=m->pa+m->n*4096; if(ram(m->type)&&m->pa<1ULL<<32&&(e>>12)>top) top=e>>32?1<<20:e>>12; }
  for(int pass=0;;pass++){
    const char*e="the system is damaged. Install it again."; if(rd(P.slot[slot],&hdr,1)) e="the disk cannot be read."; else if(is_sys(&hdr)&&hdr.ksecs<16384&&hdr.isecs<131072){
      u64 kb=hdr.ksecs*512ULL,ib=hdr.isecs*512ULL; int live=flags&LIVE; sn=ib+(live?kb:0)+8192+top*16ULL; kp=pages(kb,0); sp=pages(sn,0); if(!kp||!sp) e="not enough memory.";   // Behind the files the kernel puts its table of pages (kernel/mm.c)
      else { say("Loading version "); say(hdr.ver); say(" ...\n"); I->t[1]=tsc(); if(!rd(P.slot[slot]+1,(void*)kp,hdr.ksecs)){ I->t[2]=tsc(); if(!rd(P.slot[slot]+1+hdr.ksecs,(void*)sp,hdr.isecs)){ if(live) memcpy((void*)(sp+ib),(void*)kp,kb); u32 s=0; I->t[3]=0;
        if(flags&TRIAL){ I->t[3]=tsc(); for(u64 i=0;i<kb/4;i++) s+=((u32*)kp)[i]; for(u64 i=0;i<ib/4;i++) s+=((u32*)sp)[i]; } if(!(flags&TRIAL)||s==hdr.sum) break; } else e="the disk cannot be read."; } else e="the disk cannot be read."; } if(kp) B->free(kp,(kb+4095)>>12); if(sp) B->free(sp,(sn+4095)>>12); }
    if(pass||P.slot[0]==P.slot[1]){ die(e); return 1; } slot^=1; flags=(flags&(ESC|EFI))|(flags&ONCE?0:FELL); }
  screen(I); while(!S->in->key(S->in,k)) if(k[0]==0x17) flags|=ESC;
  I->initrd=sp; I->initrd_size=hdr.ibytes; I->data_lba=P.data_lba; I->data_secs=P.data_secs; I->slot=slot; I->flags=flags; I->slot_lba[0]=P.slot[0]; I->slot_lba[1]=P.slot[1]; I->slot_secs=P.slot_secs; memcpy((u8*)I+512,&hdr,512);
  for(u64 i=0;i<S->ncfg;i++){ if(same(&S->cfg[i].g,&ACPI2,16)) I->rsdp=(u64)S->cfg[i].p; else if(!I->rsdp&&same(&S->cfg[i].g,&ACPI1,16)) I->rsdp=(u64)S->cfg[i].p; }
  u64 jp=pages(19*4096,1); if(!jp){ die("not enough memory."); return 1; } struct jump*J=(void*)jp; memset(J,0,4096); u64*T=(void*)(jp+3*4096),*F=(void*)(jp+10*4096); tables(T,(u64)T); tables(F,0x70000);
  u64 at=(u64)efi_main; if(at>>32){   // This program itself may be above 4GB: the 1GB around it has to be visible while switching to the new tables
    u64*d3=at>>39?(u64*)(jp+17*4096):T+512,*d2=(u64*)(jp+18*4096); if(at>>39){ memset(d3,0,4096); T[at>>39&511]=(u64)d3|3; } d3[at>>30&511]=(u64)d2|3; for(u64 i=0;i<512;i++) d2[i]=(at>>30<<30)|i<<21|0x83; }
  memcpy((void*)(jp+4096),go_,go_end-go_); J->cr3=(u64)T; J->stack=jp+3*4096-64; J->gdtr.l=31; J->gdtr.b=(u64)J->gdt; J->gdt[1]=0x00cf9a000000ffffULL; J->gdt[2]=0x00cf92000000ffffULL; J->gdt[3]=0x00af9a000000ffffULL;
  u64 kb=hdr.ksecs*512ULL; J->c[0].to=0x100000; J->c[0].from=kp; J->c[0].n=kb; J->c[1].to=0x5000; J->c[1].from=ip; J->c[1].n=3*4096; J->c[2].to=0x70000; J->c[2].from=(u64)F; J->c[2].n=7*4096;
  if(getmap()||!usable(0x100000,0x400000)||!usable(0x5000,0x8000)||!usable(0x70000,0x77000)){ die("the firmware keeps memory that Lamella needs (1 to 4 MB)."); return 1; }
  for(int i=0;;i++){ if(getmap()){ die("no memory map."); return 1; } if(!B->exit(img,mkey)) break; if(i>3) return 1; }
  __asm__ volatile("cli"); struct e820*e=(void*)(ip+4096); u32 n=0; for(u64 o=0;o<mlen;o+=mdsz){ struct md*m=(void*)(mm+o); if(!ram(m->type)) continue; if(n&&e[n-1].base+e[n-1].len==m->pa){ e[n-1].len+=m->n*4096; continue; } if(n>=280) break; e[n].base=m->pa; e[n].len=m->n*4096; e[n].type=1; n++; }
  I->ne820=n; I->t[4]=tsc(); __asm__ volatile("mov %0,%%cr0; mov %1,%%cr4; mov %2,%%cr3; mov %3,%%rcx; jmp *%4"::"r"(0x80010033ULL),"r"(0x620ULL),"r"(J->cr3),"r"(J),"r"(jp+4096):"rcx","memory"); __builtin_unreachable(); }
