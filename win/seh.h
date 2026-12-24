// Exception handling (x64 SEH): reads .pdata/.xdata and unwinds the stack. throw/catch of C++ works on top of it
struct ctx { u64 home[6]; u32 flags,mxcsr; u16 cs,ds,es,fs,gs,ss; u32 efl; u64 dr[6]; u64 r[16]; u64 rip; u8 fx[512]; u8 vec[26*16+48]; } __attribute__((aligned(16)));  // r: rax rcx rdx rbx rsp rbp rsi rdi r8-r15
_Static_assert(__builtin_offsetof(struct ctx,r)==0x78&&__builtin_offsetof(struct ctx,rip)==0xf8&&__builtin_offsetof(struct ctx,fx)==0x100&&sizeof(struct ctx)==1232,"CONTEXT");
#define XMM(c,i) ((c)->fx+160+(i)*16)
struct rec { u32 code,flags; struct rec*next; u64 addr; u32 n,pad; u64 info[15]; };
struct rf { u32 b,e,u; }; struct disp { u64 pc,base; struct rf*fe; u64 frame,target; struct ctx*c; void*lh; void*hd; void*hist; u32 scope,fill; };
typedef int(*handler_t)(struct rec*,u64,struct ctx*,struct disp*);
__asm__(".globl capctx\ncapctx:\n mov %rax,0x78(%rcx)\n mov %rcx,0x80(%rcx)\n mov %rdx,0x88(%rcx)\n mov %rbx,0x90(%rcx)\n lea 8(%rsp),%rax\n mov %rax,0x98(%rcx)\n mov %rbp,0xa0(%rcx)\n mov %rsi,0xa8(%rcx)\n mov %rdi,0xb0(%rcx)\n mov %r8,0xb8(%rcx)\n mov %r9,0xc0(%rcx)\n mov %r10,0xc8(%rcx)\n mov %r11,0xd0(%rcx)\n mov %r12,0xd8(%rcx)\n mov %r13,0xe0(%rcx)\n mov %r14,0xe8(%rcx)\n mov %r15,0xf0(%rcx)\n mov (%rsp),%rax\n mov %rax,0xf8(%rcx)\n fxsave 0x100(%rcx)\n movl $0x10000f,0x30(%rcx)\n pushfq\n pop %rax\n mov %eax,0x44(%rcx)\n mov 0x78(%rcx),%rax\n ret\n"
".globl setctx\nsetctx:\n fxrstor 0x100(%rcx)\n mov 0x98(%rcx),%rsp\n pushq 0xf8(%rcx)\n pushq 0x80(%rcx)\n mov 0x78(%rcx),%rax\n mov 0x88(%rcx),%rdx\n mov 0x90(%rcx),%rbx\n mov 0xa0(%rcx),%rbp\n mov 0xa8(%rcx),%rsi\n mov 0xb0(%rcx),%rdi\n mov 0xb8(%rcx),%r8\n mov 0xc0(%rcx),%r9\n mov 0xc8(%rcx),%r10\n mov 0xd0(%rcx),%r11\n mov 0xd8(%rcx),%r12\n mov 0xe0(%rcx),%r13\n mov 0xe8(%rcx),%r14\n mov 0xf0(%rcx),%r15\n pop %rcx\n ret\n");
// Entry that records the state of the caller and passes it to the C part
__asm__(".globl raisex\nraisex:\n sub $1288,%rsp\n mov %rcx,1296(%rsp)\n lea 48(%rsp),%rcx\n call capctx\n lea 1296(%rsp),%rax\n mov %rax,48+0x98(%rsp)\n mov 1288(%rsp),%rax\n mov %rax,48+0xf8(%rsp)\n mov %rcx,32(%rsp)\n mov 1296(%rsp),%rcx\n call raise2\n add $1288,%rsp\n ret\n"
".globl unwindx\nunwindx:\n push %rcx\n mov 0x30(%rsp),%rcx\n call capctx\n lea 16(%rsp),%rax\n mov %rax,0x98(%rcx)\n mov 8(%rsp),%rax\n mov %rax,0xf8(%rcx)\n pop %rcx\n jmp unwind2\n"); void raisex(void); void unwindx(u64,u64,struct rec*,u64,struct ctx*,void*) __attribute__((noreturn));
void capctx(struct ctx*); void setctx(struct ctx*) __attribute__((noreturn));
static struct rf*w_RtlLookupFunctionEntry(u64 pc,u64*base,void*h){ for(struct mod*m=mods;m;m=m->next) if(pc>=(u64)m->b&&pc<(u64)m->b+m->size){ *base=(u64)m->b; struct rf*f=(struct rf*)(m->b+m->dd[6]); int lo_=0,hi=m->dd[7]/12; u32 r=pc-(u64)m->b; while(lo_<hi){ int k=(lo_+hi)/2; if(r<f[k].b) hi=k; else if(r>=f[k].e) lo_=k+1; else return &f[k]; } return NULL; } return NULL; }
static void*w_RtlVirtualUnwind(u32 type,u64 base,u64 pc,struct rf*fe,struct ctx*c,void**hd,u64*frame,void*kn){
  u8*u=(u8*)base+fe->u; u32 off=pc-base-fe->b; void*ret=NULL; u64*r=c->r; int first=1; *frame=r[4]; if(u[3]&15){ if(off>=u[1]) *frame=r[u[3]&15]-(u[3]>>4)*16; }
  for(;;){ int n=u[2],mach=0; u16*w=(u16*)(u+4); u64 fb=(u[3]&15)?r[u[3]&15]-(u[3]>>4)*16:r[4]; int inprol=first&&off<u[1];
    for(int i=0;i<n;){ int co=w[i]&255,op=w[i]>>8&15,x=w[i]>>12,use=!inprol||co<=(int)off,k=1; u32 a; switch(op){
      case 0: if(use){ r[x]=*(u64*)r[4]; r[4]+=8; } break; case 1: if(x){ a=w[i+1]|w[i+2]<<16; k=3; } else { a=w[i+1]*8; k=2; } if(use) r[4]+=a; break; case 2: if(use) r[4]+=x*8+8; break; case 3: if(use) r[4]=fb; break;
      case 4: k=2; if(use) r[x]=*(u64*)(fb+w[i+1]*8); break; case 5: k=3; if(use) r[x]=*(u64*)(fb+(w[i+1]|w[i+2]<<16)); break; case 8: k=2; if(use) memcpy(XMM(c,x),(void*)(fb+w[i+1]*16),16); break; case 9: k=3; if(use) memcpy(XMM(c,x),(void*)(fb+(w[i+1]|w[i+2]<<16)),16); break; case 10: if(use){ u64 s=r[4]+(x?8:0); c->rip=*(u64*)s; r[4]=*(u64*)(s+24); mach=1; } break; } i+=k; }
    int fl=u[0]>>3; if(fl&4){ fe=(struct rf*)(u+4+((n+1)&~1)*2); u=(u8*)base+fe->u; first=0; continue; }
    if((fl&type&3)&&!inprol){ u32*h=(u32*)(u+4+((n+1)&~1)*2); ret=(void*)(base+h[0]); *hd=h+1; } if(!mach){ c->rip=*(u64*)r[4]; r[4]+=8; } return ret; } }
