// Network: ARP / IPv4 / ICMP / UDP / TCP / DHCP and the same sockets as Linux. TCP only connects outward and never accepts.
// Nothing interrupts the kernel, so no locks are needed. Arrivals are handled every 10ms (net_tick), every 1ms while something is going on (net_next), and before waiting to read or write (net_poll)
#include "k.h"
enum { FIN=1, SYN=2, RST=4, PSH=8, ACK=16 }; enum { S_NEW, S_SYN, S_EST, S_DEAD };
#define RSZ 65536u     // TCP receive ring
#define SSZ 32768u
#define USZ 16384u     // UDP / ICMP receive ring
struct sock { struct sock*next; int proto,raw,st,err,closed,wrshut,rdshut; u32 lip,rip; u16 lport,rport; u8*rb,*sb; u32 rr,rw; int rto_rcv,rto_snd; u64 dead;
  u32 sr,sw,una,nxt,max,wnd,cwnd,ssth,mss,finseq; int fin,finack,dup,tries,rto,srtt,var; u64 rat,at; u32 rseq;      // Sending. una is the same place as sr
  char who[16]; u32 rnxt,adv,finat; int hasfin,rfin,ackn,no,sack; struct { u32 a,b; } oo[8]; };                                          // Receiving. oo: ranges that arrived early
static struct sock*socks; static u32 ip,mask,gw,dns; static u8 pkt[1600]; static u16 ipid; static int on;            // on: 0=off 1=DHCP 2=set by hand
static u16 g16(const u8*p){ return p[0]<<8|p[1]; } static u32 g32(const u8*p){ return (u32)g16(p)<<16|g16(p+2); } static void p16(u8*p,u32 v){ p[0]=v>>8; p[1]=v; } static void p32(u8*p,u32 v){ p16(p,v>>16); p16(p+2,v); }
static u32 sum(const u8*p,u32 n,u32 s){ for(;n>1;p+=2,n-=2) s+=g16(p); if(n) s+=p[0]<<8; while(s>>16) s=(s&0xffff)+(s>>16); return s; }
// While packets come and go, look for new ones more often than at every tick. Each wait for an answer would otherwise take up to 10ms longer
u64 net_next; int net_cpu; static u64 busy,seen; static u64 gap(void){ return ncpu>1||lapic_timer()?1000000:2000000; }   // With the old timer each look costs more
static void stir(void){ u64 n=now_ns(); busy=n+100000000; if(!net_next){ net_next=n+gap(); net_cpu=cpu; timer_arm(); } }
static u32 rnd32(void){ u32 v; krand(&v,4); return v; }

// ---- Record of the traffic (the network app reads it) ----  Only the other side, size and direction are kept. Never the contents
int net_addr(u32*a,u8*m){ a[0]=__builtin_bswap32(ip); a[1]=0; for(u32 v=mask;v;v&=v-1) a[1]++; memcpy(m,nic_mac,6); return on&&ip; }   // Address, length of the network part, hardware address. 0: not connected
static struct nlog { u32 ms,ip; u16 lport,rport,len; u8 proto,out,fl,x[3]; } nlog[256]; static u32 nseq; static struct { u32 ip; char host[48]; } names[16]; static int nni;
static void note(int out,u32 peer,int proto,const u8*t,u32 l,u32 tot){ struct nlog*e=&nlog[nseq++%256]; memset(e,0,sizeof*e); e->ms=now_ns()/1000000; e->ip=peer; e->len=tot; e->proto=proto; e->out=out; if((proto==6||proto==17)&&l>=8){ e->lport=g16(t+(out?0:2)); e->rport=g16(t+(out?2:0)); if(proto==6&&l>=14) e->fl=t[13]; } }
i64 net_mon(u64*pos,u64 u,u64 n){ if(!*pos||*pos>(u64)nseq+1) *pos=(u64)nseq+1; if(nseq+1-*pos>256) *pos=nseq+1-256; u64 k=0; while(*pos<=nseq&&k+sizeof(struct nlog)<=n){ if(copy_to_user(u+k,&nlog[(*pos-1)%256],sizeof(struct nlog))) return -EFAULT; k+=sizeof(struct nlog); ++*pos; } return k; }
static void dns_note(const u8*b,u32 n){   // Learn pairs of address and name from the answers to name lookups
  if(n<12||!(b[2]&0x80)||(b[3]&15)||g16(b+4)!=1) return; char h[48]; u32 i=12,k=0; while(i<n&&b[i]){ u32 l=b[i++]; if(l>63||i+l>n) return; if(k&&k<47) h[k++]='.'; for(u32 j=0;j<l;j++,i++) if(k<47){ u8 c=b[i]; h[k++]=(c>='0'&&c<='9')||((c|32)>='a'&&(c|32)<='z')||c=='-'||c=='_'?c:'?'; } } h[k]=0; i+=5;
  for(int a=g16(b+6);a>0&&i<n;a--){ while(i<n&&b[i]&&b[i]<192) i+=b[i]+1; if(i>=n) return; i+=b[i]?2:1; if(i+10>n) return; int ty=g16(b+i); u32 z=g16(b+i+8); i+=10; if(i+z>n) return; if(ty==1&&z==4){ u32 v=g32(b+i); int j=0; while(j<16&&names[j].ip!=v) j++; if(j==16) j=nni++%16; names[j].ip=v; memcpy(names[j].host,h,48); } i+=z; } }

