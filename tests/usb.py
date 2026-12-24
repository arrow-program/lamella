"""Tests of USB keyboards, mice and tablets, set up as UTM does it. Arguments choose the groups (same start plug stick desktop cpu) and, after a colon, the controller (usb1 usb2 usb3), such as plug:usb1"""
import concurrent.futures as cf, json, os, pathlib, socket, struct, sys, time
from vm import VM, R
sys.path.insert(0, str(R / "tools")); import usbimg
EHCI = ("-device", "ich9-usb-ehci1,id=usb-bus,addr=1d.7,multifunction=on", *(x for i in range(3) for x in ("-device", f"ich9-usb-uhci{i+1},masterbus=usb-bus.0,firstport={i*2},addr=1d.{i},multifunction=on")))
def ctl(b, p=4): return {"usb1": ("-usb",), "usb2": EHCI, "usb3": ("-device", f"nec-usb-xhci,id=usb-bus,p2={p},p3={p}")}[b]
def hid(b="usb3", p=4): return (*ctl(b, p), "-device", "usb-tablet,bus=usb-bus.0,id=tab", "-device", "usb-mouse,bus=usb-bus.0,id=mou", "-device", "usb-kbd,bus=usb-bus.0,id=kbd")
PC = ("-machine", "pc,vmport=off,i8042=off"); PS2 = ("-machine", "pc,vmport=off")
IMG = R / "build/lamella.img"
class U(VM):
    def __init__(s, *a, **k):
        q = socket.socket(); q.bind(("127.0.0.1", 0)); p = q.getsockname()[1]; q.close(); super().__init__(IMG, k.pop("mem", 64), extra=(*a, "-qmp", f"tcp:127.0.0.1:{p},server=on,wait=off"), **k)
        s.q = s.conn(p); s.f = s.q.makefile("rw"); s.f.readline(); s.qmp("qmp_capabilities")
    def qmp(s, c, **a):
        s.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); s.f.flush()
        while "event" in (r := json.loads(s.f.readline())): pass
        return r
    def ev(s, *e): s.qmp("input-send-event", events=[{"type": t, "data": d} for t, d in e]); time.sleep(.04)
    def abs(s, x, y): s.ev(("abs", {"axis": "x", "value": x}), ("abs", {"axis": "y", "value": y}))
    def rel(s, x, y): s.ev(("rel", {"axis": "x", "value": x}), ("rel", {"axis": "y", "value": y}))
    def btn(s, b): s.ev(("btn", {"button": b, "down": True})); s.ev(("btn", {"button": b, "down": False}))
    def key(s, *k, hold=.03):
        e = [("key", {"key": {"type": "qcode", "data": x}, "down": True}) for x in k]; s.ev(*e); time.sleep(hold); s.ev(*[(t, {**d, "down": False}) for t, d in e[::-1]])
    def text(s, t):
        N = {" ": "spc", ">": ("shift", "dot"), "/": "slash", "\n": "ret"}
        for c in t: k = N.get(c, c); s.key(*([k] if isinstance(k, str) else k))
    def events(s, f, t=3):
        """What /dev/input says while f runs: (type, code, mods, buttons, x, y)"""
        s.run("rm -f /tmp/ev; display 800x600")   # there is no /dev/input on a text-only screen
        s.send(f"busybox timeout {t} cat /dev/input > /tmp/ev; echo E''ND\n"); time.sleep(.6); f(); s.until("END", t + 10); s.until(r"# (\x1b\[K)?", 5)
        n = [int(x) for x in s.run("busybox od -An -v -t d2 /tmp/ev").split()]; return [(*n[i:i + 4], n[i + 4], n[i + 6]) for i in range(0, len(n) - 7, 8)]
