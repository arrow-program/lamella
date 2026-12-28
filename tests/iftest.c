// Runs inside the guest (tests/online.py): asks about the network cards with ioctl, the way Chromium and ifconfig do
#include "../user/ulib.h"
static int bad; static void ok(const char*n,int g){ bad+=!g; printf("%s %s\n",g?"ok  ":"NG  ",n); }
static u8 r[40]; static int s; static i64 ask(i64 c){ return sys6(16,s,c,(i64)r,0,0,0); }
static i64 name(const char*n,i64 c){ memset(r,0,40); strcpy((char*)r,n); return ask(c); }
int main(int c0,char**v0){
  static const int kind[3][3]={{2,2,0},{1,1,0},{16,3,0}}; static const char*what[3]={"name of card 2 (internet socket)","name of card 2 (local socket)","name of card 2 (netlink)"};
  for(int i=2;i>=0;i--){ s=sys6(41,kind[i][0],kind[i][1],kind[i][2],0,0,0); memset(r,0,40); *(int*)(r+16)=2; ok(what[i],s>=0&&ask(0x8910)==0&&!strcmp((char*)r,"eth0")); }
  memset(r,0,40); *(int*)(r+16)=9; ok("no card 9",ask(0x8910)==-19); ok("no card xyz",name("xyz",0x8933)==-19);
  ok("number of eth0",name("eth0",0x8933)==0&&*(int*)(r+16)==2); ok("number of lo",name("lo",0x8933)==0&&*(int*)(r+16)==1);
  ok("flags: up and running",name("eth0",0x8913)==0&&(*(u16*)(r+16)&0x49)==0x41); ok("address 10.0.2.15",name("eth0",0x8915)==0&&*(u32*)(r+20)==0x0f02000a); ok("mask",name("eth0",0x891b)==0&&*(u32*)(r+20)==0x00ffffff); ok("broadcast",name("eth0",0x8919)==0&&*(u32*)(r+20)==0xff02000a);
  ok("size of a packet",name("eth0",0x8921)==0&&*(int*)(r+16)==1500); ok("hardware address",name("eth0",0x8927)==0&&*(u16*)(r+16)==1&&r[18]==0x52);
  u8 e[44]={1}; memset(r,0,40); strcpy((char*)r,"eth0"); *(u64*)(r+16)=(u64)e; ok("a cable (ethtool)",ask(0x8946)==0&&*(u16*)(e+12)==1000); ok("no radio",name("eth0",0x8b01)<0);
  static u8 l[80]; struct { int len,pad; u64 b; } c={80,0,(u64)l}; ok("list",sys6(16,s,0x8912,(i64)&c,0,0,0)==0&&c.len==80&&!strcmp((char*)l,"lo")&&!strcmp((char*)l+40,"eth0")); c.len=50; ok("list with too little room",sys6(16,s,0x8912,(i64)&c,0,0,0)==0&&c.len==40); ok("bad memory",sys6(16,s,0x8910,8,0,0,0)==-14);
  printf("%d failures\n",bad); return bad; }