// ---- ARP ----
static struct arp { u32 ip; u8 mac[6]; int st,tries; u64 at; u8*q; u32 ql; } arps[16];   // st: 1=asking 2=known
static const u8 bcast[6]={255,255,255,255,255,255};
static void arp_send(int op,u32 to,const u8*mac){ u8 b[42]={0}; memcpy(b,op==1?bcast:mac,6); memcpy(b+6,nic_mac,6); p16(b+12,0x806); p16(b+14,1); p16(b+16,0x800); b[18]=6; b[19]=4; p16(b+20,op); memcpy(b+22,nic_mac,6); p32(b+28,ip); if(op==2) memcpy(b+32,mac,6); p32(b+38,to); nic_send(b,42); }
static void arp_clear(struct arp*a){ if(a->q) kfree(a->q); memset(a,0,sizeof*a); }
static int link_out(u32 hop,u32 n){   // Send n bytes of pkt to hop
  stir(); if(hop==~0u){ memcpy(pkt,bcast,6); nic_send(pkt,n); return 0; } struct arp*a=NULL,*o=&arps[0]; for(int i=0;i<16;i++){ if(arps[i].st&&arps[i].ip==hop) a=&arps[i]; if(!arps[i].st||(o->st&&arps[i].at<o->at)) o=&arps[i]; }
  if(a&&a->st==2){ memcpy(pkt,a->mac,6); nic_send(pkt,n); return 0; }
  if(!a){ a=o; arp_clear(a); a->ip=hop; a->st=1; a->at=ticks; arp_send(1,hop,NULL); } if(!a->q) a->q=kmalloc(1514); if(a->q){ memcpy(a->q,pkt,n); a->ql=n; } return 0; }
static void arp_in(u8*p,u32 n){
  if(n<42||g16(p+14)!=1||g16(p+16)!=0x800||!ip) return; u32 s=g32(p+28); int op=g16(p+20),me=g32(p+38)==ip; if(!s||s==ip||s==~0u) return;
  for(int i=0;i<16;i++){ struct arp*a=&arps[i]; if(!a->st||a->ip!=s||(a->st==1&&!me)) continue; memcpy(a->mac,p+22,6); a->st=2; a->tries=0; a->at=ticks; if(a->q){ memcpy(a->q,a->mac,6); nic_send(a->q,a->ql); kfree(a->q); a->q=NULL; } } if(op==1&&me) arp_send(2,s,p+22); }
static void arp_tick(void){ for(int i=0;i<16;i++){ struct arp*a=&arps[i]; if(a->st==1&&ticks>=a->at+HZ){ if(++a->tries>3) arp_clear(a); else { a->at=ticks; arp_send(1,a->ip,NULL); } } if(a->st==2&&ticks>=a->at+60*HZ+a->tries*HZ){ if(++a->tries>3) arp_clear(a); else arp_send(1,a->ip,NULL); } } }   // Check again every minute

// ---- IP ----  The contents are written to pkt+34 beforehand
static int ip_out(u32 src,u32 dst,int proto,u32 n){
  if(!on||(!src&&proto!=17)) return -ENETUNREACH; u32 hop=dst==~0u||(mask&&ip&&dst==(ip|~mask))?~0u:((dst^ip)&mask)==0?dst:gw; if(!hop||dst>>24==127||!dst) return -ENETUNREACH;
  u8*h=pkt+14; h[0]=0x45; h[1]=0; p16(h+2,20+n); p16(h+4,ipid++); p16(h+6,0x4000); h[8]=64; h[9]=proto; p16(h+10,0); p32(h+12,src); p32(h+16,dst); p16(h+10,~sum(h,20,0)); if(dst!=~0u) note(1,dst,proto,h+20,n,20+n); memcpy(pkt+6,nic_mac,6); p16(pkt+12,0x800); return link_out(hop,34+n); }
static u32 psum(u32 a,u32 b,int proto,u32 n){ return (a>>16)+(a&0xffff)+(b>>16)+(b&0xffff)+proto+n; }
static int udp_out(u32 src,u16 sp,u32 dst,u16 dp,u32 n){ u8*u=pkt+34; p16(u,sp); p16(u+2,dp); p16(u+4,8+n); p16(u+6,0); u32 c=~sum(u,8+n,psum(src,dst,17,8+n))&0xffff; p16(u+6,c?c:0xffff); return ip_out(src,dst,17,8+n); }   // Data is at pkt+42

// ---- DHCP: borrowing an address ----
static struct { int st,tries; u32 xid,off,srv; u64 at,end; } D;   // st: 1=looking 2=requesting 3=borrowed 4=asking for more time
static void dhcp_send(int type){
  u8*b=pkt+42; memset(b,0,300); b[0]=1; b[1]=1; b[2]=6; p32(b+4,D.xid); p16(b+10,0x8000); if(D.st==4) p32(b+12,ip); memcpy(b+28,nic_mac,6); p32(b+236,0x63825363); u8*o=b+240; *o++=53; *o++=1; *o++=type;
  if(D.st==2){ *o++=50; *o++=4; p32(o,D.off); o+=4; *o++=54; *o++=4; p32(o,D.srv); o+=4; } *o++=55; *o++=4; *o++=1; *o++=3; *o++=6; *o++=51; *o++=255; udp_out(D.st==4?ip:0,68,~0u,67,300); }
