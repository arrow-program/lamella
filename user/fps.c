// fps: an app to see and measure smoothness. fps [--bench SECONDS] measures and ends. fps --timer measures how exact short waits are
#include "gui.h"
static u64 us(void){ u64 t[2]; SC(228,1,t,0,0); return t[0]*1000000+t[1]/1000; }
static int timer(void){
  static const int want[]={1000,4167,8333,16667}; for(int k=0;k<4;k++){ u64 t0=us(),w=0; for(int i=0;i<60;i++){ u64 a=us(),t[2]={0,want[k]*1000}; SC(35,t,0,0,0); a=us()-a; w=MAX(w,a); } printf("wait %d us: average %d us, longest %d us\n",want[k],(int)((us()-t0)/60),(int)w); } return 0; }
int fps(int c,char**v){
  if(c>1&&!strcmp(v[1],"--timer")) return timer(); int sec=c>2&&!strcmp(v[1],"--bench")?atoi(v[2]):0; if(gui_open("Frame rate",480,320,I_APP)) return 1;
  enum { HN=120 }; static int H[HN]; struct uev e={0}; u64 t0=us(),last=0,win=t0; int full=1,n=0,rate=0,worst=0,shown=0,all=0,mx=0; char b[64];
  for(;;){
    if(e.type==EV_CLOSE) return 0; if(e.type==EV_SIZE||e.type==EV_THEME) full=e.type==EV_SIZE?2:1;
    if(e.type==EV_FRAME||full){ u64 t=us();
      if(e.type==EV_FRAME){ if(last){ int d=t-last; memmove(H,H+1,(HN-1)*sizeof*H); H[HN-1]=d; worst=MAX(worst,d); if(all>10) mx=MAX(mx,d); } last=t; n++; all++; } if(t-win>=500000){ rate=(int)((u64)n*1000000/(t-win)); shown=worst; n=worst=0; win=t; }
      if(sec&&t-t0>=(u64)sec*1000000){ printf("%d frames in %d ms, %d fps, longest %d us\n",all,(int)((t-t0)/1000),(int)((u64)all*1000000/(t-t0)),mx); return 0; }
      g_fill(&G,0,0,gw,gh,T.panel); snprintf(b,64,"%d fps",rate); g_title(&G,20,12,b,T.text); snprintf(b,64,"longest frame %d.%d ms",shown/1000,shown%1000/100); g_text(&G,20,44,b,-1,T.dim);
      static const int hz[]={0,60,30}; int y=74,w=gw-40; for(int i=0;i<3;i++,y+=44){ // Squares moving at the same speed. The top one moves on every frame, the ones below at 60 and 30, to compare
        u64 q=hz[i]?(t-t0)/(1000000/hz[i])*(1000000/hz[i]):t-t0; int x=(int)(q*600/1000000%(u64)(2*(w-28))); if(x>w-28) x=2*(w-28)-x; g_round(&G,20,y,w,36,R_BTN,T.field); g_round(&G,24+x,y+6,24,24,R_BTN,i?T.btn_line:T.pri); g_text(&G,28,y+9,i==0?"every frame":i==1?"60 fps":"30 fps",-1,T.dim); }
      int h=gh-y-16; if(h>20){ g_round(&G,20,y,w,h,R_BTN,T.field); for(int i=0;i<HN;i++){ int k=MIN(h-6,H[i]*(h-6)/20000),x0=22+(w-4)*i/HN,x1=22+(w-4)*(i+1)/HN; g_fill(&G,x0,y+h-3-k,x1-x0,k,H[i]>17500?T.danger:T.acc); } }   // Time of each frame. The top is 20ms
      if(full==2){ struct req q={RQ_BUF}; q.w=gw; q.h=gh; gui_send(&q); } else gui_damage(0,0,gw,gh); full=0; gui_frame(); }
    gui_wait(&e,-1,-1); } }
