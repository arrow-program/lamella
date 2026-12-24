"""Tests of the terminal (kernel/vt.c). Sends random commands to it and to a model terminal in Python, and compares the screens"""
import ctypes, os, pathlib, random, subprocess, sys, time
R = pathlib.Path(__file__).resolve().parent.parent; BIN = pathlib.Path(os.environ.get("MINGW", "C:/msys64/mingw64/bin")); os.environ["PATH"] = f"{BIN}{os.pathsep}{os.environ['PATH']}"
(R / "build/vthost.c").write_text('#define VT_USER\n#include "ulib.h"\n#undef VT_USER\nextern void*malloc_(u64); static u16 pool[1<<20]; static u64 at;\n#define VT_HOST\n#define PGUP(x) (((u64)(x)+4095)&~4095ULL)\n' + (R / "kernel/vt.c").read_text(encoding="utf8").split("#include \"vt.h\"", 1)[1].join(['static u16*vt_alloc(u64 n){ if(at+n*2048>(1<<20)) at=0; u16*p=pool+at; at+=n*2048; return p; } static void vt_free(u16*p,u64 n){}\n#include "../kernel/vt.h"', ""]) + "\nvoid feed(const u8*p,int n){ while(n--) vputc(*p++); } int gx(void){return cx;} int gy(void){return cy;} void dump(u16*o){ memcpy(o,cells,(u64)rows*cols*2); }\n", encoding="utf8")
subprocess.run(["gcc", "-std=gnu11", "-O2", "-fno-builtin", "-w", "-shared", "-Wl,--export-all-symbols", f"-I{R / 'user'}", "-o", R / "build/vthost.dll", R / "build/vthost.c"], check=True); C = ctypes.CDLL(str(R / "build/vthost.dll")); bad = 0
def ok(n, g, i=""):
    global bad; bad += not g; print("ok   " if g else "NG   ", n, i)
W, H = 80, 25
def screen(): b = (ctypes.c_ushort * (W * H))(); C.dump(b); return ["".join(chr(b[y * W + x] & 255) for x in range(W)) for y in range(H)], (C.gx(), C.gy())
def feed(s): s = s.encode() if isinstance(s, str) else s; C.feed(s, len(s))
class Ref:   # the model: a terminal with delayed wrapping and a scrolling region
    def __init__(s): s.g = [[" "] * W for _ in range(H)]; s.x = s.y = 0; s.t, s.b, s.w = 0, H - 1, False
    def up(s, a, b, n):
        for _ in range(min(n, b - a + 1)): s.g[a:b + 1] = s.g[a + 1:b + 1] + [[" "] * W]
    def down(s, a, b, n):
        for _ in range(min(n, b - a + 1)): s.g[a:b + 1] = [[" "] * W] + s.g[a:b]
    def nl(s):
        if s.y == s.b: s.up(s.t, s.b, 1)
        elif s.y < H - 1: s.y += 1
    def put(s, c):
        if s.w: s.x = 0; s.nl(); s.w = False
        s.g[s.y][s.x] = c
        if s.x == W - 1: s.w = True
        else: s.x += 1
    def do(s, o, n):
        if o == "text":
            for c in n: s.put(c)
            return n
        s.w = False; r = s.g[s.y]; k = max(n, 1) if isinstance(n, int) else 1
        if o == "\n": s.nl(); return "\n"
        if o == "\r": s.x = 0; return "\r"
        if o == "\x1bM": s.down(s.t, s.b, 1) if s.y == s.t else setattr(s, "y", max(0, s.y - 1)); return o
        if o == "H": y, x = n; s.y, s.x = min(y, H) - 1, min(x, W) - 1; return f"\x1b[{y};{x}H"
        if o == "r":
            a, b = n; b = min(b, H)
            if a < b: s.t, s.b, s.x, s.y = a - 1, b - 1, 0, 0
            return f"\x1b[{a};{b}r"
        if o in "LM" and s.t <= s.y <= s.b: (s.down if o == "L" else s.up)(s.y, s.b, k)
        if o == "S": s.up(s.t, s.b, k)
        if o == "T": s.down(s.t, s.b, k)
        if o == "@": s.g[s.y] = (r[:s.x] + [" "] * k + r[s.x:])[:W]
        if o == "P": s.g[s.y] = (r[:s.x] + r[s.x + k:] + [" "] * W)[:W]
        if o == "X": s.g[s.y] = (r[:s.x] + [" "] * min(k, W - s.x) + r[s.x + k:])[:W]
        if o == "K": s.g[s.y] = r[:s.x] + [" "] * (W - s.x) if n == 0 else [" "] * (s.x + 1) + r[s.x + 1:] if n == 1 else [" "] * W
        if o == "A": s.y = max(0, s.y - k)
        if o == "B": s.y = min(H - 1, s.y + k)
        if o == "C": s.x = min(W - 1, s.x + k)
        if o == "D": s.x = max(0, s.x - k)
        return f"\x1b[{n or ''}{o}"