static void dhcp_go(int st){ if(st==1){ ip=mask=gw=dns=0; D.xid=rnd32(); } D.st=st; D.tries=0; D.at=ticks; }
static void dhcp_tick(void){ if(on!=1||ticks<D.at) return; if(D.st==3){ dhcp_go(4); D.xid=rnd32(); } if(D.st==4&&ticks>=D.end) dhcp_go(1); if(D.st==2&&D.tries>=4) dhcp_go(1); dhcp_send(D.st==1?1:3); D.at=ticks+HZ*(D.st==4?60:MIN(1<<MIN(D.tries,6),60)); D.tries++; }
static void dhcp_in(u8*b,u32 n){
  if(n<244||b[0]!=2||g32(b+4)!=D.xid||memcmp(b+28,nic_mac,6)||g32(b+236)!=0x63825363) return; u32 m=0,g=0,d=0,s=0,l=3600,a=g32(b+16); int t=0;
  for(u32 i=240;i<n&&b[i]!=255;){ if(!b[i]){ i++; continue; } if(i+2>n||i+2+b[i+1]>n) return; int k=b[i],z=b[i+1]; u8*v=b+i+2; i+=2+z; if(k==53&&z==1) t=*v; if(z<4) continue; if(k==1) m=g32(v); if(k==3) g=g32(v); if(k==6) d=g32(v); if(k==54) s=g32(v); if(k==51) l=g32(v); }
  if(t==2&&D.st==1&&a&&a!=~0u){ D.off=a; D.srv=s; dhcp_go(2); } else if(t==5&&(D.st==2||D.st==4)&&a&&a!=~0u){ ip=a; mask=m?m:0xffffff00; gw=g; dns=d; l=MIN(MAX(l,60),30*86400); D.st=3; D.at=ticks+(u64)l*HZ/2; D.end=ticks+(u64)l*HZ*7/8; arp_send(1,ip,NULL); { char b[20]; ksnprintf(b,20,"%u.%u.%u.%u",ip>>24,ip>>16&255,ip>>8&255,ip&255); step_done("Network address",b); } } else if(t==6&&(D.st==2||D.st==4)){ dhcp_go(1); D.at=ticks+HZ; } }

// ---- TCP ----
static void wake(struct sock*s){ wakeup(s); poll_wake_on(s); }
static void fail(struct sock*s,int e){ s->st=S_DEAD; if(!s->err) s->err=e; s->at=0; s->dead=ticks; wake(s); }
static u32 room(struct sock*s){ u32 f=RSZ-(s->rw-s->rr); return MIN(f,65535); }
static void seg(struct sock*s,u32 seq,int fl,u32 off,u32 n){   // off: position in the send ring
  u8*t=pkt+34; int h=20; memset(t,0,28); p16(t,s->lport); p16(t+2,s->rport); p32(t+4,seq); if(fl&ACK) p32(t+8,s->rnxt); if(fl&SYN){ t[20]=2; t[21]=4; p16(t+22,1460); t[24]=4; t[25]=2; t[26]=t[27]=1; h=28; }
  if(!n&&s->sack&&s->no&&!(fl&SYN)){ int c=MIN(s->no,3); t[20]=t[21]=1; t[22]=5; t[23]=2+c*8; for(int i=0;i<c;i++){ p32(t+24+i*8,s->oo[s->no-1-i].a); p32(t+28+i*8,s->oo[s->no-1-i].b); } h=24+c*8; }   // Tell which ranges arrived early (newest first)
  t[12]=h<<2; t[13]=fl; u32 w=room(s); p16(t+14,w); s->adv=s->rnxt+w; s->ackn=0;
  for(u32 k=0;k<n;){ u32 a=(off+k)%SSZ,m=MIN(n-k,SSZ-a); memcpy(t+h+k,s->sb+a,m); k+=m; } p16(t+16,~sum(t,h+n,psum(s->lip,s->rip,6,h+n))); ip_out(s->lip,s->rip,6,h+n); }
static void push(struct sock*s){   // Send as much as the other side and the line allow
  if(s->st!=S_EST||s->finack) return; for(;;){ u32 q=s->sw-s->sr,sent=s->nxt-s->una,win=MIN(s->wnd,s->cwnd); if(sent>=q+s->fin) break; u32 l=q>sent?MIN(MIN(q-sent,s->mss),win>sent?win-sent:0):0; int f=s->fin&&sent+l==q; if(!l&&!f){ if(!s->at) s->at=ticks+s->rto; break; }
    if(!s->rat){ s->rat=ticks; s->rseq=s->nxt+l+f; } seg(s,s->nxt,ACK|(l?PSH:0)|(f?FIN:0),s->sr+sent,l); s->nxt+=l+f; if((i32)(s->nxt-s->max)>0) s->max=s->nxt; if(!s->at) s->at=ticks+s->rto; } }
