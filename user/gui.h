// Agreement between the display server (desktop) and apps, drawing, simple widgets
#pragma once
#include "ulib.h"
#define GDIR "/tmp/.gui"
// App -> server (always 64 bytes. Pipe writes of up to 4KB are never mixed)
struct req { u32 type; int pid,serial,x,y,w,h; char text[36]; };
enum { RQ_OPEN=1, RQ_BUF, RQ_DAMAGE, RQ_TITLE, RQ_STAT, RQ_REDRAW, RQ_THEME, RQ_FRAME, RQ_HOVER, RQ_PLACE, RQ_GRAB };   // RQ_FRAME: get EV_FRAME after the next drawing to the screen  RQ_HOVER: while x=1, also get moves without a button
// For x11.c. RQ_OPEN with y=1: a window without a frame, shown after RQ_PLACE  RQ_HOVER x=2: also EV_POS, EV_LEAVE, EV_KEYUP and the wheel in steps  RQ_PLACE: put the contents at x,y with the size w,h  RQ_GRAB x=1: every mouse event goes to this window, wherever it is
// Server -> app (always 32 bytes)
struct uev { u32 type; int x,y,w,h; u32 code,mods,pad; };
// EV_WHEEL: code is the number of lines to move, already with the speed and direction of the settings
enum { EV_NONE, EV_KEY, EV_DOWN, EV_UP, EV_MOVE, EV_WHEEL, EV_SIZE, EV_CLOSE, EV_FOCUS, EV_FD, EV_TIME, EV_THEME, EV_FRAME, EV_POS, EV_LEAVE, EV_KEYUP };   // EV_POS: where the contents are on the screen  EV_KEY, EV_KEYUP: x is the scan code
struct iev { u16 type,code,mods,btn; i32 x,y; }; enum { IE_KEY=1, IE_MOVE, IE_BTN, IE_WHEEL, IE_SIZE, IE_UP };   // IE_KEY, IE_UP: x is the scan code (+0x100 with e0 in front)
enum { M_SHIFT=1, M_CTRL=2, M_ALT=4, M_WIN=8 };
enum { K_UP=0x148, K_DOWN=0x150, K_RIGHT=0x14d, K_LEFT=0x14b, K_HOME=0x147, K_END=0x14f, K_PGUP=0x149, K_PGDN=0x151, K_DEL=0x153, K_INS=0x152, K_F1=0x13b, K_F4=0x13e, K_WIN=0x15b };
struct pollfd { int fd; i16 ev,re; };
struct rect { int x,y,w,h; };
// Where to draw. px points at what is (ox,oy) on the screen, and nothing is drawn outside c
struct surf { u32 *px; int stride,ox,oy; struct rect c; };
void g_init(void); void g_fill(struct surf*,int x,int y,int w,int h,u32 col); void g_frame(struct surf*,int x,int y,int w,int h,u32 col); void g_round(struct surf*,int x,int y,int w,int h,int r,u32 col); void g_ring(struct surf*,int x,int y,int w,int h,int r,u32 col); u32 g_blend(u32 under,u32 over,int a); int g_cov(int r,int x,int y);
void g_text(struct surf*,int x,int y,const char*s,int n,u32 fg); void g_title(struct surf*,int x,int y,const char*s,u32 fg); void g_mono(struct surf*,int x,int y,const char*s,int n,u32 fg); void g_char(struct surf*,int x,int y,int c,u32 fg,u32 bg); extern int g_mode; void g_extra(const char*ttf); int g_smooth(void); int g_textw(const char*s,int n); int g_fit(const char*s,int n,int px,int*w); int r_and(struct rect a,struct rect b,struct rect*o);
// The side of the app
extern struct surf G; extern int gw,gh;
int gui_open(const char*title,int w,int h,int icon); int gui_card(int w,int h); void gui_hide(void); int gui_size(int w,int h); int gui_wait(struct uev*e,int fd,int ms); void gui_damage(int x,int y,int w,int h); void gui_title(const char*); void gui_send(struct req*); void gui_frame(void); char*clip_get(int*n); int clip_set(const char*s,int n);   // clip_*: the clipboard (kernel/clip.c). NULL = nothing there

int ui_button(struct uev*e,int x,int y,int w,int h,const char*label,int on);
// Colors are always used by the name of their role. The values are only in the table (themes) in gui.c, and tests/theme.py checks that they are readable
struct theme { u32 desk[5],            // Layers of the wallpaper (from the back)
  bar,bar_line,tab,                    // The taskbar, its edge, its buttons
  panel,card,field,line,               // Background of windows, frames in Settings, lists and text fields, dividing lines
  text,dim,                            // Text, minor text
  acc,pri,on,                          // Main color (title, selection), a chosen button, text on these two
  btn,btn_line,                        // Normal buttons and their frame
  off,off_text,edge,                   // Title of a window behind, its text, its frame
  danger,term,                         // Close and errors, background of the terminal
  i1,i2,i3; };                         // Dark, middle and light of the icons
extern struct theme T; extern int g_theme, g_big, g_fps, g_meter, g_anim, g_lines, g_natural, g_speed; extern u32 g_ink; void theme_set(int i);
enum { R_WIN=8, R_BTN=6 };             // Roundness of the corners
enum { I_APP, I_TERM, I_FILES, I_SET, I_CONSOLE, I_RESTART, I_POWER, I_DOC, I_LOGO, I_NET, I_TASKS, I_MAX }; void g_icon(struct surf*,int x,int y,int u,int kind); void g_logo(struct surf*,int x,int y,int n);   // The mark in any size