static void step(struct ctx*c,struct disp*d,u32 type){ memset(d,0,sizeof*d); d->pc=c->rip; d->c=c; d->fe=w_RtlLookupFunctionEntry(c->rip,&d->base,NULL); if(d->fe) d->lh=w_RtlVirtualUnwind(type,d->base,c->rip,d->fe,c,&d->hd,&d->frame,NULL); else { d->frame=c->r[4]; c->rip=*(u64*)c->r[4]; c->r[4]+=8; } }
static int onstack(u64 p){ struct teb*t=T(); return p>=t->slimit&&p<t->sbase-8; }
// T()->cur: list of exceptions being handled (innermost first). If a handler starts another exception or unwind, frames of winrun itself
// (without unwind information) are in between. When we reach them, jump to where the outer exception happened and go on.
struct lk { struct ctx*c; struct lk*prev; };
void unwind2(u64 frame,u64 ip,struct rec*r,u64 val,struct ctx*c,void*hist){
  struct rec lr; if(!r){ memset(&lr,0,sizeof lr); lr.code=0xc0000027; r=&lr; } struct ctx o,cp; struct teb*tb=T(); struct lk*br=tb->cur; if(br){ *c=*br->c; br=br->prev; } r->flags|=2|(frame?0:4);
  while(onstack(c->r[4])&&c->rip){
    struct disp d; o=*c; cp=*c; step(&o,&d,2); if(!d.base){ if(!br) break; *c=*br->c; br=br->prev; continue; } if(frame&&d.frame>frame) break;
    int tg=d.frame==frame; if(tg) r->flags|=0x20;
    if(d.lh){ struct lk L={&cp,br}; d.target=ip; d.c=c; c->r[0]=val; tb->cur=&L; ((handler_t)d.lh)(r,d.frame,c,&d); }
    r->flags&=~0x20; if(tg) break; *c=o; }
  while(br&&(u64)br<c->r[4]) br=br->prev; tb->cur=br; c->r[0]=val; if(ip) c->rip=ip; setctx(c); }