static void reset(u32 src,u32 dst,u8*t,u32 len){ u8 o[20]; memcpy(o,t,20); u8*r=pkt+34; memset(r,0,20); memcpy(r,o+2,2); memcpy(r+2,o,2); if(o[13]&ACK){ memcpy(r+4,o+8,4); r[13]=RST; } else { p32(r+8,g32(o+4)+len+!!(o[13]&SYN)+(o[13]&FIN)); r[13]=RST|ACK; } r[12]=5<<4; p16(r+16,~sum(r,20,psum(dst,src,6,20))); ip_out(dst,src,6,20); }
static void rtt(struct sock*s,int m){ if(m<1) m=1; if(!s->srtt){ s->srtt=m*8; s->var=m*2; } else { int d=m-s->srtt/8; s->srtt+=d; if(d<0) d=-d; s->var+=d-s->var/4; } s->rto=MIN(MAX(s->srtt/8+s->var,HZ/4),60*HZ); }
static void advance(struct sock*s,u32 to){ s->rw+=to-s->rnxt; s->rnxt=to; for(int i=0;i<s->no;) if((i32)(s->oo[i].a-s->rnxt)<=0){ if((i32)(s->oo[i].b-s->rnxt)>0){ s->rw+=s->oo[i].b-s->rnxt; s->rnxt=s->oo[i].b; } s->oo[i]=s->oo[--s->no]; i=0; } else i++; }
static void tcp_in(u8*h,u8*t,u32 n){
  u32 src=g32(h+12),dst=g32(h+16),off=(t[12]>>4)*4; if(n<20||off<20||off>n||sum(t,n,psum(src,dst,6,n))!=0xffff||dst!=ip) return; u16 sp=g16(t),dp=g16(t+2); u32 seq=g32(t+4),ack=g32(t+8),wnd=g16(t+14),len=n-off; int fl=t[13]; u8*d=t+off;
  struct sock*s=socks; while(s&&!(s->proto==6&&s->lport==dp&&s->rport==sp&&s->rip==src&&(s->st==S_SYN||s->st==S_EST))) s=s->next; if(!s){ if(!(fl&RST)) reset(src,dst,t,len); return; }
  if(s->st==S_SYN){ if((fl&ACK)&&ack!=s->una+1){ if(!(fl&RST)) reset(src,dst,t,len); return; } if(fl&RST){ if(fl&ACK) fail(s,ECONNREFUSED); return; } if((fl&(SYN|ACK))!=(SYN|ACK)) return;
    s->mss=536; for(u32 i=20;i<off&&t[i];){ if(t[i]==1){ i++; continue; } if(i+1>=off||t[i+1]<2||i+t[i+1]>off) break; if(t[i]==2&&t[i+1]==4) s->mss=MIN(MAX(g16(t+i+2),64),1460); if(t[i]==4) s->sack=1; i+=t[i+1]; }
    s->st=S_EST; s->una=s->nxt=s->max=ack; s->rnxt=seq+1; s->wnd=wnd; s->cwnd=10*s->mss; s->ssth=~0u>>1; s->at=0; if(!s->tries) rtt(s,ticks-s->rat); else s->rto=3*HZ; s->rat=0; s->tries=0; seg(s,s->nxt,ACK,0,0); push(s); wake(s); return; }
  if(fl&RST){ if(seq==s->rnxt) fail(s,ECONNRESET); else if((u32)(seq-s->rnxt)<room(s)) s->ackn=9; return; } if((fl&SYN)||!(fl&ACK)||(i32)(ack-s->max)>0){ s->ackn=9; return; }
  if((i32)(ack-s->una)>0){ u32 k=ack-s->una,q=s->sw-s->sr; s->sr+=MIN(k,q); if(s->fin&&k>q) s->finack=1; s->una=ack; if((i32)(s->nxt-ack)<0) s->nxt=ack; if(s->rat&&(i32)(ack-s->rseq)>=0){ rtt(s,ticks-s->rat); s->rat=0; } s->cwnd=MIN(s->cwnd+(s->cwnd<s->ssth?MIN(k,2*s->mss):MAX(s->mss*s->mss/s->cwnd,1)),SSZ); s->dup=s->tries=0; s->at=s->una==s->max?0:ticks+s->rto; wake(s); }
  else if(ack==s->una&&!len&&!(fl&FIN)&&wnd==s->wnd&&s->una!=s->max&&++s->dup==3){ u32 q=s->sw-s->sr,l=MIN(q,s->mss); s->ssth=MAX((s->max-s->una)/2,2*s->mss); s->cwnd=s->ssth; s->rat=0; seg(s,s->una,ACK|(!l&&s->fin?FIN:0),s->sr,l); }   // The same acknowledgement 3 times = one packet was lost
  if((i32)(ack-s->una)>=0){ if(wnd&&!s->wnd){ s->at=0; s->nxt=s->una; } s->wnd=wnd; }
  if((len||(fl&FIN))&&s->rfin) s->ackn=9;
  else if(len||(fl&FIN)){ i32 rel=seq-s->rnxt; int fin=fl&FIN; if(rel<0){ u32 c=-rel; rel=0; if(c>len) len=0,fin=0,s->ackn=9; else d+=c,len-=c,s->ackn+=!len&&!fin?9:0; } u32 f=room(s); if((u32)rel+len>f){ len=(u32)rel<f?f-rel:0; fin=0; s->ackn=9; }
    if(len&&(s->closed||s->rdshut)){ reset(src,dst,t,n-off); fail(s,ECONNRESET); return; }   // Nobody will read it any more
    for(u32 k=0;k<len;){ u32 a=(s->rw+rel+k)%RSZ,m=MIN(len-k,RSZ-a); memcpy(s->rb+a,d+k,m); k+=m; } if(fin){ s->hasfin=1; s->finat=s->rnxt+rel+len; }
    if(!rel){ if(len) s->ackn++; advance(s,s->rnxt+len); } else if(len){ u32 a=s->rnxt+rel,b=a+len; for(int i=0;i<s->no;) if((i32)(s->oo[i].a-b)<=0&&(i32)(s->oo[i].b-a)>=0){ if((i32)(s->oo[i].a-a)<0) a=s->oo[i].a; if((i32)(s->oo[i].b-b)>0) b=s->oo[i].b; s->oo[i]=s->oo[--s->no]; i=0; } else i++; if(s->no<8){ s->oo[s->no].a=a; s->oo[s->no++].b=b; } s->ackn=9; }
    if(s->hasfin&&s->rnxt==s->finat){ s->rfin=1; s->rnxt++; s->ackn=9; } wake(s); }
  push(s); if(s->ackn>=4) seg(s,s->nxt,ACK,0,0); }