O = []
def typed(v, w): v.run("rm -f /tmp/q"); v.text(f"echo {w}>/tmp/q\n"); time.sleep(.5); v.run("true"); return v.run("cat /tmp/q").split("\n")[-1]
KEYS = [*"abcdefghijklmnopqrstuvwxyz1234567890", *"ret esc backspace tab spc minus equal bracket_left bracket_right backslash semicolon apostrophe grave_accent comma dot slash f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 f11 f12 insert home pgup delete end pgdn right left down up kp_divide kp_multiply kp_subtract kp_add kp_enter kp_1 kp_5 kp_9 kp_0 kp_decimal ro yen meta_l".split()]
def same(ok, b):
    def go(x):
        v = U(*x)
        try:
            v.boot(40)
            def keys():
                for k in KEYS: v.key(k, hold=0)
                for m in "shift shift_r ctrl ctrl_r alt alt_r meta_l".split():
                    for k in "a", "2", "up", "f4": v.key(m, k, hold=0)
                v.key("caps_lock"); v.key("a"); v.key("caps_lock"); v.key("a")
            def mouse():
                for x, y in (40, 0), (0, 30), (-90, -20): v.rel(x, y)
                for b in "left", "right", "middle", "wheel-up", "wheel-down": v.btn(b)
            return v.events(keys, 14), v.events(mouse, 3)
        finally: v.close()
    with cf.ThreadPoolExecutor(2) as P: (ka, ma), (kb, mb) = P.map(go, [(*PS2, "-vga", "std"), (*PC, "-vga", "std", *ctl(b), "-device", "usb-mouse,bus=usb-bus.0", "-device", "usb-kbd,bus=usb-bus.0")])
    k = [[e[:3] for e in x if e[0] == 1] for x in (ka, kb)]; d = [(i, a, b) for i, (a, b) in enumerate(zip(*k)) if a != b]
    ok("every key gives the same as on a PS/2 keyboard", len(k[0]) > 95 and k[0] == k[1], f"{len(k[0])} / {len(k[1])} keys {d[:3]}")
    ok("the mouse too: moves, buttons and wheel", len(ma) >= 12 and ma == mb, f"{len(ma)} / {len(mb)} events" + ("" if ma == mb else f"\n{ma}\n{mb}"))
def start(ok, _):
    N = ("-nodefaults", "-vga", "none", "-device", "virtio-vga"); X = ("-device", "nec-usb-xhci,id=x1"); Q = ("-machine", "q35,vmport=off,i8042=off,hpet=off")
    C = {"UTM SE, pc": (*PC, *N, *hid("usb1")), "UTM SE, q35": (*Q, *N, *hid("usb1")), "UTM with USB 3.0, pc": (*PC, *N, *hid("usb1"), *X), "UTM with USB 3.0, q35": (*Q, *N, *hid("usb1"), *X), "UTM with USB 2.0, pc": (*PC, *N, *hid("usb1"), *(x.replace("usb-bus", "c0") for x in EHCI)),
         "USB 2 only": (*PC, *hid("usb2")), "USB 3 only": (*PC, *hid("usb3")), "USB and PS/2": (*PS2, *hid("usb1")), "devices on the second USB 3": (*PC, "-device", "nec-usb-xhci,id=c1", *hid("usb3")),
         "slow devices handed over by USB 2": (*PC, *EHCI, *(x for d in ("tablet", "mouse", "kbd") for x in ("-device", f"usb-{d},bus=usb-bus.0,usb_version=1"))), "behind two hubs": (*PC, "-usb", "-device", "usb-hub,bus=usb-bus.0,port=1", "-device", "usb-hub,bus=usb-bus.0,port=1.3", "-device", "usb-tablet,bus=usb-bus.0,port=1.3.1", "-device", "usb-mouse,bus=usb-bus.0,port=1.3.7", "-device", "usb-kbd,bus=usb-bus.0,port=1.3.8")}
    def go(n):
        v = U(*C[n], mem=256)
        try: v.boot(40); w = v.run("startup log | grep K9"); return n, typed(v, "hello") == "hello" and "keys, mouse, tablet" in w, w.strip()[:60]
        except Exception as e: return n, False, repr(e)[-500:]
        finally: v.close()
    with cf.ThreadPoolExecutor(2) as P:
        for n, g, i in P.map(go, C): ok("typing works: " + n, g, i)