r = random.Random(3); t0 = time.time(); n = 0; good = True
while time.time() - t0 < 6 and good:
    feed("\x1bc"); v = Ref(); log = []
    for _ in range(120):
        o = r.choice(["text"] * 6 + ["\n", "\n", "\r", "\x1bM", "H", "H", "r"] + list("LMSTPX@KABCD")); a = "".join(r.choices("abcXYZ 019", k=r.choice([1, 5, 30, 100]))) if o == "text" else (r.randrange(1, 28), r.randrange(1, 90)) if o == "H" else (r.randrange(1, 20), r.randrange(1, 28)) if o == "r" else r.randrange(3) if o == "K" else r.choice([0, 1, 2, 5, 40]); s = v.do(o, a); log.append(s); feed(s); n += 1
    g, c = screen(); good = g == ["".join(x) for x in v.g] and c == (v.x, v.y)
ok("random commands", good, f"{n} packets" if good else repr("".join(log))[-300:])
feed("\x1bc" + "│─┌┐└┘├┤┬┴┼█▀▄•…–’é\u0301\u3042\u6f22X"); g, c = screen(); ok("lines, symbols and wide characters", g[0].startswith("\xb3\xc4\xda\xbf\xc0\xd9\xc3\xb4\xc2\xc1\xc5\xdb\xdf\xdc\xf9.-'e????X"), repr(g[0][:26])); feed("\x1bc\x1b[11m\xc4".encode("latin1") + b"\x1b[10m\x0f\x0eA"); ok("the other character set", screen()[0][0].startswith("\xc4A"))
def color(s): feed("\x1bc" + s + "x"); b = (ctypes.c_ushort * (W * H))(); C.dump(b); return b[0] >> 8 & 0x7f
ok("256 colors and 24-bit colors", [color(s) for s in ("\x1b[38;5;1m", "\x1b[38;5;196m", "\x1b[48;5;21m", "\x1b[38;2;0;255;0m", "\x1b[1;38;5;208;44m", "\x1b[38;5;240m")] == [4, 12, 0x17, 10, 0x1c, 8], [hex(color(s)) for s in ("\x1b[38;5;1m", "\x1b[38;5;196m", "\x1b[48;5;21m", "\x1b[38;2;0;255;0m", "\x1b[1;38;5;208;44m", "\x1b[38;5;240m")])
t0 = time.time(); m = 0
while time.time() - t0 < 5: feed(bytes(r.choice([27, 91, 59, 63, r.randrange(48, 58), r.randrange(48, 58), r.randrange(64, 127), r.randrange(256)]) for _ in range(4000))); c = screen()[1]; m += 4000; assert 0 <= c[0] < W and 0 <= c[1] < H
ok("no crash on random bytes", True, f"{m} bytes"); print("failed", bad); sys.exit(bool(bad))
