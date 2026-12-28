// SATA disks (AHCI) and NVMe disks. They are the units from 4 on, after the four places of the IDE cables (kernel/dev.c).
// Like for IDE, one request at a time, and wait until it is done. Sectors are always 512 bytes; disks with other sizes are left alone
#include "k.h"
u32 ahci_pcis[4],nvme_pcis[8]; int ahci_n,nvme_n;
struct sd { int nvme; volatile u32*r; u8*m; u32 secs; int n; char model[41],where[24]; struct nv*c; };   // r: registers of the port / controller  m: memory shared with it  n: port / namespace
static struct sd sd[12]; int sd_n; static int found;
#define FENCE() __asm__ volatile("mfence":::"memory")
#define UNTIL(c,ms) ({ int ok_=0; for(u64 e_=now_ns()+(ms)*1000000ULL;;){ if(c){ ok_=1; break; } if(now_ns()>e_){ ok_=!!(c); break; } __asm__ volatile("pause"); } ok_; })
static void name(char*d,const u8*s,int n,int swap){ int k=0; for(int i=0;i<n;i++){ u8 c=s[swap?i^1:i]; if(c>32&&c<127) d[k++]=c; else if(k&&d[k-1]!=' ') d[k++]=' '; } while(k&&d[k-1]==' ') k--; d[k]=0; }

// ---- AHCI ----
// Registers of a port, in steps of 4 bytes
enum { CLB=0, CLBU, FB, FBU, IS, IE, CMD, TFD=8, SIG, SSTS, SCTL, SERR, SACT, CI };
static void ah_stop(volatile u32*p){ p[CMD]&=~1u; UNTIL(!(p[CMD]&1u<<15),500); p[CMD]&=~16u; UNTIL(!(p[CMD]&1u<<14),500); }
static int ah_start(volatile u32*p,u64 m){
  ah_stop(p); p[CLB]=m; p[CLBU]=m>>32; p[FB]=m+1024; p[FBU]=0; p[SERR]=~0u; p[IE]=0; p[IS]=~0u; p[CMD]|=16; if(!UNTIL(!(p[TFD]&0x88),5000)) return -EIO; p[CMD]|=1; return 0; }
static void ah_fix(struct sd*s){   // After an error: start over, and reset the link if the disk still does not answer
  volatile u32*p=s->r; ah_stop(p); if(p[TFD]&0x88){ p[SCTL]=(p[SCTL]&~15u)|1; UNTIL(0,2); p[SCTL]&=~15u; UNTIL((p[SSTS]&15)==3,1000); } ah_start(p,V2P(s->m)); }
static int ah_go(struct sd*s,int cmd,u64 lba,u32 n,u64 pa,u32 bytes,int wr){
  volatile u32*p=s->r; u32*h=(u32*)s->m,*t=(u32*)(s->m+2048); u8*f=(u8*)t; memset(f,0,144);
  h[0]=5|(wr?64:0)|(bytes?1<<16:0); h[1]=0; h[2]=V2P(t); h[3]=0; f[0]=0x27; f[1]=0x80; f[2]=cmd; f[4]=lba; f[5]=lba>>8; f[6]=lba>>16; f[7]=0x40; f[8]=lba>>24; f[9]=lba>>32; f[10]=lba>>40; f[12]=n; f[13]=n>>8;
  if(bytes){ t[32]=pa; t[33]=pa>>32; t[35]=bytes-1; } if(!UNTIL(!(p[TFD]&0x88),5000)){ ah_fix(s); return -EIO; } p[IS]=~0u; FENCE(); p[CI]=1; return 0; }
static int ah_done(struct sd*s){ volatile u32*p=s->r; return !(p[CI]&1)||(p[IS]&0x78000000); }
static int ah_end(struct sd*s){ volatile u32*p=s->r;
  if(UNTIL(ah_done(s),30000)&&!(p[IS]&0x78000000)&&!(p[TFD]&1)) return 0;
  ah_fix(s); return -EIO; }
