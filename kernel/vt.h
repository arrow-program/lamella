#pragma once
// One cell = character | text color << 8 | background << 12 | goes on in the next row << 15
extern u16 *cells,*shown; extern int cols,rows,cx,cy;
void vputc(u8 c); int vt_prepare(int c,int r); void vt_commit(void); void vt_cancel(void); int vt_history(void);
