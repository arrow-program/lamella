"""More memory in use than there is: python tests/swap.py [case ...]   Needs build.py --test. tcg: without the help of the processor (slow, but the same everywhere)"""
import re, sys, time, concurrent.futures as cf
from vm import VM
ACC = ("-accel", "tcg,thread=multi", "-cpu", "max") if "tcg" in sys.argv else ("-accel", "whpx", "-cpu", "host")
CASES = {"text": (1, 128, "200 t"), "mixed": (4, 128, "160 m 4"), "random": (2, 96, "120 r 2"), "same": (1, 64, "300 z"), "toomuch": (2, 96, ""), "saves": (4, 128, ""), "nodisk": (1, 96, ""), "pieces": (4, 96, "pieces")}
def one(name):
    n, mem, a = CASES[name]; o = []; t = time.time(); new = lambda img=None, **k: VM(img, mem, extra=(*ACC, "-smp", str(n)), **k); v = new(grow={"nodisk": 0, "toomuch": 150}.get(name, 600))
    def ok(m, g, i=""): o.append(("   ok   " if g else "   NG   ") + m + (f"  {i}" if i != "" else ""))
    def alive(v): r = v.run("free; seq 1 2000 | tail -1; ls /linux | head -1 | wc -l", 20); ok("the system goes on", "\n2000" in r and "Out of" not in r, r.split("\n")[1] if "\n" in r else r)
    free = lambda v: int(re.search(r"^free (\d+)", v.run("cat /dev/disk", 10), re.M)[1])
    try:
        v.boot(60)
        if a: r = v.run("swaptest " + a, 100); ok("swaptest " + a, r.endswith("0 failures") and "NG" not in r, "\n".join([""] + [x for x in r.split("\n") if "NG" in x or x[:1] == " " or "exception" in x])); alive(v)
        elif name == "toomuch":   # it cannot have that much: this program ends, and nothing else
            f0 = free(v); v.run("(while :; do sleep 0.1; done) & H=$!", 5); r = v.run("swaptest eat; echo result $?", 100); ok("asking for more than there can be", r.count("ok  ") == 2, r[:200]); ok("a program that wants too much ends", "result 0" not in r and "0 failures" not in r, r[-200:]); alive(v); r = v.run("kill -0 $H && echo there; kill $H; sync; sync", 20); ok("another program is still there", "there" in r, r); f1 = free(v); ok("the places on the disk are free again", abs(f1 - f0) < 300, f"{f0} -> {f1}")
        elif name == "nodisk":
            r = v.run("head -c 400M /dev/zero > /home/fill; rm -f /tmp/x; df / | tail -1; swaptest 110 t", 60); ok("with no room on the disk: pressed together in memory only", r.endswith("0 failures") and "NG" not in r, r[-700:]); alive(v)
        else:
            f0 = free(v); v.run("mkdir /home/w; (while [ ! -e /tmp/end ]; do sync; sleep 0.3; done) &", 10); v.run("(for n in $(seq 1 4000); do for k in 0 1 2; do seq $n $((n + 2000 + k)) > /home/w/t$k && mv /home/w/t$k /home/w/f$k; done; sleep 0.1; done) &", 10)
            r = v.run("swaptest 120 m 2", 100); ok("while files are saved all the time", r.endswith("0 failures") and "NG" not in r, r[-500:]); v.send("swaptest 150 r 2\n"); v.until("everything is right", 60); img = v.dir / "t.img"; v.p.kill(); v.p.wait()   # the power goes out while a lot is away
            w = new(img, copy=True)
            try:
                w.boot(60); ok("starts again", "damaged" not in w.run("cat /dev/disk", 10)); bad = [k for k in range(3) for x in [w.run(f"cat /home/w/f{k}", 30).split()] if not x or x != [str(y) for y in range(int(x[0]), int(x[0]) + 2001 + k)]]; ok("every file is complete", not bad, bad)
                w.run("rm -r /home/w; sync; sync", 20); f1 = free(w); ok("nothing is lost on the disk", abs(f1 - f0) < 300, f"{f0} -> {f1}")
            finally: w.close()
    except Exception as e: o.append("   NG exception " + str(e)[-900:])
    finally: v.close()
    return f"== {name}: {n} cores, {mem} MB  {time.time() - t:.0f} s\n" + "\n".join(o)
if __name__ == "__main__":
    bad = 0
    with cf.ThreadPoolExecutor(2) as ex:
        for r in ex.map(one, [a for a in sys.argv[1:] if a != "tcg"] or CASES): print(r, flush=True); bad |= "NG" in r
    sys.exit(bad)