static int ah_cmd(struct sd*s,int cmd,u64 lba,u32 n,u64 pa,u32 bytes,int wr){ int e=ah_go(s,cmd,lba,n,pa,bytes,wr); return e?e:ah_end(s); }
static void ahci(u32 d,int k){
  u64 a=pci_bar(d,5); volatile u32*h; pci_w(d,4,(pci_r(d,4)&0xffff)|0x406); if(!a||!(h=pci_map(a,4352))) return; h[1]|=1u<<31;
  if(h[9]&1){ h[10]|=2; UNTIL(!(h[10]&1),2000); }                          // Take over from the BIOS
  h[1]&=~2u; u32 pi=h[3]; int up=0; for(int i=0;i<32;i++) if(pi>>i&1){ volatile u32*p=h+64+i*32; if((p[SSTS]&15)==3) up++; else p[CMD]|=6; } if(!up) UNTIL(0,100);
  for(int i=0;i<32&&sd_n<12;i++) if(pi>>i&1){
    volatile u32*p=h+64+i*32; if((p[SSTS]&15)==1) UNTIL((p[SSTS]&15)==3,1000); if((p[SSTS]&15)!=3) continue; struct sd*s=&sd[sd_n]; memset(s,0,sizeof*s); u64 m=alloc_page(); if(!m) return; s->m=P2V(m); s->r=p; s->n=i;
    if(ah_start(p,m)||(p[SIG]!=0x101&&p[SIG]!=~0u)){ ah_stop(p); free_pages(m); continue; }   // Not a disk (a CD drive)
    u16*b=kmalloc(512); if(!b) return; if(ah_cmd(s,0xec,0,0,V2P(b),512,0)){ kfree(b); ah_stop(p); free_pages(m); continue; }
    u64 n=b[83]&1<<10?*(u64*)(b+100):b[60]|(u32)b[61]<<16; int big=(b[106]&0xd000)==0x5000; s->secs=MIN(n,0xffffffffULL); name(s->model,(u8*)(b+27),40,1); if(k) ksnprintf(s->where,24,"SATA %d port %d",k+1,i+1); else ksnprintf(s->where,24,"SATA port %d",i+1); int lba48=b[83]>>10&1; kfree(b);
    if(big||!lba48||!n){ kprintf("disk: %s (%s) cannot be used: %s\n",s->where,s->model,big?"its sectors are not 512 bytes":"it is too old"); ah_stop(p); free_pages(m); continue; } sd_n++; } }

// ---- NVMe ----
struct nv { volatile u32*r; u32 step,ms; int max,wc; u16 q; struct { volatile u32*sq,*cq; u16 tail,head; int phase; } Q[2]; u64*list; };   // step: distance of the doorbells  max: sectors in one request  Q: 0 admin, 1 reading and writing
static void nv_go(struct nv*c,int q,const u32*x){
  volatile u32*s=c->Q[q].sq+c->Q[q].tail*16; for(int i=0;i<16;i++) s[i]=x[i]; c->Q[q].tail=(c->Q[q].tail+1)%c->q; FENCE(); c->r[1024+2*q*c->step]=c->Q[q].tail; }
static int nv_done(struct nv*c,int q){ volatile u32*e=c->Q[q].cq+c->Q[q].head*4; return (int)(e[3]>>16&1)==c->Q[q].phase||c->r[7]&2; }
static int nv_end(struct nv*c,int q,u32 ms){
  volatile u32*e=c->Q[q].cq+c->Q[q].head*4; if(!UNTIL(nv_done(c,q),ms)||(int)(e[3]>>16&1)!=c->Q[q].phase) return -EIO; int st=e[3]>>17&0x7ff; c->Q[q].head=(c->Q[q].head+1)%c->q; if(!c->Q[q].head) c->Q[q].phase^=1; c->r[1024+(2*q+1)*c->step]=c->Q[q].head; return st?-EIO:0; }
static int nv_cmd(struct nv*c,int q,const u32*x,u32 ms){ nv_go(c,q,x); return nv_end(c,q,ms); }
static int nv_on(struct nv*c){   // Turn it off and on again: also after an error, when it is not known what it is doing
  volatile u32*r=c->r; r[5]&=~1u; if(!UNTIL(!(r[7]&1),c->ms)) return -EIO; for(int q=0;q<2;q++){ c->Q[q].tail=c->Q[q].head=0; c->Q[q].phase=1; memset((void*)c->Q[q].cq,0,4096); }
  r[9]=(c->q-1)<<16|(c->q-1); u64 a=V2P(c->Q[0].sq),b=V2P(c->Q[0].cq); r[10]=a; r[11]=a>>32; r[12]=b; r[13]=b>>32; r[3]=~0u; r[5]=0x460001; if(!UNTIL(r[7]&3,c->ms)||(r[7]&2)) return -EIO;
  u32 x[16]={5}; x[6]=V2P(c->Q[1].cq); x[10]=1|(c->q-1)<<16; x[11]=1; int e=nv_cmd(c,0,x,c->ms); if(e) return e; u32 y[16]={1}; y[6]=V2P(c->Q[1].sq); y[10]=1|(c->q-1)<<16; y[11]=1|1<<16; return nv_cmd(c,0,y,c->ms); }