static void sock_free(struct sock*s){ for(struct sock**p=&socks;*p;p=&(*p)->next) if(*p==s){ *p=s->next; break; } if(s->rb) kfree(s->rb); if(s->sb) kfree(s->sb); kfree(s); }
static void tcp_tick(void){
  for(struct sock*s=socks,*nx;s;s=nx){ nx=s->next; if(s->proto!=6) continue; if(s->closed&&(s->st==S_DEAD||s->st==S_NEW||ticks>=s->dead||(s->finack&&s->rfin&&ticks+19*HZ>=s->dead))){ sock_free(s); continue; }
    if(!s->at||ticks<s->at) continue; s->at=0; s->rat=0;
    if(s->st==S_SYN){ if(++s->tries>5){ fail(s,ETIMEDOUT); continue; } s->rto*=2; s->at=ticks+s->rto; seg(s,s->una,SYN,0,0); }
    else if(s->st==S_EST){ if(!s->wnd){ s->rto=MIN(s->rto*2,30*HZ); s->at=ticks+s->rto; seg(s,s->una,ACK|PSH,s->sr,MIN(s->sw-s->sr,1)); if(s->max==s->una&&s->sw!=s->sr) s->max=s->nxt=s->una+1; continue; }   // The other side is full: send just 1 byte to ask for room
      if(++s->tries>9){ fail(s,ETIMEDOUT); continue; } s->ssth=MAX((s->max-s->una)/2,2*s->mss); s->cwnd=s->mss; s->nxt=s->una; s->rto=MIN(s->rto*2,30*HZ); push(s); } } }

// ---- Receiving ----
static void queue(struct sock*s,const u8*d,u32 n,u32 src,u16 port){ u32 z=8+n; if(USZ-(s->rw-s->rr)<z) return; u8 h[8]; p16(h,n); p16(h+2,port); p32(h+4,src); for(u32 k=0;k<z;k++) s->rb[(s->rw+k)%USZ]=k<8?h[k]:d[k-8]; s->rw+=z; wake(s); }
static void input(u8*p,u32 n){
  if(!on||n<14||(memcmp(p,nic_mac,6)&&memcmp(p,bcast,6))) return; int ty=g16(p+12); if(ty==0x806){ arp_in(p,n); return; } if(ty!=0x800||n<34) return;
  u8*h=p+14; u32 hl=(h[0]&15)*4,tl=g16(h+2); if(h[0]>>4!=4||hl<20||tl<hl||tl>n-14||sum(h,hl,0)!=0xffff||(g16(h+6)&0x3fff)) return; u8*t=h+hl; u32 l=tl-hl,src=g32(h+12),dst=g32(h+16); int bc=dst==~0u||(ip&&dst==(ip|~mask));
  if(h[9]==17){ if(l<8) return; u32 ul=g16(t+4); if(ul<8||ul>l||(g16(t+6)&&sum(t,ul,psum(src,dst,17,ul))!=0xffff)) return; u16 sp=g16(t),dp=g16(t+2); if(dp==68&&sp==67&&on==1){ dhcp_in(t+8,ul-8); return; } if(!ip||(dst!=ip&&!bc)) return; if(dst==ip) note(0,src,17,t,l,tl); if(sp==53&&src==dns) dns_note(t+8,ul-8);
    for(struct sock*s=socks;s;s=s->next) if(s->proto==17&&s->lport==dp&&(!s->rport||(s->rip==src&&s->rport==sp))) queue(s,t+8,ul-8,src,sp); return; }
  if(!ip||dst!=ip) return; note(0,src,h[9],t,l,tl); if(h[9]==6){ if(l>=20) tcp_in(h,t,l); return; }
  if(h[9]==1&&l>=8&&sum(t,l,0)==0xffff){ if(t[0]==8&&l<=1480){ memcpy(pkt+34,t,l); pkt[34]=0; p16(pkt+36,0); p16(pkt+36,~sum(pkt+34,l,0)); ip_out(ip,src,1,l); return; } for(struct sock*s=socks;s;s=s->next) if(s->proto==1&&(s->raw||(t[0]==0&&g16(t+4)==s->lport))) queue(s,s->raw?h:t,s->raw?tl:l,src,0); } }
void net_poll(void){ if(!on) return; nic_poll(input); seen=now_ns(); if(net_next) net_next=seen<busy?seen+gap():0; for(struct sock*s=socks;s;s=s->next) if(s->ackn&&s->st==S_EST) seg(s,s->nxt,ACK,0,0); }
void net_tick(void){ if(!on) return; net_poll(); dhcp_tick(); tcp_tick(); if(EVERY(HZ)) arp_tick(); }
static void net_down(void){ for(struct sock*s=socks;s;s=s->next) if(s->proto==6&&(s->st==S_SYN||s->st==S_EST)) fail(s,ENETDOWN); on=0; ip=mask=gw=dns=0; D.st=0; for(int i=0;i<16;i++) arp_clear(&arps[i]); }
void net_init(void){ if(nic_init()) return; ipid=rnd32(); on=1; dhcp_go(1); }

