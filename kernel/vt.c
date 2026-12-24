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
int cx,cy; static int attr=0x07,bold,esc,par[16],np,priv,sx,sy,wrap,st,sb=24,ins,alt,un; static u32 uc;   // st,sb: rows that scroll  ins: insert while writing  uc,un: UTF-8 character read so far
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
void vt_commit(void){ if(gbuf!=grid0) vt_free(gbuf,gpn); gbuf=N.g; gpn=N.pn; hcap=HIST; cols=N.c; rows=N.r; cells=gbuf+N.top*cols; shown=gbuf+(rows+HIST)*cols; cx=N.x; cy=N.y; wrap=0; st=0; sb=rows-1; }   // shown is 0 = draw everything again
int vt_history(void){ return (cells-gbuf)/cols; }
static void clr(int a,int b){ for(int i=a;i<b;i++) cells[i]=' '|attr<<8; }
static void shift(int a,int b,int n){   // Moves rows a to b up by n (down if negative)
  int h=b-a+1,k=n<0?-n:n; if(h<=0||!k) return; k=MIN(k,h); if(n>0) memmove(cells+a*cols,cells+(a+k)*cols,(h-k)*(u64)cols*2),clr((b+1-k)*cols,(b+1)*cols); else memmove(cells+(a+k)*cols,cells+a*cols,(h-k)*(u64)cols*2),clr(a*cols,(a+k)*cols); }
static void nl(void){ if(cy==sb&&(st||sb<rows-1)){ shift(st,sb,1); return; } if(cy==rows-1&&sb<rows-1) return; if(++cy>=rows){ grid_scroll(); cy=rows-1; clr(cy*cols,rows*cols); } }
static void sgr(int p){
  static const u8 m[8]={0,4,2,6,1,5,3,7}; int f=attr&15,b=attr>>4;
  if(p==0) f=7,b=0,bold=0; else if(p==1) bold=8; else if(p==22) bold=0; else if(p==7){ int t=f&7; f=b; b=t; }
  else if(p==27){ int t=f&7; f=b; b=t; }
  else if(p>=30&&p<38) f=m[p-30]; else if(p==39) f=7; else if(p>=40&&p<48) b=m[p-40]; else if(p==49) b=0; else if(p>=90&&p<98) f=m[p-90]|8;
  attr=(b&7)<<4|(f|bold);
  if(!bold&&p<90) attr&=~8;
}
static int near(int r,int g,int b){ int m=MAX(r,MAX(g,b)); if(m<50) return 0; if(m-MIN(r,MIN(g,b))<40) return m>200?15:m>120?7:8; int k=(r>m*3/5?4:0)|(g>m*3/5?2:0)|(b>m*3/5?1:0); return k|(m>200?8:0); }   // The nearest of 16 colors
static void sgrs(void){   // 256 colors (38;5;n) and 24-bit colors (38;2;r;g;b) become the nearest color
  for(int i=0;i<=np;i++){ int p=par[i]; if(p!=38&&p!=48){ if(p==10||p==11) alt=p==11; else sgr(p); continue; } int k; static const u8 m[8]={0,4,2,6,1,5,3,7}; if(par[i+1]==5&&i+2<=np){ int n=par[i+2]&255; i+=2; k=n<16?m[n&7]|(n&8):n>231?near((n-232)*10+8,(n-232)*10+8,(n-232)*10+8):near((n-16)/36*51,(n-16)/6%6*51,(n-16)%6*51); } else if(par[i+1]==2&&i+4<=np){ k=near(par[i+2],par[i+3],par[i+4]); i+=4; } else return; attr=p==38?(attr&0x70)|k:(attr&15)|(k&7)<<4; } }