static void w_RtlUnwind(u64 f,u64 ip,struct rec*r,u64 v){ struct ctx c; unwindx(f,ip,r,v,&c,NULL); }
static int dispatch(struct rec*r,struct ctx*c0){
  struct ctx c=*c0; struct teb*tb=T(); struct lk*old=tb->cur,*br=old,L={c0,old}; int ok=0;
  while(!ok&&onstack(c.r[4])&&c.rip){ struct disp d; step(&c,&d,1); if(!d.base){ if(!br) break; c=*br->c; br=br->prev; continue; }
    if(d.lh){ struct ctx t=*c0; d.c=&t; tb->cur=&L; ok=((handler_t)d.lh)(r,d.frame,&t,&d)==0&&!(r->flags&1); } }
  tb->cur=old; return ok; }
void raise2(u32 code,u32 fl,u32 n,u64*a,struct ctx*cx){ struct rec r; memset(&r,0,sizeof r); r.code=code; r.flags=fl&1; r.addr=cx->rip; r.n=MIN(n,15); if(a) memcpy(r.info,a,r.n*8); if(code==0x406d1388) return; if(!dispatch(&r,cx)){ w_fflush(NULL); eprintf("winrun: unhandled exception 0x%08x\n",code); w__exit(3); } }
static int w___C_specific_handler(struct rec*r,u64 frame,struct ctx*c,struct disp*d){ u32*t=d->hd; u32 n=t[0],pc=d->pc-d->base; u32(*s)[4]=(void*)(t+1); struct { struct rec*r; struct ctx*c; } ep={r,c};
  if(r->flags&6){ u32 tp=d->target-d->base; for(u32 i=d->scope;i<n;i++) if(pc>=s[i][0]&&pc<s[i][1]){ if((r->flags&0x20)&&s[i][3]&&s[i][3]==tp) return 1; if(!s[i][3]){ d->scope=i+1; ((void(*)(int,u64))(d->base+s[i][2]))(1,frame); } } }
  else for(u32 i=0;i<n;i++) if(pc>=s[i][0]&&pc<s[i][1]&&s[i][3]){ int k=s[i][2]==1?1:((int(*)(void*,u64))(d->base+s[i][2]))(&ep,frame); if(k<0) return 0; if(k>0) unwindx(frame,d->base+s[i][3],r,r->code,d->c,NULL); } return 1; }
// Turns CPU exceptions (signals) into Windows exceptions
static void sig(int s,u8*si,u64*uc){ __asm__("":::"memory"); u64*g=uc+5; struct ctx c; memset(&c,0,sizeof c); static const u8 m[16]={13,14,12,11,15,10,9,8,0,1,2,3,4,5,6,7}; for(int i=0;i<16;i++) c.r[i]=g[m[i]]; c.rip=g[16]; c.efl=g[17]; c.flags=0x10000f; if(g[23]) memcpy(c.fx,(void*)g[23],512); struct rec r; memset(&r,0,sizeof r); r.code=s==11||s==7?0xc0000005:s==8?0xc0000094:s==4?0xc000001d:0x80000003; r.addr=c.rip; if(s==11){ r.n=2; r.info[0]=g[19]>>1&1; r.info[1]=*(u64*)(si+16); }
  u64 z=0; SC(14,2,&z,0,8); if(dispatch(&r,&c)) setctx(&c); w_fflush(NULL); eprintf("winrun: %s crashed: exception 0x%08x at 0x%llx (address 0x%llx)\n",exe->name,r.code,r.addr,r.info[1]); w__exit(3); }
__asm__(".globl sigtramp\nsigtramp:\n mov %rdi,%rcx\n mov %rdx,%r8\n mov %rsi,%rdx\n and $-16,%rsp\n sub $32,%rsp\n call *sigfn(%rip)\n"); void sigtramp(void); void*sigfn; void sigrest(void);
static void seh_init(void){ sigfn=sig; static const int l[]={11,8,4,7}; for(int i=0;i<4;i++){ u64 a[4]={(u64)sigtramp,0x44000004,(u64)sigrest,0}; SC(13,l[i],a,0,8); } }
#define SEH_EXPORTS A(RtlCaptureContext,capctx),A(RtlRestoreContext,setctx),X(RtlLookupFunctionEntry),X(RtlVirtualUnwind),A(RtlUnwindEx,unwindx),X(RtlUnwind),A(RaiseException,raisex),X(__C_specific_handler),
