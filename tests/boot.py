"""Tests of the start screen and the diagnosis: shell / desktop, Esc, record of the steps, steps that hang, crash or are slow, damaged disks, and versions that do not know the start screen. Arguments choose the groups"""
import concurrent.futures as cf, re, struct, sys, time
import update as U
from PIL import Image
BLUE = (0x8f, 0xd0, 0xff); near = lambda p, q: max(abs(a - b) for a, b in zip(p, q)) < 8
def read(b, sec=.3):
    """Collects the text that arrives on serial while the screen is captured"""
    b.v.s.settimeout(sec)
    try:
        while d := b.v.s.recv(65536): b.v.out += d.decode("utf8", "replace")
    except OSError: pass
def grab(b):
    f = b.d / "s.ppm"; b.v.m.sendall(f"screendump {f.as_posix()}\n".encode()); time.sleep(.1)
    try: return Image.open(f).convert("RGB")
    except Exception: return None
def splash(im):
    """Number of light blue dots in the logo at the top left of the start screen (in 640x400) and in the clock at the top right"""
    w, h = im.size; x0, y0 = (((w - 640) // 2 & ~7), (h - 400) // 2) if h > 400 else (0, 0); k = 1 if h > 400 else 1.125
    n = lambda a, c: sum(near(im.getpixel((int(x0 + x * k), y0 + y)), BLUE) for x in range(a, c, 2) for y in range(4, 84, 2)); return min(n(0, 100), n(500, 636))
def start(b, esc=0, sec=30, extra=(), end=None):
    """Keeps taking screenshots during the start. Ends shortly after the start screen is gone (and the text end has arrived, if given). Returns a list of (size, dots in logo and clock)"""
    b.off(); b.v = U.VM(b.img, 64, copy=False, extra=extra); L = []; e = time.time() + sec; seen = 0
    while time.time() < e:
        if esc and "# " not in b.v.out: b.v.m.sendall(b"sendkey esc\n"); read(b, .02)
        if im := grab(b): L.append((im.size, splash(im))); seen |= L[-1][1] > 60
        if end: read(b, .02)
        if seen and (end in b.v.out if end else L[-1][1] < 30): e = min(e, time.time() + 1.2); seen = 0; end = None
    read(b); b.v.pos = len(b.v.out); return L
def qr(png, x0, y0, zx, zy, url):
    """Compares the QR code in a screenshot cell by cell with the one made by another implementation (qrcode). Returns the number of cells that differ"""
    import qrcode; from qrcode.util import QRData, MODE_8BIT_BYTE
    q = qrcode.QRCode(version=5, error_correction=qrcode.constants.ERROR_CORRECT_L, mask_pattern=0, border=4); q.add_data(QRData(url.encode(), mode=MODE_8BIT_BYTE)); q.make(fit=False); im = Image.open(png).convert("L")
    return sum((im.getpixel((int(x0 + (x + .5) * zx), max(int(y0 + (y + .5) * zy), 0))) < 128) != bool(c) for y, r in enumerate(q.get_matrix()) for x, c in enumerate(r))
VG = ("-vga", "none", "-device", "virtio-gpu-pci")
@U.group("What opens at the start")
def pick(b):
    v = b.boot(); b.ok("shell at first", "shell" in v.run("startup")); b.ok("unknown words are refused", "usage" in v.run("startup foo")); b.ok("change to desktop", "desktop" in v.run("startup desktop")); v.run("sync")
    for name, ex in (("VGA", ()), ("virtio-gpu", VG)):
        L = start(b, extra=ex); b.ok(f"{name}: start screen is shown", any(n > 60 for _, n in L), max(n for _, n in L)); b.ok(f"{name}: ends with the desktop", L[-1][0] == (800, 600) and L[-1][1] < 30, L[-1]); b.ok("   no shell is shown", "# " not in b.v.out)
    L = start(b, esc=1); b.ok("Esc opens a shell", "# " in b.v.out); v = b.v; v.send("\n"); time.sleep(.5); b.ok("   the setting does not change", "with the desktop" in v.run("startup")); b.ok("   text colors and cursor are back", max(n for _, n in L[-3:]) == 0)
    v.run("rm /bin/desktop; sync"); v = b.boot(); b.ok("shell if there is no desktop", "stopped" in v.out); v.run("startup shell; sync"); v = b.boot(); b.ok("change back to shell", "stopped" not in v.out)
@U.group("Record of the start")
def log(b):
    v = b.boot(); t = v.run("sleep 1; startup log"); C = re.findall(r"\b([FBKP]\d) ", t); b.ok("numbers are in order", C[:2] == ["F0", "B0"] and all(c in C for c in ("B1", "B2", "K0", "K1", "K6", "P0", "P3")), " ".join(C)); b.ok("total time", "Ready in" in t)
    b.ok("says nothing if the last start was fine", "last start" not in v.out); v.run("startup hold on; echo 'sleep 60' >> /etc/rc; sync"); b.ok("the setting to hold for 3 seconds stays", "3 seconds" in v.run("startup desktop; startup shell"))
    b.v.run("sync"); L = start(b, sec=45, extra=VG, end="Esc open"); b.ok("tells when a program does not move", "SLOW at P1" in b.v.out and "sleep" in b.v.out, b.v.out[-260:]); b.ok("   the start screen stays", L[-1][1] > 60, L[-1]); b.v.mon("sendkey esc"); b.v.pos = 0; b.v.boot(8); b.ok("   Esc opens a shell", b.v.run("echo yes") == "yes")
def broken(b, code):
    """Marks the header of the version in use so that it stops at a chosen step"""
    d = bytearray(b.img.read_bytes()); a, = struct.unpack_from("<I", d, 512 + 4); struct.pack_into("<I", d, a * 512 + 412, code); b.img.write_bytes(d)
def diag(b, code, ex=VG):
    """Waits until the text of the diagnosis is complete (up to the contents of the QR code)"""
    b.off(); broken(b, code); b.v = U.VM(b.img, 64, copy=False, extra=ex); e = time.time() + 45
    while not re.search(r"https://\S+#\w\w", b.v.out) and time.time() < e: read(b)
    time.sleep(1); read(b); return b.v.out
@U.group("Steps that hang")
def freeze(b):
    t = diag(b, 6); b.ok("diagnosis after 10 seconds", "NO PROGRESS at K6  Your files" in t); b.ok("   name of the function where it stopped", re.search(r"Where   step  \(ffffffff801", t)); b.ok("   callers", "kmain" in t); m = re.search(r"https://\S+", t); b.ok("   contents of the QR code", m and len(m[0]) <= 106 and "?K6-" in m[0] and m[0].endswith("#k6"), m and m[0])
    f = b.d / "q.png"; b.v.shot(f); b.ok("   small QR code", qr(f, 585, 340, 3, 3, m[0]) == 0); b.v.mon("sendkey q"); time.sleep(1); b.v.shot(f); b.ok("   large QR code", qr(f, 360, 120, 8, 8, m[0]) == 0); b.v.mon("sendkey spc"); time.sleep(1); b.v.shot(f); b.ok("   and back", qr(f, 585, 340, 3, 3, m[0]) == 0)
    b.v.mon("sendkey r"); time.sleep(1); b.ok("   R restarts", b.v.p.poll() is not None); b.off(); broken(b, 0); v = b.boot(); b.ok("the next start tells where it stopped", "last start stopped at K6 Your files" in v.out and "in step" in v.out); v.run("sync"); v = b.boot(); b.ok("   only once", "last start" not in v.out)
@U.group("Steps that crash")
def crash(b):
    t = diag(b, 14, ("-vga", "std")); b.ok("stops at once", "STOPPED at K4  Disk" in t and "Bad pointer" in t); f = b.d / "q.png"; m = re.search(r"https://\S+", t)[0]; b.v.mon("sendkey q"); time.sleep(1); b.v.shot(f); b.ok("   QR code on the text screen", qr(f, 270, -8, 9, 8, m) == 0)
    t = diag(b, 27); b.ok("panic stops too", "STOPPED at K7  Network card" in t and "Why     test" in t); b.v.s.sendall(b"r"); time.sleep(1); b.ok("   R works from serial too", b.v.p.poll() is not None)
    t = diag(b, 16); b.ok("choose the safe start", "S safe start" in t); b.v.mon("sendkey s"); time.sleep(1.5); b.ok("   restarts", b.v.p.poll() is not None); b.off(); broken(b, 0); v = b.boot(); b.ok("   the start does not use the saved changes", "safe" in v.run("disk").lower(), v.run("disk")[:90])
@U.group("Steps that are only slow")
def slow(b):
    t = diag(b, 35); b.ok("diagnosis is shown", "NO PROGRESS at K5" in t); b.v.boot(20); read(b); b.ok("the start still completes", b.v.run("echo yes") == "yes"); b.ok("   the diagnosis is gone from the screen", splash(grab(b)) == 0); b.off(); broken(b, 0); v = b.boot(); b.ok("   the next start says nothing", "last start" not in v.out)
@U.group("Damaged disks")
def disk(b):
    d = bytearray(b.img.read_bytes()); a, c = struct.unpack_from("<II", d, 512 + 4)
    for n, x in (("both versions are damaged", None), ("cut off halfway", d[:(a + 400) * 512])):
        if x is None: x = bytearray(d); x[a * 512] = x[c * 512] = 0
        b.off(); b.img.write_bytes(x); b.v = U.VM(b.img, 64, copy=False, extra=("-vga", "std")); time.sleep(4); e = time.time() + 15
        while not (im := grab(b)) or im.size != (720, 400) or splash(im) and time.time() < e: time.sleep(.3)
        b.ok(n + ": text of the diagnosis is shown", im and im.size == (720, 400) and sum(im.getpixel((x, y))[0] > 100 for x in range(0, 300, 2) for y in range(0, 16)) > 60 and splash(im) == 0)
@U.group("A version that does not know the start screen")
def old(b):
    h = bytearray(U.pack("8.1", 100)); h[408:412] = bytes(4); h[32:64] = bytes(32); h[32:64] = U.hashlib.sha256(h).digest(); v = b.boot(b.usb(bytes(h))); b.ok("install it", "Ready." in v.run("update -y", 40)); b.off()
    start(b); b.v.pos = 0; b.v.boot(20); b.ok("starts as the new version", b.st()[0] == "8.1", b.st())
    k = bytearray(U.UPD[512:]); k[:3] = b"\xfa\xeb\xfe"; v = b.boot(b.usb(U.pack("8.2", 200, bytes(k)))); b.ok("install a version that hangs", "Ready." in v.run("update -y", 40)); b.off(); L = start(b, sec=6); b.ok("hangs with the start screen shown", L[-1][1] > 60, L[-1])
T = dict(pick=pick, log=log, freeze=freeze, crash=crash, slow=slow, disk=disk, old=old)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(3) as ex:
        for f in [ex.submit(T[k]) for k in (sys.argv[1:] or T)]: print(f.result(), flush=True)
