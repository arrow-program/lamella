"""Following the size of the window: QEMU virtio-gpu (resize requests over VNC) and a real VirtualBox window (--gui)"""
import re, socket, struct, sys, time
from vm import VM, R
class Vnc:
    """A minimal VNC client that only sends requests to resize the screen"""
    def __init__(s, port):
        c = s.c = socket.create_connection(("127.0.0.1", port), 5); c.settimeout(5)
        c.recv(12); c.sendall(b"RFB 003.008\n"); n = c.recv(1)[0]; c.recv(n); c.sendall(b"\1"); c.recv(4); c.sendall(b"\1"); time.sleep(.3); c.recv(4096)
        c.sendall(struct.pack(">BBHii", 2, 0, 2, 0, -308))
    def ptr(s, x, y, b=0): s.c.sendall(struct.pack(">BBHH", 5, b, x, y)); time.sleep(.06)
    def click(s, x, y, n=1):
        for _ in range(n): s.ptr(x, y); s.ptr(x, y, 1); s.ptr(x, y)
        time.sleep(.25)
    def drag(s, x, y, x2, y2, n=8):
        s.ptr(x, y); s.ptr(x, y, 1)
        for i in range(1, n + 1): s.ptr(x + (x2 - x) * i // n, y + (y2 - y) * i // n, 1)
        s.ptr(x2, y2); time.sleep(.25)
    def size(s, w, h): s.c.sendall(struct.pack(">BBHHBB", 251, 0, w, h, 1, 0) + struct.pack(">IHHHHI", 0, 0, 0, w, h, 0)); time.sleep(.8)
def port():
    k = socket.socket(); k.bind(("127.0.0.1", 0)); p = k.getsockname()[1]; k.close(); return p
def screen(v, name):
    """Turns a picture of the screen back into text by comparing it with our own font"""
    from PIL import Image
    F = [[int(x, 0) for x in g.split(",")] for g in re.findall(r"\{((?:\w+,){4}\w+)\}", (R / "kernel/font.h").read_text(encoding="utf8"))]; T = {}
    for i, g in enumerate(F):
        rows = []
        for y in range(16):
            b = sum(0x40 >> x for x in range(5) if g[x] >> (y // 2) & 1); rows.append(b | (b >> 1 & ~(b << 1)))
        T[bytes(rows)] = chr(32 + i)
    f = R / f"build/{name}.png"; v.shot(f); im = Image.open(f).convert("L").point(lambda p: 255 if p > 60 else 0); W, H = im.size; px = im.load(); out = []
    for r in range(H // 16):
        s = ""
        for c in range(W // 8):
            k = bytes(sum(0x80 >> x for x in range(8) if px[c * 8 + x, r * 16 + y]) for y in range(16)); s += T.get(k) or T.get(k[:14] + b"\0\0") or ("_" if k[:14] == bytes(14) else "?")
        out.append(s.rstrip())
    while out and not out[-1]: out.pop()
    return out
def reflow():
    p = port(); v = VM(R / "build/lamella.img", 64, extra=("-nodefaults", "-vga", "none", "-device", "virtio-gpu-pci", "-vnc", f"127.0.0.1:{p - 5900}")); o = []
    def ok(n, a, b): o.append(("ok   " if a == b else "NG   ") + n + ("" if a == b else f"\n   expected: {b}\n   got: {a}"))
    def wrap(L, w): return [l[i:i + w] for l in L for i in range(0, max(len(l), 1), w)]
    def end(L): L = list(L); L[-1] = L[-1].rstrip("_").rstrip(); return L
    try:
        v.boot(40); c = Vnc(p); c.size(800, 600)
        A = "".join(chr(48 + i % 75) for i in range(230)).replace("_", "-"); B = "short line"; D = "".join(chr(97 + i % 26) for i in range(100))
        v.run("cat > /tmp/t <<'E'\n" + "\n".join((A, B, D, "", "last")) + "\nE"); v.send("clear; cat /tmp/t\n"); time.sleep(.6); P = "lamella:~#"; S = [A, B, D, "", "last", P]
        ok("show 100 columns", end(screen(v, "rf0")), wrap(S, 100))
        for w, h in ((480, 600), (328, 600), (1200, 600), (800, 600)):
            c.size(w, h); ok(f"{w // 8} columns, wrapped", end(screen(v, f"rf-{w}")), wrap(S, w // 8))
        c.size(480, 96); G = wrap(S, 60); ok("shrink to 6 rows", end(screen(v, "rf-low")), G[-12:]) # the smallest height is 200 (12 rows)
        c.size(800, 600); ok("rows above come back when the height does", end(screen(v, "rf1")), wrap(S, 100))
        # history of rows that moved off
        v.send("clear; seq 1 400\n"); time.sleep(1); N = [str(i) for i in range(1, 401)] + [P]
        c.size(800, 320); ok("shrink after scrolling", end(screen(v, "rf2")), N[-20:]); c.size(800, 1000); ok("widening shows rows that moved off", end(screen(v, "rf3")), N[-62:])
        # editing a long line: go back to the left while it is wrapped and fix it
        c.size(480, 600); v.send("clear\n"); time.sleep(.3); v.send("echo " + D); time.sleep(.5); ok("wrapping while typing", end(screen(v, "rf4")), wrap([P + " echo " + D], 60))
        c.size(328, 600); time.sleep(.3); v.send("\x01\x1b[C\x1b[C\x1b[C\x1b[C\x1b[C" + "XYZ"); time.sleep(.6); t = [x.replace("_", "") for x in screen(v, "rf5")]
        ok("make it narrower and edit the middle of the line", "".join(t).replace("Xa", "X"), (P + " echo XYZ" + D).replace("Xa", "X")); v.send("\n"); time.sleep(.4); ok("result of the edited line", "".join(end(screen(v, "rf6"))[-4:-1]), "XYZ" + D)
        v.send("\x15edit /tmp/t\n"); time.sleep(.6); c.size(1200, 400); s = screen(v, "rf7"); ok("edit follows the size", (s[0], s[5], s[22]), (A[:150], "~", "~")); v.send("\x11"); time.sleep(.3)
        # (the bottom line of edit is inverted, so it is not read)
        # text and behavior survive many size changes during output
        import random; g = random.Random(1); m0 = v.run("free | tail -n 1").split("\n")[-1].split()[2]; v.send("clear; seq 1 2000 | busybox awk '{printf \"%s:\", $1; for(i=0;i<$1%200;i++) printf \"%d\", i%10; print \"\"}'\n")
        for _ in range(40):
            w, h = g.randrange(40, 200) * 8, g.randrange(200, 1000); c.c.sendall(struct.pack(">BBHHBB", 251, 0, w, h, 1, 0) + struct.pack(">IHHHHI", 0, 0, 0, w, h, 0)); time.sleep(.12)
        v.until(r"\n2000:\r\n", 30); time.sleep(.3); c.size(480, 600); c.size(1600, 600); X = [f"{i}:" + "".join(str(j % 10) for j in range(i % 200)) for i in range(1900, 2001)] + [P]
        ok("40 changes during output", end(screen(v, "rf8")), wrap(X, 200)[-37:]); o.append(f"     memory {m0} -> " + v.run("free | tail -n 1").split()[2])
    except Exception as e: o.append("NG exception " + repr(e)[-600:])
    finally: v.close()
    return "== Wrapping\n   " + "\n   ".join(o)
def qemu(dev):
    p = port()
    v = VM(R / "build/lamella.img", 64, extra=("-nodefaults", "-vga", "none", "-device", dev, "-vnc", f"127.0.0.1:{p - 5900}")); o = []
    try:
        v.boot(40); c = Vnc(p); v.run("clear; seq 1 5"); o.append(v.run("cat /dev/display"))
        for w, h in ((1000, 700), (1920, 1080), (640, 400), (1920, 1080), (900, 600)):
            c.size(w, h); o.append(v.run("cat /dev/display") + " " + v.run("busybox stty size"))
        o.append(v.run("free | tail -n 1")); v.shot(R / f"build/rs-{dev}.png")
    except Exception as e: o.append("NG " + repr(e)[-400:])
    finally: v.close()
    return f"== {dev}\n   " + "\n   ".join(o)
def gui(pos):
    # Windows does not let us move the window from outside, so open it with a chosen last window size and check the real notice from VirtualBox
    from vbox import Box, vb
    o = []
    class G(Box):
        def start(s):
            vb("setextradata", s.name, "GUI/LastNormalWindowPosition", pos)
            s.t0 = time.time(); s.pos = 0; vb("startvm", s.name, "--type", "gui"); s.s = socket.create_connection(("127.0.0.1", s.port), 10)
    v = G("vboxvga")
    try:
        v.boot(40); time.sleep(2); o.append(v.run("cat /dev/display") + " " + v.run("busybox stty size")); v.run("clear; help"); v.shot(R / "build/rs-gui.png")
        log = vb("showvminfo", v.name, "--log", 0, ok=False); o += [l[:140] for l in log.split("\n") if "SetVideoModeHint" in l]
    except Exception as e: o.append("NG " + repr(e)[-500:])
    finally: v.close()
    return f"== VirtualBox window {pos}\n   " + "\n   ".join(o)
if __name__ == "__main__":
    import concurrent.futures as cf
    with cf.ThreadPoolExecutor(4) as ex:
        for f in [ex.submit(reflow), ex.submit(qemu, "virtio-gpu-pci"), ex.submit(qemu, "virtio-vga")] + ([ex.submit(gui, p) for p in ("60,60,1100,800", "60,60,1400,900,max")] if "--gui" in sys.argv else []): print(f.result())
