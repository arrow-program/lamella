// Contents of the text screen: ANSI escapes, scrolling, history of lines that moved off, wrapping again. Used both by the kernel screen and by the desktop terminal (term)
#ifdef VT_USER
#include "ulib.h"
#define PGUP(x) (((u64)(x)+4095)&~4095ULL)
static u16*vt_alloc(u64 n){ i64 r=sys6(9,0,n<<12,3,0x22,-1,0); return r<0?NULL:(u16*)r; } static void vt_free(u16*p,u64 n){ SC(11,p,n<<12,0,0); }
#else
#include "k.h"
static u16*vt_alloc(u64 n){ u64 p=alloc_range(n); return p?P2V(p):NULL; } static void vt_free(u16*p,u64 n){ free_range(V2P(p),n); }
#endif
#include "vt.h"
#define HIST 256   // How many lines that moved off the top are remembered
static u16 grid0[4000],*gbuf=grid0; u16 *cells=grid0,*shown=grid0+2000; int cols=80,rows=25; static int hcap; static u64 gpn;
int cx,cy; static int attr=0x07,bold,esc,par[8],np,priv,sx,sy,wrap;
// Scroll one line. Usually just moves cells forward, and packs the buffer only at its end
void grid_scroll(void){ if(cells-gbuf<(i64)hcap*cols){ cells+=cols; return; } int k=hcap/2; memmove(gbuf,cells+(1-k)*(i64)cols,(k+rows-1)*(u64)cols*2); cells=gbuf+k*cols; }
static int blank(u16 c){ return (c&0x70ff)==' '; }
// Makes a table wrapped again for c columns and r rows (vt_commit switches to it, vt_cancel throws it away). Lines that were wrapped are joined first, so widening brings them back
static struct { u16*g; u64 pn; int top,c,r,x,y; } N;
int vt_prepare(int c,int r){
  u64 pn=PGUP(((u64)(r+HIST)*c+(u64)r*c)*2)>>12; u16*g=vt_alloc(pn); if(!g) return -1; for(int i=0;i<(r+HIST)*c;i++) g[i]=0x720;
  int h=(cells-gbuf)/cols,cur=h+cy,last=h+rows-1,top=0,start=0,cr=0,cc=0,s=0; for(;last>cur;last--){ int x=0; while(x<cols&&blank(gbuf[last*cols+x])) x++; if(x<cols) break; }
  for(int pass=0;pass<2;pass++){
    int out=0;
    for(int y=0;y<=last;y++){
      int y0=y,k=cols; while(y<last&&gbuf[y*cols+cols-1]>>15) y++; while(k&&blank(gbuf[y*cols+k-1])) k--; int len=(y-y0)*cols+k,n;
      if(h>=y0&&h<=y) s=out+(h-y0)*cols/c;
      if(cur>=y0&&cur<=y){ int o=(cur-y0)*cols+cx; len=MAX(len,o); cr=out+o/c; cc=o%c; }
      n=MAX(1,(len+c-1)/c); if(cur>=y0&&cur<=y) n=MAX(n,cr-out+1);
      if(pass){ for(int i=0;i<len;i++){ int q=out+i/c-start; if(q>=0&&q<r+HIST) g[q*c+i%c]=gbuf[y0*cols+i]&0x7fff; } for(int i=0;i<n-1;i++){ int q=out+i-start; if(q>=0&&q<r+HIST) g[q*c+c-1]|=0x8000; } }
      out+=n; }
    if(!pass){ top=cy==rows-1||out-s>r?MAX(0,out-r):s; top=MIN(top,cr); start=MAX(0,top-HIST); } }
  N.g=g; N.pn=pn; N.top=top-start; N.c=c; N.r=r; N.x=cc; N.y=cr-top; return 0; }