// Turns a character number into the 1 byte used on the screen (ASCII, and CP437 for lines and blocks). 0=write nothing
static int glyph_of(u32 u){
  if(u<128) return u; if(u>=0x2500&&u<0x2580){ static const u8 s[][2]={{0,12},{2,3},{4,12},{6,3},{8,12},{10,3},{12,10},{16,6},{20,9},{24,5},{28,11},{36,7},{44,14},{52,13},{60,15},{0x4c,12},{0x4e,3},{0x50,12},{0x51,3},{0x52,10},{0x55,6},{0x58,9},{0x5b,5},{0x5e,11},{0x61,7},{0x64,14},{0x67,13},{0x6a,15},{0x6d,10},{0x6e,6},{0x6f,5},{0x70,9},{0x71,15},{0x74,12},{0x75,3},{0x76,12},{0x77,3},{0x78,12},{0x79,3},{0x7a,12},{0x7b,3},{0x7c,12},{0x7d,3},{0x7e,12},{0x7f,3}},t[]={0,0xb3,0xb3,0xb3,0xc4,0xd9,0xbf,0xb4,0xc4,0xc0,0xda,0xc3,0xc4,0xc1,0xc2,0xc5}; int k=0; while(k+1<(int)(sizeof s/2)&&s[k+1][0]<=(int)(u-0x2500)) k++; return t[s[k][1]]; }
  if(u>=0xc0&&u<0x100) return "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPBaaaaaaaceeeeiiiidnooooo/ouuuuypy"[u-0xc0]; static const struct { u16 u; u8 c; } m[]={{0x2580,0xdf},{0x2584,0xdc},{0x2588,0xdb},{0x258c,0xdd},{0x2590,0xde},{0x2591,0xb0},{0x2592,0xb1},{0x2593,0xb2},{0xa0,' '},{0xa9,'c'},{0xb0,'o'},{0xb7,0xf9},{0x2010,'-'},{0x2011,'-'},{0x2012,'-'},{0x2013,'-'},{0x2014,'-'},{0x2212,'-'},{0x2018,'\''},{0x2019,'\''},{0x201c,'"'},{0x201d,'"'},{0x2022,0xf9},{0x25cf,0xf9},{0x2026,'.'},{0x2190,'<'},{0x2191,'^'},{0x2192,'>'},{0x2193,'v'},{0x25b2,'^'},{0x25b6,'>'},{0x25ba,'>'},{0x25bc,'v'},{0x25c0,'<'},{0x2713,'v'},{0x2714,'v'},{0x2717,'x'},{0x2718,'x'}}; for(int k=0;k<(int)(sizeof m/sizeof*m);k++) if(m[k].u==u) return m[k].c;
  if((u>=0x300&&u<0x370)||(u>=0x200b&&u<0x2010)||(u>=0xfe00&&u<0xfe10)||u==0xfeff) return 0; return '?'; }
static int wide(u32 u){ return u>=0x1100&&(u<0x1160||(u>=0x2e80&&u<0xa4d0&&u!=0x303f)||(u>=0xac00&&u<0xd7a4)||(u>=0xf900&&u<0xfb00)||(u>=0xfe30&&u<0xfe70)||(u>=0xff00&&u<0xff61)||(u>=0xffe0&&u<0xffe7)||(u>=0x1f300&&u<0x1f650)||(u>=0x1f900&&u<0x1fa00)||(u>=0x20000&&u<0x3fffe)); }
static void put(int c){
  if(wrap){ cells[cy*cols+cols-1]|=0x8000; cx=0; nl(); wrap=0; }   // Top bit of the last cell in a row = goes on in the next row (used by reflow in gfx.c)
  if(ins&&cx<cols-1) memmove(cells+cy*cols+cx+1,cells+cy*cols+cx,(cols-1-cx)*2); cells[cy*cols+cx]=c|attr<<8; if(cx==cols-1) wrap=1; else cx++; }
