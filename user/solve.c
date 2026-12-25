// Decides what to install and what to remove. Stacks up what was decided, and goes back to an earlier place when that fails
#include "apt.h"
struct in*I; int ni,np,no; struct pk*P[2048],*O[2048];
// Roles that Lamella fills itself. Not installed when something depends on them (only when asked for)
int assumed(const char*n){ static const char*const L[]={"base-files","base-passwd","bsdutils","coreutils","debconf","debconf-2.0","cdebconf","debianutils","diffutils","dpkg","findutils","grep","gzip","hostname","init","init-system-helpers","login","login.defs","mount","ncurses-bin","passwd","sed","systemd","systemd-sysv","systemd-standalone-sysusers","systemd-standalone-tmpfiles","sysvinit-utils","tar","util-linux","adduser","apt","apt-utils","udev","lsb-base","debian-archive-keyring","netbase","awk","tzdata-legacy","install-info","ucf","sensible-utils","media-types","mime-support","openssl-provider-legacy",NULL}; for(int i=0;L[i];i++) if(!strcmp(L[i],n)) return 1; return 0; }
int refused(const char*n){ static const char*const L[]={"base-files","base-passwd","dpkg","apt","init","systemd","systemd-sysv","sysvinit-core","udev","debconf","login","mount","debianutils","init-system-helpers","initramfs-tools","usrmerge","usr-is-merged",NULL}; for(int i=0;L[i];i++) if(!strcmp(L[i],n)) return 1; return !strncmp(n,"linux-image-",12)||!strncmp(n,"grub-",5); }
struct in*inst(const char*n){ for(int i=0;i<ni;i++) if(!I[i].gone&&!strcmp(I[i].name,n)) return &I[i]; return NULL; }
static struct pk*planned(const char*n){ for(int i=0;i<np;i++) if(!strcmp(P[i]->f[F_NAME],n)) return P[i]; return NULL; }
static int fits(const char*n,const char*v,const char*prov,const struct dep*d){ if(!strcmp(n,d->name)&&vok(v,d->op,d->ver)) return 1; return *prov&&strstr(prov,d->name)&&prov_has(prov,d); }
static int real(const struct dep*d){ for(int i=0;i<ni;i++) if(!I[i].gone&&I[i].ok&&!I[i].up&&fits(I[i].name,I[i].ver,I[i].prov,d)) return 1; for(int i=0;i<np;i++) if(fits(P[i]->f[F_NAME],P[i]->f[F_VER],P[i]->f[F_PROV],d)) return 1; return 0; }
int met(const struct dep*d){ return assumed(d->name)||real(d); }
int groups(const char*s,int(*f)(const char*,void*),void*c){ struct dep d; for(;;){ while(*s==' '||*s==',') s++; if(!*s) return 0; if(f(s,c)) return 1; do s=dep_next(s,&d); while(s&&d.alt); if(!s) return 0; } }   // Calls f for every group joined by "or"
int gmet(const char*g){ struct dep d; do { if(!(g=dep_next(g,&d))) return 0; if(met(&d)) return 1; } while(d.alt); return 0; }
void drop_to(int n,int o){ while(np>n){ struct pk*p=P[--np]; for(int i=0;i<ni;i++) if(I[i].up==p) I[i].up=NULL; } no=o; }
static int depth; struct ctx { struct pk*p; };
static int hits(const char*list,const char*self,const char*n,const char*v,const char*prov){ struct dep d; if(!*list) return 0; for(const char*s=list;(s=dep_next(s,&d));) if(strcmp(n,self)&&fits(n,v,prov,&d)) return 1; return 0; }
static int push(struct pk*p){   // 0=stacked 1=conflicts with something
  const char*n=p->f[F_NAME]; if(np>=2048||refused(n)){ snprintf(why,sizeof why,"%s cannot be installed on Lamella (the system has its own)",n); return 1; } int at=np,ao=no; P[np++]=p; for(int i=0;i<ni;i++) if(!I[i].gone&&!strcmp(I[i].name,n)) I[i].up=p;
  for(int i=0;i<np-1;i++){ struct pk*q=P[i]; if(!strcmp(q->f[F_NAME],n)||hits(p->f[F_CONF],n,q->f[F_NAME],q->f[F_VER],q->f[F_PROV])||hits(p->f[F_BRK],n,q->f[F_NAME],q->f[F_VER],q->f[F_PROV])||hits(q->f[F_CONF],q->f[F_NAME],n,p->f[F_VER],p->f[F_PROV])||hits(q->f[F_BRK],q->f[F_NAME],n,p->f[F_VER],p->f[F_PROV])){ snprintf(why,sizeof why,"%s and %s cannot be installed together",n,q->f[F_NAME]); drop_to(at,ao); return 1; } }
  for(int i=0;i<ni;i++){ struct in*q=&I[i]; if(q->gone||q->up||(!hits(p->f[F_CONF],n,q->name,q->ver,q->prov)&&!hits(p->f[F_BRK],n,q->name,q->ver,q->prov)&&!hits(q->conf,q->name,n,p->f[F_VER],p->f[F_PROV])&&!hits(q->brk,q->name,n,p->f[F_VER],p->f[F_PROV]))) continue;
    struct dep d={0}; snprintf(d.name,128,"%s",q->name); struct pk*b=best(&d); if(b&&vcmp(b->f[F_VER],q->ver)>0&&!plan(b)) continue; snprintf(why,sizeof why,"%s cannot be installed together with %s. To replace it, first type: apt remove %s",n,q->name,q->name); drop_to(at,ao); return 1; }
  return 0; }
