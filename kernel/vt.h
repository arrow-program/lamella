#pragma once
// One cell = character | text color << 8 | background << 12 | goes on in the next row << 15
extern u16 *cells,*shown; extern int cols,rows,cx,cy;
void vputc(u8 c); int vt_prepare(int c,int r); void vt_commit(void); void vt_cancel(void); int vt_history(void);
// Dots in row y (0-15) of lines and blocks (numbers of CP437). The highest bit is on the left. -1 = not one of them
static inline int box_row(int c,int y){
  static const u8 d[]={0xb3,3,0xc4,12,0xda,10,0xbf,6,0xc0,9,0xd9,5,0xc3,11,0xb4,7,0xc2,14,0xc1,13,0xc5,15}; if(c<0xb0) return -1; for(int k=0;k<22;k+=2) if(d[k]==c){ int b=d[k+1]; return ((b&1)&&y<8?0x10:0)|((b&2)&&y>=7?0x10:0)|(y==7?((b&4)?0xf0:0)|((b&8)?0x1f:0):0); }
  switch(c){ case 0xdb: return 0xff; case 0xdf: return y<8?0xff:0; case 0xdc: return y>=8?0xff:0; case 0xdd: return 0xf0; case 0xde: return 0x0f; case 0xb0: return y&1?0x22:0x88; case 0xb1: return y&1?0x55:0xaa; case 0xb2: return y&1?0xdd:0x77; case 0xf9: return y>5&&y<10?0x3c:0; } return -1; }