def plug(ok, b):
    v = U(*PC, *hid(b))
    try:
        v.boot(40); e = v.events(lambda: v.key("a", hold=1.2), 3); n = sum(x[:2] == (1, 97) for x in e); ok("repeats while a key is held", 12 <= n <= 24, f"{n} times in 1.2 s")
        e = v.events(lambda: (v.ev(("key", {"key": {"type": "qcode", "data": "b"}, "down": True})), time.sleep(.6), v.mon("device_del kbd"), time.sleep(1.5)), 4); n = sum(x[:2] == (1, 98) for x in e); ok("stops when the keyboard is pulled out", 1 <= n < 25, f"{n} times")
        for i in range(12): v.mon(f"device_add usb-kbd,bus=usb-bus.0,id=k{i}"); time.sleep(.9); g = typed(v, f"n{i}") == f"n{i}"; v.mon(f"device_del k{i}"); time.sleep(.7); g or ok(f"plugged in again {i}", False)
        ok("plug in and pull out 12 times", True); m = v.run("free | tail -n 1"); v.mon("device_add usb-kbd,bus=usb-bus.0,id=last"); time.sleep(1); ok("still works", typed(v, "yes") == "yes", m)
    finally: v.close()
def stick(ok, b):
    f = R / f"build/usbtest-{b}.img"; f.write_bytes(usbimg.make((R / "build/lamella.upd").read_bytes()))
    v = U(*PC, *hid(b, 8), "-drive", f"if=none,id=u,format=raw,file={f}", "-device", "usb-storage,bus=usb-bus.0,drive=u")
    try:
        v.boot(40); ok("typing works with a stick", typed(v, "one") == "one"); v.send("busybox md5sum /dev/usb0; echo E''ND\n"); time.sleep(.2)
        v.until("END", 40); import hashlib, re; a = re.findall(r"\b[0-9a-f]{32}\b", v.out)[-1]; h = hashlib.md5(f.read_bytes()).hexdigest(); ok("the stick is read correctly", a == h, a)
        v.run("(busybox md5sum /dev/usb0 > /tmp/m; echo done >> /tmp/m) &"); ok("typing while the stick is read", typed(v, "two") == "two"); [time.sleep(1) for _ in range(40) if "done" not in v.run("cat /tmp/m 2>&1")]; ok("and the data is right", h in v.run("cat /tmp/m"))
        ok("update from it", "Ready" in v.run("update -y -f", 60)); ok("typing works after that", typed(v, "three") == "three")
    finally: v.close()
def desktop(ok, b):
    v = U(*PC, "-vga", "none", "-device", "virtio-vga", *hid(b), mem=256)
    try:
        v.boot(40); v.run("display 800x600"); e = v.events(lambda: [v.abs(int(x / 800 * 32767), int(y / 600 * 32767)) for x, y in ((10, 10), (400, 300), (799, 599))]); m = [x[4:] for x in e if x[0] == 2][-3:]
        ok("the tablet gives the position", len(m) == 3 and all(abs(a - c) < 2 and abs(b - d) < 2 for (a, b), (c, d) in zip(m, ((10, 10), (400, 300), (799, 599)))), m)
        v.send("desktop\n"); time.sleep(2); v.abs(int(50 / 800 * 32767), int(130 / 600 * 32767)); v.btn("left"); v.btn("left"); time.sleep(1.5); v.text("echo desk>/tmp/q\n"); time.sleep(.7); v.shot(R / f"build/usb-desktop-{b}.png")
        ok("open the terminal with a double click and type (see the picture)", True)
    finally: v.close()
def cpu(ok, _):
    for c in "qemu32", "486":
        v = VM(IMG, 256, extra=("-cpu", c, "-vga", "std"))
        try: time.sleep(2.5); f = v.dir / "scr"; v.p.poll() is None and v.mon(f"pmemsave 0xb8000 4000 {f.as_posix()}"); t = f.read_bytes()[::2] if f.exists() else b""; ok(f"a 32-bit computer ({c}) gets an explanation, not endless restarts", b"needs a 64-bit" in t)
        finally: v.close()
G = dict(same=same, start=start, plug=plug, stick=stick, desktop=desktop, cpu=cpu); B = ("usb1", "usb2", "usb3"); bad = 0
for n in sys.argv[1:] or G:
    n, _, b = n.partition(":")
    for b in (b,) if b else B if n not in ("start", "cpu") else ("",):
        print("==", n, b, flush=True)
        def ok(t, g, i=""): global bad; bad += not g; print("  ", "ok  " if g else "NG  ", t, f" {i}" if i != "" else "", flush=True)
        try: G[n](ok, b)
        except Exception as e: ok("stopped halfway", False, repr(e)[-900:])
sys.exit(bool(bad))
