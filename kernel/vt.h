#pragma once
// マス 1 つ = 文字 | 文字色 << 8 | 背景色 << 12 | 次の行へ続く印 << 15
extern u16 *cells,*shown; extern int cols,rows,cx,cy;
void vputc(u8 c); int vt_prepare(int c,int r); void vt_commit(void); void vt_cancel(void); int vt_history(void);