// ---- /dev/net ----
#define IPF "%d.%d.%d.%d"
#define IPV(a) (int)((a)>>24),(int)((a)>>16&255),(int)((a)>>8&255),(int)((a)&255)
int net_info(char*b,int n){ const char*st[]={"off","asking","asking","ready","ready"}; return ksnprintf(b,n,"card %s\nmac %02x:%02x:%02x:%02x:%02x:%02x\nlink %s\nstate %s\nip " IPF "\nmask " IPF "\ngateway " IPF "\ndns " IPF "\nreceived %u\nsent %u\ndropped %u\n",nic_name,nic_mac[0],nic_mac[1],nic_mac[2],nic_mac[3],nic_mac[4],nic_mac[5],nic_link()?"up":"down",on==2?"static":on?st[D.st]:"off",IPV(ip),IPV(mask),IPV(gw),IPV(dns),nic_rx,nic_tx,nic_drop); }
int net_cons(char*b,int n){ const char*st[]={"new","opening","open","closed"}; int k=0; for(int i=0;i<16&&k<n-80;i++) if(names[i].ip) k+=ksnprintf(b+k,n-k,"name " IPF " %s\n",IPV(names[i].ip),names[i].host); for(struct sock*s=socks;s&&k<n-96;s=s->next) if(s->rport||s->proto==1) k+=ksnprintf(b+k,n-k,"%s " IPF " %d %d %s %s\n",s->proto==6?"tcp":s->proto==17?"udp":"icmp",IPV(s->rip),s->rport,s->lport,s->proto==6?s->closed?"closing":st[s->st]:"open",s->who); return k; }
int net_resolv(char*b,int n){ static int z; for(u64 dl=ticks+3*HZ;on==1&&!ip&&nic_link()&&ticks<dl;) if(sleep_on(&z,ticks+5)==-EINTR) break;   // Right after the start, wait a little until there is an address
   return dns?ksnprintf(b,n,"nameserver " IPF "\n",IPV(dns)):0; }
static int ipnum(const char**p,u32*o){ u32 v=0; const char*s=*p; while(*s==' ') s++; for(int i=0;i<4;i++){ int k=0,d=0; while(*s>='0'&&*s<='9'&&d<3) k=k*10+*s++-'0',d++; if(!d||k>255||(i<3&&*s++!='.')) return -EINVAL; v=v<<8|k; } *p=s; *o=v; return 0; }
int net_cmd(const char*s){   // off / dhcp / static ADDRESS MASK GATEWAY DNS
  if(!strncmp(s,"off",3)){ net_down(); return 0; } int e=nic_init(); if(e) return e; if(!strncmp(s,"dhcp",4)){ net_down(); on=1; dhcp_go(1); return 0; }
  if(!strncmp(s,"static",6)){ u32 v[4]; s+=6; for(int i=0;i<4;i++) if(ipnum(&s,&v[i])) return -EINVAL; if(!v[0]||!v[1]||(~v[1]&(~v[1]+1))) return -EINVAL; net_down(); ip=v[0]; mask=v[1]; gw=v[2]; dns=v[3]; on=2; arp_send(1,ip,NULL); return 0; } return -EINVAL; }

// ---- Sockets ----
struct sa { u16 fam; u8 port[2],ip[4],z[8]; };
// TCP goes through the numbers in small random steps: the other side ignores a number that was in use a moment ago, and then connecting takes seconds. UDP is random, so that nobody can guess where an answer to a name lookup goes
static int newport(struct sock*s){ static u32 at; if(s->lport) return 0; if(!at) at=rnd32()%28000; for(int i=0;i<1000;i++){ u16 p=32768+(s->proto==6?(at=(at+1+rnd32()%4)%28000):rnd32()%28000); struct sock*o=socks; while(o&&!(o->proto==s->proto&&o->lport==p)) o=o->next; if(!o){ s->lport=p; return 0; } } return -EADDRINUSE; }
static int addr_in(u64 u,u32 n,u32*a,u16*p){ struct sa x; if(n<8) return -EINVAL; if(copy_from_user(&x,u,8)) return -EFAULT; if(x.fam!=2) return -EAFNOSUPPORT; *a=g32(x.ip); *p=g16(x.port); return 0; }
static i64 addr_out(u64 u,u64 ul,u32 a,u16 p){ if(!u||!ul) return 0; u32 n; if(copy_from_user(&n,ul,4)) return -EFAULT; struct sa x={2,{0},{0},{0}}; p16(x.port,p); p32(x.ip,a); u32 z=16; return copy_to_user(u,&x,MIN(n,16))||copy_to_user(ul,&z,4)?-EFAULT:0; }
struct sock*sock_new(int type,int proto,int*err){ int p=type==1?6:type==2?(proto==1?1:17):type==3&&proto==1?1:0; if(!p||(proto&&proto!=p)){ *err=-EPROTONOSUPPORT; return NULL; } struct sock*s=kmalloc(sizeof*s); if(s) s->rb=kmalloc(p==6?RSZ:USZ); if(s&&p==6) s->sb=kmalloc(SSZ); if(!s||!s->rb||(p==6&&!s->sb)){ if(s){ if(s->rb) kfree(s->rb); kfree(s); } *err=-ENOMEM; return NULL; } s->proto=p; memcpy(s->who,current->name,15); s->raw=type==3; s->next=socks; socks=s; return s; }
void sock_close(struct sock*s){ if(s->proto!=6){ sock_free(s); return; } s->closed=1; s->dead=ticks+20*HZ; if(s->st==S_EST){ if(s->rw!=s->rr){ seg(s,s->nxt,RST|ACK,0,0); s->st=S_DEAD; } else { s->fin=1; push(s); } } else s->st=S_DEAD; if(s->st==S_DEAD) sock_free(s); }
static int waits(struct sock*s,u64 dl){ int r=sleep_on(s,dl); return r==-EINTR?dl?-EINTR:-ERESTART:dl&&ticks>=dl?-EAGAIN:0; }
i64 sock_connect(struct sock*s,u64 u,u32 n,int nb){
  u32 a; u16 p; int e=addr_in(u,n,&a,&p); if(e) return e; if(s->proto!=6){ s->rip=a; s->rport=p; return newport(s); } if(s->st==S_EST) return -EISCONN;
  if(s->st==S_SYN){ if(nb) return -EALREADY; } else { if(s->st==S_DEAD){ e=s->err?s->err:ECONNRESET; s->err=0; return -e; } if(!ip||!p) return -ENETUNREACH; if((e=newport(s))) return e; s->lip=ip; s->rip=a; s->rport=p; s->una=rnd32(); s->nxt=s->max=s->una+1; s->mss=536; s->rto=HZ; s->at=ticks+HZ; s->rat=ticks; s->st=S_SYN; seg(s,s->una,SYN,0,0); if(nb) return -EINPROGRESS; }
  while(s->st==S_SYN){ net_poll(); if(s->st!=S_SYN) break; if((e=sleep_on(s,0))==-EINTR) return -EINTR; } if(s->st==S_EST) return 0; e=s->err?s->err:ECONNRESET; s->err=0; return -e; }
