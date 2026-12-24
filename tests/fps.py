"""Tests of smoothness: exact short waits, drawing by apps, dragging a window, while others are busy, while quiet, setting the limit. Groups: timer app drag busy quiet limit"""
import re, sys, threading, time
from desktop import Desk
def frames(d): m = re.search(r"frames (\d+) cost (\d+)", d.v.run("desktop --stat 2>&1")); return int(m[1]), int(m[2])
def bench(d, sec=3, pre=""):
    r = d.v.run(f"{pre}fps --bench {sec}", 40); m = re.search(r"(\d+) fps, longest (\d+) us", r); return (int(m[1]), int(m[2]), r.strip()) if m else (0, 0, r)
def drag(d, sec=2.0):
    """Grabs the title bar of a window and moves it without a pause. Returns how often it was drawn in a second"""
    import struct, math; c = d.c; c.ptr(300, 32); c.ptr(300, 32, 1); a, _ = frames(d); t0 = time.time(); n = 0
    while time.time() - t0 < sec: k = time.time() - t0; c.c.sendall(struct.pack(">BBHH", 5, 1, int(300 + 120 * math.sin(k * 5)), int(132 - 100 * math.cos(k * 5)))); n += 1; time.sleep(.001)
    dt = time.time() - t0; b, cost = frames(d); c.ptr(300, 100, 1); c.ptr(300, 100); return round((b - a) / dt), cost, round(n / dt)
def timer(d):
    r = d.v.run("fps --timer", 20); L = [tuple(map(int, x)) for x in re.findall(r"wait (\d+) us: average (\d+) us", r)]; d.ok("short waits are kept", len(L) == 4 and all(w <= a < w + 2500 for w, a in L), "  ".join(f"{w}→{a}us" for w, a in L))
    t = d.v.run("a=$(busybox awk '/timer|0:/{print $2}' /proc/interrupts 2>/dev/null); i=0; while [ $i -lt 20 ]; do sleep 0.01; i=$((i+1)); done; echo done", 10); d.ok("does not stop when repeated", t.endswith("done"))
def app(d): d.start(); f, w, r = bench(d); d.ok("drawing by an app", f >= 100, r); d.same("nothing left undrawn")
def dragging(d): d.start(); f, c, n = drag(d); d.ok("drag a window", f >= 90, f"in 1 second {f} times (drawing {c}us, mouse in 1 second {n} moves sent)"); d.same("nothing left undrawn")
def busy(d):
    d.start(); [d.v.run("busybox sh -c 'while :; do :; done' &") for _ in range(2)]; f, w, r = bench(d); d.ok("even while two others are computing", f >= 60, r)
    a = [d.v.run("busybox ps -o pid,args | grep 'while [:]'")]; t = d.v.run("busybox top -bn1 2>/dev/null | head -n 8; for p in $(busybox pgrep -f 'while :'); do busybox awk '{print $1, $14}' /proc/$p/stat; done"); u = [int(x) for x in re.findall(r"^\d+ (\d+)$", t, re.M)]; d.ok("the computing does not stop either", len(u) >= 2 and min(u[:2]) > 20, u); d.v.run("busybox pkill -f 'while :'")
def quiet(d):
    d.start(); time.sleep(1); a, _ = frames(d); time.sleep(4); b, _ = frames(d); d.ok("draws nothing while idle", b - a <= 1, b - a)
def limit(d):
    d.start()
    for n in (60, 144): d.v.run(f"printf 'text 1\\ncolor 0\\nfps {n}\\nmeter 1\\n' > /home/.desktop"); d.v.run("busybox pkill desktop; sleep 0.5; desktop >/tmp/desk.log 2>&1 & sleep 1.5"); f, w, r = bench(d); d.ok(f"limit {n}", n * .8 <= f <= n * 1.03, r)
    d.v.run("fps & sleep 2"); d.shot("fps"); d.v.run("busybox pkill fps; sleep 1.5"); d.shot("fps-idle"); d.v.run("settings display & sleep 1.5"); d.shot("fps-set")
T = {"timer": timer, "app": app, "drag": dragging, "busy": busy, "quiet": quiet, "limit": limit}
if __name__ == "__main__":
    bad = 0
    for n in [x for x in sys.argv[1:] if x in T] or T:
        d = Desk("VGA")
        try: T[n](d)
        except Exception as e: d.o.append(d.why(e))
        finally: d.v.close()
        print(f"== fps {n}\n   " + "\n   ".join(d.o), flush=True); bad += any(x.startswith("NG") for x in d.o)
    sys.exit(bool(bad))
