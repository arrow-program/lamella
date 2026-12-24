"""Compares the screen of each graphics card with that of the standard VGA, dot by dot, in every size: text, the desktop, and a window that is moved"""
import concurrent.futures as cf, sys, time
from vm import VM, R
SIZES = [(320, 200), (640, 480), (800, 600), (1016, 600), (1024, 768), (1280, 720), (1280, 1024), (1360, 768)]; CARDS = ["VGA", "cirrus-vga", "qxl-vga"]
def ppm(v):
    f = v.dir / "s.ppm"; v.mon(f"screendump {f.as_posix()}"); time.sleep(.25); b = f.read_bytes(); a = b.split(b"\n", 3); w, h = map(int, a[1].split()); return w, h, a[3]
def go(card):
    v = VM(R / "build/lamella.img", 128, extra=("-nodefaults", "-vga", "none", "-device", card)); o = {}
    try:
        v.boot(40)
        for w, h in SIZES:
            r = v.run(f"display {w}x{h}; echo rc=$?"); v.send("clear; ls -l /; for i in 1 2 3 4 5 6 7; do echo -e \"\\033[3${i}mcolour \\033[4${i}m $i \\033[0m\"; done\n"); time.sleep(.6); o[w, h, "text"] = ppm(v) if "rc=0" in r else r; v.run("true")
        for w, h in SIZES[2:]:
            v.run(f"desktop {w}x{h} > /dev/null 2>&1 &"); time.sleep(1.3); o[w, h, "desktop"] = ppm(v); v.mon("sendkey meta_l"); time.sleep(.4); o[w, h, "menu"] = ppm(v); v.run("busybox killall desktop; sleep 0.3")
        o["bad"] = v.run("display 1600x1200; echo rc=$?; display 800x600; echo rc=$?")
    except Exception as e: o["error"] = repr(e)[-600:]
    finally: v.close()
    return o
def cut(p):   # without the clock at the bottom right
    w, h, d = p; return [d[y * w * 3:(y * w + (w - 130 if y >= h - 40 else w)) * 3] for y in range(h)]
with cf.ThreadPoolExecutor(3) as ex: A = dict(zip(CARDS, ex.map(go, CARDS)))
bad = 0
for c in CARDS[1:]:
    print("==", c, A[c].get("error", ""), A[c].get("bad", "").replace("\n", " | ")); bad += "error" in A[c]
    for k, p in A["VGA"].items():
        if not isinstance(k, tuple): continue
        q = A[c].get(k); g = isinstance(p, tuple) and isinstance(q, tuple) and q[:2] == p[:2] == k[:2] and cut(p) == cut(q); n = sum(a != b for a, b in zip(cut(p), cut(q))) if isinstance(p, tuple) and isinstance(q, tuple) and p[:2] == q[:2] else (q if not isinstance(q, tuple) else q[:2]); bad += not g; print("  ", "ok  " if g else "NG  ", "%dx%d %s" % k, "" if g else f"lines that differ: {n}")
if "-k" in sys.argv:
    import pickle; (R / "build/cards.pkl").write_bytes(pickle.dumps(A))
sys.exit(bool(bad))