static int need(const char*g,void*c){
  struct pk*p=((struct ctx*)c)->p,*cand[64]; int k=0; struct dep d,f={0}; if(gmet(g)) return 0; const char*s=g;
  do { if(!(s=dep_next(s,&d))) break; if(!*f.name) f=d; struct pk*b=best(&d); if(b&&k<64) cand[k++]=b; if(!b||!vok(b->f[F_VER],d.op,d.ver)){ struct pk*l[256]; int n=find(d.name,l,256),from=k; for(int i=0;i<n&&k<64;i++) if(strcmp(l[i]->f[F_NAME],d.name)&&prov_has(l[i]->f[F_PROV],&d)){ int dup=0; for(int j=from;j<k;j++) if(!strcmp(cand[j]->f[F_NAME],l[i]->f[F_NAME])){ dup=1; if(vcmp(l[i]->f[F_VER],cand[j]->f[F_VER])>0) cand[j]=l[i]; } if(!dup) cand[k++]=l[i]; } } } while(d.alt);
  char first[512]=""; for(int i=0;i<k;i++){ if(planned(cand[i]->f[F_NAME])) continue; if(!plan(cand[i])) return 0; if(!*first) strcpy(first,why); }
  if(*first) strcpy(why,first); else snprintf(why,sizeof why,"%s needs %s%s%s%s%s%s, which is not in the lists",p->f[F_NAME],f.name,*f.op?" (":"",f.op,*f.op?" ":"",f.ver,*f.op?")":""); return 1; }
int plan(struct pk*p){   // Stacks p and the dependencies that are missing. 0=done (otherwise everything is put back)
  struct pk*q=planned(p->f[F_NAME]); if(q){ if(q==p) return 0; snprintf(why,sizeof why,"two versions of %s are needed",p->f[F_NAME]); return 1; } if(depth>300){ snprintf(why,sizeof why,"the dependencies are too deep"); return 1; } int n=np,o=no; depth++; struct ctx c={p};
  if(push(p)||groups(p->f[F_DEP],need,&c)){ drop_to(n,o); depth--; return 1; } depth--; O[no++]=p;
  static const char*const ex[][2]={{"libtinfo6","ncurses-base"},{"libc6","dash"},{"libc6","libc-bin"},{"libssl3t64","ca-certificates"},{"libgnutls30t64","ca-certificates"},{"chromium","fonts-ipafont-gothic"},{"firefox-esr","fonts-ipafont-gothic"},{"google-chrome-stable","fonts-ipafont-gothic"}};   // Things that are taken for granted and not written as dependencies
  for(int i=0;i<(int)(sizeof ex/sizeof*ex);i++) if(!strcmp(p->f[F_NAME],ex[i][0])&&!inst(ex[i][1])&&!planned(ex[i][1])){ struct dep d={0}; strcpy(d.name,ex[i][1]); struct pk*b=best(&d); if(b) plan(b); } return 0; }
static int broken(const char*g,void*c){ return !gmet(g); }
int settle(void){   // Does a new version cause trouble for something else that is installed. If so, upgrade that too
  for(int again=1,t=0;again&&t<50;t++){ again=0; for(int i=0;i<ni;i++){ struct in*q=&I[i]; if(q->gone||q->up||!q->ok||!groups(q->dep,broken,NULL)) continue; struct dep d={0}; snprintf(d.name,128,"%s",q->name); struct pk*b=best(&d); if(b&&strcmp(b->f[F_VER],q->ver)&&!plan(b)){ again=1; continue; } int by=0; for(int k=0;k<np;k++) for(int j=0;j<ni;j++) by|=I[j].up==P[k]; if(!by) continue; snprintf(why,sizeof why,"this would break %s, which is installed",q->name); return 1; } } return 0; }