static i64 tcp_write(struct sock*s,u64 u,u64 n,int nb,int nosig){
  u64 k=0; int e=0; if(s->st==S_NEW) return -ENOTCONN; while(k<n){ if(s->st==S_DEAD||s->fin){ e=s->err?-s->err:-EPIPE; s->err=0; if(e==-EPIPE&&!k&&!nosig) send_sig(current,SIGPIPE); break; } u32 f=s->st==S_EST?SSZ-(s->sw-s->sr):0;
    if(!f){ if(nb){ e=-EAGAIN; break; } net_poll(); if(s->st!=S_EST||SSZ!=s->sw-s->sr){ if(s->st!=S_SYN) continue; } if((e=waits(s,s->rto_snd?ticks+s->rto_snd:0))) break; continue; }
    u32 a=s->sw%SSZ,m=MIN(MIN(n-k,f),SSZ-a); if(copy_from_user(s->sb+a,u+k,m)){ e=-EFAULT; break; } s->sw+=m; k+=m; push(s); } return k?(i64)k:e; }
static i64 tcp_read(struct sock*s,u64 u,u64 n,int nb,int fl){   // fl: 2=PEEK 0x100=WAITALL
  u64 k=0; int e=0; if(s->st==S_NEW) return -ENOTCONN; u64 dl=s->rto_rcv?ticks+s->rto_rcv:0;
  while(k<n){ u32 have=s->rw-s->rr-(fl&2?k:0); if(!have){ if(k&&!(fl&0x100)) break; if(s->rfin||s->rdshut) break; if(s->st==S_DEAD){ if(s->err){ e=-s->err; if(!k) s->err=0; } break; } net_poll(); if(s->rw!=s->rr+(fl&2?k:0)||s->st==S_DEAD||s->rfin) continue; if(nb){ e=-EAGAIN; break; } if((e=waits(s,dl))) break; continue; }
    u32 a=(s->rr+(fl&2?k:0))%RSZ,m=MIN(MIN(n-k,have),RSZ-a); if(copy_to_user(u+k,s->rb+a,m)){ e=-EFAULT; break; } k+=m; if(!(fl&2)) s->rr+=m; }
  if(s->st==S_EST&&!s->rfin&&room(s)-(s->adv-s->rnxt)>=RSZ/4) seg(s,s->nxt,ACK,0,0); return k?(i64)k:e; }
static i64 dgram_send(struct sock*s,const u8*b,u32 n,u32 a,u16 p){
  if(!a) return -EDESTADDRREQ; if(n>1472) return -EMSGSIZE; int e=newport(s); if(e) return e; if(!ip) return -ENETUNREACH; if(s->proto==17) memcpy(pkt+42,b,n),e=udp_out(ip,s->lport,a,p,n); else { if(n<8) return -EINVAL; memcpy(pkt+34,b,n); if(!s->raw){ if(b[0]!=8) return -EINVAL; p16(pkt+38,s->lport); p16(pkt+36,0); p16(pkt+36,~sum(pkt+34,n,0)); } e=ip_out(ip,a,1,n); } return e?e:(i64)n; }