static void nvme(u32 d,int k){
  u64 a=pci_bar(d,0),m; volatile u32*r; pci_w(d,4,(pci_r(d,4)&0xffff)|0x406); if(!a||!(r=pci_map(a,16384))||!(m=alloc_pages(3))) return; struct nv*c=kmalloc(sizeof*c); if(!c) return;
  u32 lo=r[0],hi=r[1]; c->r=r; c->step=1u<<(hi&15); c->ms=MAX((lo>>24)*500,1000); c->q=MIN((lo&0xffff)+1,16); u8*v=P2V(m); c->Q[0].sq=(void*)v; c->Q[0].cq=(void*)(v+4096); c->Q[1].sq=(void*)(v+8192); c->Q[1].cq=(void*)(v+12288); c->list=(void*)(v+16384); u8*id=v+20480;
  if((hi>>16&15)||nv_on(c)) goto bad; u32 x[16]={6}; x[6]=V2P(id); x[10]=1; if(nv_cmd(c,0,x,5000)) goto bad; int t=id[77]; c->max=t&&t<5?8<<t:128; c->wc=id[525]&1; u32 nn=*(u32*)(id+516); char model[41]; name(model,id+24,40,0);
  for(u32 i=1;i<=MIN(nn,4)&&sd_n<12;i++){
    memset(id,0,4096); x[1]=i; x[10]=0; if(nv_cmd(c,0,x,5000)) continue; u64 n=*(u64*)id; if(!n) continue; u32 f=((u32*)(id+128))[id[26]&15]; struct sd*s=&sd[sd_n]; memset(s,0,sizeof*s); s->nvme=1; s->r=r; s->c=c; s->n=i; s->secs=MIN(n,0xffffffffULL); strcpy(s->model,model); if(nn>1&&i>1) ksnprintf(s->where,24,"NVMe %d part %d",k+1,i); else ksnprintf(s->where,24,"NVMe %d",k+1);
    if((f>>16&255)!=9||(f&0xffff)){ kprintf("disk: %s (%s) cannot be used: its sectors are not 512 bytes\n",s->where,s->model); continue; } sd_n++; } return;
bad: kprintf("disk: the NVMe disk %d does not answer\n",k+1); r[5]&=~1u; UNTIL(!(r[7]&1),c->ms); pg(m)->order=3; free_pages(m); kfree(c); }
static int nv_rw(struct sd*s,u32 lba,u64 pa,u32 n,int wr){
  struct nv*c=s->c; u32 x[16]={wr?1:2}; x[1]=s->n; x[6]=pa; x[7]=pa>>32; u64 end=pa+n*512ULL,p=PGDN(pa)+PGSZ; if(end>p){ if(end-p<=PGSZ) x[8]=p,x[9]=p>>32; else { int i=0; for(;p<end;p+=PGSZ) c->list[i++]=p; x[8]=V2P(c->list); } } x[10]=lba; x[12]=n-1; return nv_cmd(c,1,x,30000); }

// ---- Both ----
int sd_flush_go(int u){ if(u>=sd_n) return -ENXIO; struct sd*s=&sd[u]; if(!s->nvme) return ah_go(s,0xea,0,0,0,0,0); if(s->c->wc){ u32 x[16]={0}; x[1]=s->n; nv_go(s->c,1,x); } return 0; }
int sd_flush_done(int u){ struct sd*s=&sd[u]; return !s->nvme?ah_done(s):!s->c->wc||nv_done(s->c,1); }
int sd_flush_end(int u){ struct sd*s=&sd[u]; return !s->nvme?ah_end(s):s->c->wc?nv_end(s->c,1,30000):0; }
static int flush1(struct sd*s){ int u=s-sd,e=sd_flush_go(u); return e?e:sd_flush_end(u); }
int sd_rw(int u,u32 lba,void*buf,u32 n,int wr){
  if(u>=sd_n) return -ENXIO; struct sd*s=&sd[u]; u8*b=buf; static u8*bounce; if(lba>=s->secs||n>s->secs-lba) return -EIO; if(!bounce&&!(bounce=kmalloc(4096))) return -ENOMEM;
  while(n){ int odd=((u64)b&3)||(u64)b<PHYS||(u64)b>=KBASE; u32 k=MIN(n,odd?8:s->nvme?(u32)s->c->max:128); u8*t=odd?bounce:b; if(odd&&wr) memcpy(t,b,k*512); int e=-EIO; for(int i=0;i<2&&e;i++){ e=s->nvme?nv_rw(s,lba,V2P(t),k,wr):ah_cmd(s,wr?0x35:0x25,lba,k,V2P(t),k*512,wr); if(e&&s->nvme) nv_on(s->c); } if(e) return e; if(odd&&!wr) memcpy(b,t,k*512); lba+=k; b+=k*512; n-=k; }
  return wr==1?flush1(s):0; }
const char*sd_kind(int u){ return u<sd_n&&sd[u].nvme?"NVMe":"SATA"; }
u32 sd_size(int u){ return u<sd_n?sd[u].secs:0; }
void sd_name(int u,char*w,int wn,char*m,int mn){ if(u>=sd_n) return; ksnprintf(w,wn,"%s",sd[u].where); ksnprintf(m,mn,"%s",sd[u].model); }
void sd_scan(void){ if(found) return; found=1; for(int i=0;i<ahci_n;i++) ahci(ahci_pcis[i],i); for(int i=0;i<nvme_n;i++) nvme(nvme_pcis[i],i); }
void sd_stop(void){ disk_flush_end(); for(int i=0;i<sd_n;i++){ struct sd*s=&sd[i]; flush1(s); if(s->nvme&&s->n==1){ s->r[5]=(s->r[5]&~0xc000u)|0x4000; UNTIL((s->r[7]>>2&3)==2,2000); } } }   // Before the power goes off: tell NVMe disks to finish
