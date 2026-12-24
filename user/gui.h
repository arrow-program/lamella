// 画面サーバー (desktop) とアプリの約束、描画、簡単な部品
#pragma once
#include "ulib.h"
#define GDIR "/tmp/.gui"
// アプリ → サーバー (64 バイト固定。4KB 以下のパイプ書き込みは混ざらない)
struct req { u32 type; int pid,serial,x,y,w,h; char text[36]; };
enum { RQ_OPEN=1, RQ_BUF, RQ_DAMAGE, RQ_TITLE, RQ_STAT, RQ_REDRAW, RQ_THEME };
// サーバー → アプリ (32 バイト固定)
struct uev { u32 type; int x,y,w,h; u32 code,mods,pad; };
enum { EV_NONE, EV_KEY, EV_DOWN, EV_UP, EV_MOVE, EV_WHEEL, EV_SIZE, EV_CLOSE, EV_FOCUS, EV_FD, EV_TIME, EV_THEME };
struct iev { u16 type,code,mods,btn; i32 x,y; }; enum { IE_KEY=1, IE_MOVE, IE_BTN, IE_WHEEL, IE_SIZE };
enum { M_SHIFT=1, M_CTRL=2, M_ALT=4, M_WIN=8 };
enum { K_UP=0x148, K_DOWN=0x150, K_RIGHT=0x14d, K_LEFT=0x14b, K_HOME=0x147, K_END=0x14f, K_PGUP=0x149, K_PGDN=0x151, K_DEL=0x153, K_INS=0x152, K_F1=0x13b, K_F4=0x13e, K_WIN=0x15b };
struct pollfd { int fd; i16 ev,re; };
struct rect { int x,y,w,h; };
// 絵を描く先。px は画面上の (ox,oy) に当たる点を指し、c の外には描かない
struct surf { u32 *px; int stride,ox,oy; struct rect c; };
void g_init(void); void g_fill(struct surf*,int x,int y,int w,int h,u32 col); void g_frame(struct surf*,int x,int y,int w,int h,u32 col); void g_round(struct surf*,int x,int y,int w,int h,int r,u32 col); void g_ring(struct surf*,int x,int y,int w,int h,int r,u32 col); u32 g_blend(u32 under,u32 over,int a); int g_cov(int r,int x,int y);
void g_text(struct surf*,int x,int y,const char*s,int n,u32 fg); void g_title(struct surf*,int x,int y,const char*s,u32 fg); void g_char(struct surf*,int x,int y,int c,u32 fg,u32 bg); extern int g_mode; int g_smooth(void); int g_textw(const char*s,int n); int g_fit(const char*s,int n,int px,int*w); int r_and(struct rect a,struct rect b,struct rect*o);
// アプリ側
extern struct surf G; extern int gw,gh;
int gui_open(const char*title,int w,int h,int icon); int gui_wait(struct uev*e,int fd,int ms); void gui_damage(int x,int y,int w,int h); void gui_title(const char*); void gui_send(struct req*);
int ui_button(struct uev*e,int x,int y,int w,int h,const char*label,int on);
// 色はすべて役割の名前で使う。値は gui.c の表 (themes) だけにあり、tests/theme.py が読みやすさを確かめる
struct theme { u32 desk[5],            // 壁紙の層 (奥から)
  bar,bar_line,tab,                    // 下の帯、その境目、帯のボタン
  panel,card,field,line,               // 窓の地、設定の枠、一覧や入力欄、区切り線
  text,dim,                            // 文字、補助の文字
  acc,pri,on,                          // 基調色 (題名・選択)、選ばれているボタン、その 2 つの上の文字
  btn,btn_line,                        // ふつうのボタンと枠
  off,off_text,edge,                   // 後ろの窓の題名、その文字、その枠
  danger,term,                         // 閉じる・誤り、端末の地
  i1,i2,i3; };                         // アイコンの濃・中・淡
extern struct theme T; extern int g_theme, g_big; extern u32 g_ink; void theme_set(int i);
enum { R_WIN=8, R_BTN=6 };             // 角の丸み
enum { I_APP, I_TERM, I_FILES, I_SET, I_CONSOLE, I_RESTART, I_POWER, I_DOC, I_LOGO, I_NET, I_MAX }; void g_icon(struct surf*,int x,int y,int u,int kind);