void vt_cancel(void){ vt_free(N.g,N.pn); }
void vt_commit(void){ if(gbuf!=grid0) vt_free(gbuf,gpn); gbuf=N.g; gpn=N.pn; hcap=HIST; cols=N.c; rows=N.r; cells=gbuf+N.top*cols; shown=gbuf+(rows+HIST)*cols; cx=N.x; cy=N.y; wrap=0; }   // shown is 0 = draw everything again
int vt_history(void){ return (cells-gbuf)/cols; }
static void clr(int a,int b){ for(int i=a;i<b;i++) cells[i]=' '|attr<<8; }
static void nl(void){ if(++cy>=rows){ grid_scroll(); cy=rows-1; clr(cy*cols,rows*cols); } }
static void sgr(int p){
  static const u8 m[8]={0,4,2,6,1,5,3,7}; int f=attr&15,b=attr>>4;
  if(p==0) f=7,b=0,bold=0; else if(p==1) bold=8; else if(p==22) bold=0; else if(p==7){ int t=f&7; f=b; b=t; }
  else if(p==27){ int t=f&7; f=b; b=t; }
  else if(p>=30&&p<38) f=m[p-30]; else if(p==39) f=7; else if(p>=40&&p<48) b=m[p-40]; else if(p==49) b=0; else if(p>=90&&p<98) f=m[p-90]|8;
  attr=(b&7)<<4|(f|bold);
  if(!bold&&p<90) attr&=~8;
}
void vputc(u8 c){
  if(esc==1){ if(c=='['){ esc=2; np=0; priv=0; memset(par,0,sizeof par); return; } if(c=='c'){ attr=7; cx=cy=0; clr(0,rows*cols); } esc=(c=='('||c==')')?3:0; return; }
  if(esc==3){ esc=0; return; }
  if(esc==2){
    if(c>='0'&&c<='9'){ par[np]=par[np]*10+c-'0'; return; }
    if(c==';'){ if(np<7) np++; return; }
    if(c=='?'){ priv=1; return; }
    if(c<0x40) return;
    esc=0; int n=par[0]?par[0]:1; if(priv) return;
    switch(c){
    case 'A': cy=MAX(0,cy-n); break; case 'B': cy=MIN(rows-1,cy+n); break;
    case 'C': cx=MIN(cols-1,cx+n); break; case 'D': cx=MAX(0,cx-n); break;
    case 'G': cx=MIN(cols,n)-1; break; case 'd': cy=MIN(rows,n)-1; break;
    case 'H': case 'f': cy=MIN(rows,n)-1; cx=MIN(cols,par[1]?par[1]:1)-1; break;
    case 'J': if(par[0]==0) clr(cy*cols+cx,rows*cols); else if(par[0]==1) clr(0,cy*cols+cx+1); else clr(0,rows*cols); break;
    case 'K': if(par[0]==0) clr(cy*cols+cx,cy*cols+cols); else if(par[0]==1) clr(cy*cols,cy*cols+cx+1); else clr(cy*cols,cy*cols+cols); break;
    case 'm': for(int i=0;i<=np;i++) sgr(par[i]); break;
    case 's': sx=cx; sy=cy; break; case 'u': cx=MIN(sx,cols-1); cy=MIN(sy,rows-1); break;
    }
    wrap=0; return;
  }
  switch(c){
  case 27: esc=1; return; case '\n': wrap=0; nl(); return; case '\r': cx=0; wrap=0; return; case '\b': if(cx) cx--; wrap=0; return;
  case '\t': cx=MIN(cols-1,(cx+8)&~7); return; case 7: case 0: return;
  }
  if((c&0xc0)==0x80) return;           // Second and later bytes of UTF-8
  if(c>=0x80) c='?';
  if(wrap){ cells[cy*cols+cols-1]|=0x8000; cx=0; nl(); wrap=0; }   // Top bit of the last cell in a row = goes on in the next row (used by reflow in gfx.c)
  cells[cy*cols+cx]=c|attr<<8; if(cx==cols-1) wrap=1; else cx++;
}