i64 sock_send(struct sock*s,u64 um,struct msg*m,int fl,int nb){   // um: 0 means a single iov
  nb|=fl&0x40; u32 a=s->rip; u16 p=s->rport; int e; if(m->niov>64) return -EMSGSIZE; if(s->proto==6){ i64 t=0; for(u64 i=0;i<m->niov;i++){ u64 v[2]; if(um){ if(copy_from_user(v,m->iov+i*16,16)) return -EFAULT; } else v[0]=m->iov,v[1]=m->ctl; i64 r=tcp_write(s,v[0],v[1],nb,fl&0x4000); if(r<0) return t?t:r; t+=r; if((u64)r<v[1]) break; } return t; }
  if(m->name&&(e=addr_in(m->name,m->nlen,&a,&p))) return e; u8*b=kmalloc(1536); if(!b) return -ENOMEM; u32 n=0; for(u64 i=0;i<m->niov;i++){ u64 v[2]; if(um){ if(copy_from_user(v,m->iov+i*16,16)) goto bad; } else v[0]=m->iov,v[1]=m->ctl; if(v[1]>1472-n){ kfree(b); return -EMSGSIZE; } if(copy_from_user(b+n,v[0],v[1])) goto bad; n+=v[1]; } i64 r=dgram_send(s,b,n,a,p); kfree(b); return r; bad: kfree(b); return -EFAULT; }
i64 sock_recv(struct sock*s,u64 um,struct msg*m,u64 nl,int fl,int nb){   // nl: where to write the length of the name (recvfrom)
  nb|=fl&0x40; if(m->niov>64) return -EMSGSIZE; if(s->proto==6){ i64 t=0; for(u64 i=0;i<m->niov;i++){ u64 v[2]; if(um){ if(copy_from_user(v,m->iov+i*16,16)) return -EFAULT; } else v[0]=m->iov,v[1]=m->ctl; i64 r=tcp_read(s,v[0],v[1],nb||t,fl); if(r<0) return t?t:r; t+=r; if((u64)r<v[1]) break; } if(m->name&&nl) addr_out(m->name,nl,s->rip,s->rport); return t; }
  u64 dl=s->rto_rcv?ticks+s->rto_rcv:0; while(s->rw==s->rr){ net_poll(); if(s->rw!=s->rr) break; if(nb) return -EAGAIN; int e=waits(s,dl); if(e) return e; } u8 h[8]; for(int i=0;i<8;i++) h[i]=s->rb[(s->rr+i)%USZ]; u32 n=g16(h),k=0,at=s->rr+8; int trunc=0;
  for(u64 i=0;i<m->niov&&k<n;i++){ u64 v[2]; if(um){ if(copy_from_user(v,m->iov+i*16,16)) return -EFAULT; } else v[0]=m->iov,v[1]=m->ctl; for(u32 j=0,z=MIN(v[1],n-k);j<z;){ u32 a=(at+k)%USZ,c=MIN(z-j,USZ-a); if(copy_to_user(v[0]+j,s->rb+a,c)) return -EFAULT; j+=c; k+=c; } } if(k<n) trunc=0x20; if(!(fl&2)) s->rr+=8+n; if(m->name&&nl&&addr_out(m->name,nl,g32(h+4),g16(h+2))) return -EFAULT; m->fl=trunc; return fl&0x20?n:k; }
i64 sock_rw(struct sock*s,u64 u,u64 n,int nb,int w){ struct msg m={0,0,0,u,1,n,0,0,0}; return w?sock_send(s,0,&m,0,nb):sock_recv(s,0,&m,0,0,nb); }
int sock_poll(struct sock*s){ poll_keys|=poll_key(s); if(now_ns()-seen>50000) net_poll(); if(s->proto!=6) return 4|(s->rw!=s->rr); if(s->st==S_NEW) return 20; if(s->st==S_SYN) return 0; int d=s->st==S_DEAD; return (s->rw!=s->rr||s->rfin||s->rdshut||d?1:0)|(d||(!s->fin&&SSZ-(s->sw-s->sr)>=2048)?4:0)|(d&&s->err?8:0)|(d||(s->rfin&&s->fin)?16:0); }
i64 sock_ctl(struct sock*s,int nr,u64 a,u64 b,u64 c,u64 d,int nb){   // d is the fifth argument (setsockopt / getsockopt)
  switch(nr){ case 49: { u32 x; u16 p; int e=addr_in(a,b,&x,&p); if(e) return e; if(x&&x!=ip) return -EADDRNOTAVAIL; if(s->lport) return -EINVAL; if(p) for(struct sock*o=socks;o;o=o->next) if(o->proto==s->proto&&o->lport==p) return -EADDRINUSE; s->lport=p; return newport(s); }
  case 48: if(s->proto!=6||s->st!=S_EST) return -ENOTCONN; if(a!=1) s->rdshut=1; if(a>0&&!s->fin){ s->fin=1; push(s); } wake(s); return 0;
  case 51: return addr_out(a,b,s->lip?s->lip:ip,s->lport); case 52: return s->rport?addr_out(a,b,s->rip,s->rport):-ENOTCONN;
  case 54: { if(a==1&&(b==20||b==21)){ i64 t[2]; if(d<16) return -EINVAL; if(copy_from_user(t,c,16)) return -EFAULT; if(t[0]<0||t[0]>1000000||t[1]<0||t[1]>=1000000) return -EINVAL; int k=t[0]*HZ+(t[1]*HZ+999999)/1000000; if(b==20) s->rto_rcv=k; else s->rto_snd=k; } return 0; }
  case 55: { int v=0; u32 n; if(copy_from_user(&n,d,4)) return -EFAULT; if(a==1&&b==4) v=s->err,s->err=0; else if(a==1&&b==3) v=s->raw?3:s->proto==6?1:2; else if(a==1&&(b==7||b==8)) v=b==7?SSZ:RSZ; else if(a==6&&b==2) v=s->mss; n=MIN(n,4); return copy_to_user(c,&v,n)||copy_to_user(d,&n,4)?-EFAULT:0; } } return -EOPNOTSUPP; }