void vputc(u8 c){
  if(esc==1){ if(c=='['){ esc=2; np=0; priv=0; memset(par,0,sizeof par); return; } if(c=='c'){ attr=7; cx=cy=st=ins=alt=0; sb=rows-1; clr(0,rows*cols); } else if(c=='M'){ if(cy==st) shift(st,sb,-1); else if(cy) cy--; } else if(c=='D') nl(); else if(c=='E') cx=0,nl(); else if(c=='7') sx=cx,sy=cy; else if(c=='8') cx=MIN(sx,cols-1),cy=MIN(sy,rows-1); wrap=0; esc=(c=='('||c==')')?3:0; return; }
  if(esc==3){ esc=0; return; }
  if(esc==2){
    if(c>='0'&&c<='9'){ par[np]=par[np]*10+c-'0'; return; }
    if(c==';'){ if(np<15) np++; return; }
    if(c=='?'){ priv=1; return; }
    if(c<0x40) return;
    esc=0; int n=par[0]?par[0]:1; if(priv) return;
    switch(c){
    case 'A': cy=MAX(0,cy-n); break; case 'B': cy=MIN(rows-1,cy+n); break;
    case 'C': cx=MIN(cols-1,cx+n); break; case 'D': cx=MAX(0,cx-n); break;
    case 'E': cx=0; cy=MIN(rows-1,cy+n); break; case 'F': cx=0; cy=MAX(0,cy-n); break; case 'e': cy=MIN(rows-1,cy+n); break; case 'a': cx=MIN(cols-1,cx+n); break;
    case 'L': if(cy>=st&&cy<=sb) shift(cy,sb,-n); break; case 'M': if(cy>=st&&cy<=sb) shift(cy,sb,n); break; case 'S': shift(st,sb,n); break; case 'T': shift(st,sb,-n); break;
    case '@': case 'P': case 'X': { u16*r=cells+cy*cols; n=MIN(n,cols-cx); if(c=='P') memmove(r+cx,r+cx+n,(cols-cx-n)*2),clr(cy*cols+cols-n,cy*cols+cols); else { if(c=='@') memmove(r+cx+n,r+cx,(cols-cx-n)*2); clr(cy*cols+cx,cy*cols+cx+n); } break; }
    case 'r': { int a=n-1,b=MIN(rows,np&&par[1]?par[1]:rows)-1; if(a<b) st=a,sb=b,cx=cy=0; break; } case 'h': case 'l': if(par[0]==4) ins=c=='h'; break;
    case '`': case 'G': cx=MIN(cols,n)-1; break; case 'd': cy=MIN(rows,n)-1; break;
    case 'H': case 'f': cy=MIN(rows,n)-1; cx=MIN(cols,par[1]?par[1]:1)-1; break;
    case 'J': if(par[0]==0) clr(cy*cols+cx,rows*cols); else if(par[0]==1) clr(0,cy*cols+cx+1); else clr(0,rows*cols); break;
    case 'K': if(par[0]==0) clr(cy*cols+cx,cy*cols+cols); else if(par[0]==1) clr(cy*cols,cy*cols+cx+1); else clr(cy*cols,cy*cols+cols); break;
    case 'm': sgrs(); break;
    case 's': sx=cx; sy=cy; break; case 'u': cx=MIN(sx,cols-1); cy=MIN(sy,rows-1); break;
    }
    wrap=0; return;
  }
  switch(c){
  case 27: esc=1; return; case '\n': wrap=0; nl(); return; case '\r': cx=0; wrap=0; return; case '\b': if(cx) cx--; wrap=0; return;
  case '\t': cx=MIN(cols-1,(cx+8)&~7); return; case 7: case 0: return;
  }
  if(c<32||c==127) return;             // Control characters that are not used, such as switching character sets (^N ^O)
  if(alt&&c>=0x80&&!un){ put(c); return; }     // The other character set of the Linux terminal (CP437)
  if((c&0xc0)==0x80){ if(!un) return; uc=uc<<6|(c&63); if(--un) return; int g=glyph_of(uc),w=wide(uc)+1; if(!g) return; if(w==2&&cx==cols-1) put(' '); put(g); if(w==2) put(g); return; }
  if(c>=0xc0){ un=c>=0xf0?3:c>=0xe0?2:1; uc=c&(0x3f>>un); return; } un=0; put(c);
}
