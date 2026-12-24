"""Tests of updates: normal updates, going back, versions that hang or crash, damaged files, power loss halfway, formats of USB sticks. Arguments choose the groups"""
import concurrent.futures as cf, hashlib, os, pathlib, re, shutil, struct, sys, tempfile, time
from vm import VM, R
sys.path.insert(0, str(R / "tools")); import usbimg
UPD = pathlib.Path(os.environ.get("LAMELLA_UPD") or R / "build/lamella.upd").read_bytes(); BUILD, = struct.unpack_from("<I", UPD, 8)
def pack(ver, add, body=None, ksecs=None, ibytes=None, keepsum=False):
    """Makes a file with only another version (or other contents too) from the current update file"""
    h = bytearray(UPD[:512]); body = body if body is not None else UPD[512:]; struct.pack_into("<I", h, 8, BUILD + add); h[64:80] = ver.encode().ljust(16, b"\0")
    if ksecs: struct.pack_into("<II", h, 16, ksecs, len(body) // 512 - ksecs)
    if ibytes: struct.pack_into("<I", h, 24, ibytes)
    struct.pack_into("<I", h, 28, sum(struct.unpack(f"<{len(body) // 4}I", body)) & 0xffffffff); h[32:64] = bytes(32); h[336:400] = bytes(64); h[32:64] = hashlib.sha256(h + body).digest(); return bytes(h) + body
class Box:
    def __init__(s, name): s.name = name; s.o = []; s.d = pathlib.Path(tempfile.mkdtemp(prefix="lamupd-")); s.img = s.d / "disk.img"; shutil.copy(R / "build/lamella.img", s.img); s.v = None; s.n = 0
    def usb(s, data, **k): s.n += 1; f = s.d / f"u{s.n}.img"; f.write_bytes(usbimg.make(data, **k)); return f
    def boot(s, usb=None, wait=True, extra=(), xhci="qemu-xhci,id=x"):
        s.off(); e = ["-device", xhci] if xhci else []
        if usb: e += ["-drive", f"if=none,id=u,format=raw,file={usb}", "-device", "usb-storage,bus=x.0,drive=u"]
        s.v = VM(s.img, 64, copy=False, extra=(*e, *extra))
        if wait: s.v.boot(30); time.sleep(.4)
        return s.v
    def off(s):   # pull the plug
        if s.v: s.v.close(); s.v = None
    def seen(s, t, sec=6):
        e = time.time() + sec
        while t not in s.v.out and time.time() < e: s.v.run("sleep 0.2")
        return t in s.v.out
    def reboot(s): s.v.send("reboot\n"); s.v.p.wait(15); s.off()
    def st(s): t = s.v.run("cat /dev/boot"); g = lambda k: (re.search(rf"^{k} (.*)$", t, re.M) or [0, "-"])[1]; return g("this").split()[-1], g("other").split()[-1], g("state")
    def ok(s, n, g, i=""): s.o.append(("ok   " if g else "NG   ") + n + (f"  {i}" if i != "" else "")); return g
    def end(s, e=None):
        if e: s.o.append(f"NG exception {repr(e)[-900:]}")
        s.off(); shutil.rmtree(s.d, ignore_errors=True); return f"== {s.name}\n   " + "\n   ".join(s.o)
def group(name):
    def deco(f):
        def g():
            b = Box(name); e = None
            try: f(b)
            except Exception as x: e = x
            return b.end(e)
        return g
    return deco
OLD = UPD[64:80].rstrip(b"\0").decode()
@group("Normal update and going back")
def normal(b):
    u = b.usb(pack("9.1", 100)); v = b.boot(u); b.ok("tells that a stick is plugged in", b.seen("Lamella 9.1 is on the USB memory")); v.run("echo keep > /home/k"); r = v.run("update -y", 40); b.ok("install it", "Ready." in r); b.ok("still the old version right after installing", b.st() == (OLD, "9.1", "ok"), b.st()); b.reboot()
    v = b.boot(u); b.ok("starts the new version", b.st() == ("9.1", OLD, "ok"), b.st()); b.ok("/home is kept", v.run("cat /home/k") == "keep"); b.ok("does not offer the same version", "already up to date" in v.run("update") and v.out.count("is on the USB memory") == 0)
    v = b.boot(); b.ok("still the new version after pulling the plug", b.st() == ("9.1", OLD, "ok"), b.st()); b.ok("no file", "no update file found" in v.run("update")); b.ok("go back", "starts next time" in v.run("update --rollback")); b.reboot(); b.boot(); b.ok("back to the old version", b.st() == (OLD, "9.1", "ok"), b.st())
    v = b.boot(wait=False, extra=("-boot", "menu=on,splash-time=2500")); time.sleep(.8)   # makes time for the BIOS to wait
    v.mon("sendkey shift 6000")
    v.boot(30); time.sleep(.4); b.ok("Shift starts the other version just once", b.st() == ("9.1", OLD, "once"), b.st()); b.boot(); b.ok("the next start is normal", b.st() == (OLD, "9.1", "ok"), b.st())
@group("A version that hangs")
def hang(b):
    k = bytearray(UPD[512:]); k[:3] = b"\xfa\xeb\xfe"; v = b.boot(b.usb(pack("9.2", 100, bytes(k)))); b.ok("install it", "Ready." in v.run("update -y", 40)); b.reboot(); v = b.boot(wait=False); time.sleep(4); b.ok("the new version hangs", "Lamella" not in v.out)
    v = b.boot(); b.ok("the old version after power off and on", b.st()[0] == OLD, b.st()); b.ok("tells that it went back", "did not start" in v.out); b.boot(); b.ok("starts normally from then on", b.st()[::2] == (OLD, "ok"), b.st())
@group("A version that crashes halfway")
def crash(b):
    ks, = struct.unpack_from("<I", UPD, 16); v = b.boot(b.usb(pack("9.3", 100, UPD[512:512 + ks * 512] + bytes(4096), ks, 4096))); b.ok("install it", "Ready." in v.run("update -y", 40)); b.reboot(); v = b.boot(wait=False); t = time.time()
    v.s.settimeout(1)
    while time.time() - t < 25:
        try: d = v.s.recv(65536)
        except TimeoutError: continue
        except OSError: break
        if not d: break
        v.out += d.decode(errors="replace")
    time.sleep(.5)
    b.ok("restarts by itself", v.p.poll() is not None and ("Going back" in v.out or "previous version starts" in v.out), f"{time.time() - t:.0f} s" if ("Going back" in v.out or "previous version starts" in v.out) else v.out[-400:]); b.boot(); b.ok("back to the old version", b.st()[0] == OLD and b.st()[2] == "fellback", b.st())
@group("Damaged files")
def damaged(b):
    x = bytearray(pack("9.4", 100)); x[len(x) // 2] ^= 1; v = b.boot(b.usb(bytes(x))); r = v.run("update -y", 40); b.ok("a damaged file is not installed", "damaged" in r and "not changed" in r); b.ok("this version is fine", b.st() == (OLD, "-", "ok"), b.st())
    v = b.boot(b.usb(pack("9.4", 100)[:-70000])); b.ok("a file cut off halfway is not offered", "no update file" in v.run("update -y")); v = b.boot(b.usb(b"hello" * 1000)); b.ok("unrelated contents", "no update file" in v.run("update -y"))
    f = b.d / "z.img"; f.write_bytes(bytes(range(256)) * 8192); v = b.boot(f); b.ok("a USB stick that is not FAT", "no update file" in v.run("update -y"))
    v = b.boot(b.usb(pack("9.5", 100))); b.ok("install it", "Ready." in v.run("update -y", 40)); b.reboot(); d = bytearray(b.img.read_bytes()); o = struct.unpack_from("<I", d, 512 + 8)[0] * 512; d[o + 1500000] ^= 0x10; b.img.write_bytes(d); v = b.boot(); b.ok("the old version at once if the disk is damaged after installing", b.st()[0] == OLD, b.st()); b.ok("tells about it", "did not start" in v.out)
@group("Power loss halfway")
def cut(b):
    u = b.usb(pack("9.6", 100))
    for pct in (3, 40, 90):   # in each step: checking, writing, reading back
        v = b.boot(u); v.send("update -y\n"); v.until(rf"(Checking|Copying|Verifying) {pct}\d*%", 30); b.boot(u); b.ok(f"{pct}% done at the power loss", b.st() == (OLD, "-", "ok"), b.st())
    v = b.boot(u); b.ok("can be done again", "Ready." in v.run("update -y", 40)); d0 = b.img.read_bytes()[56 * 512:58 * 512]; b.off(); d = bytearray(b.img.read_bytes()); g = [struct.unpack_from("<I", d, (56 + i) * 512 + 4)[0] for i in (0, 1)]; k = g.index(max(g)); d[(56 + k) * 512 + 9] ^= 255; b.img.write_bytes(d); b.boot(); b.ok("starts with one damaged boot record", b.st()[0] == OLD, b.st())
    d = bytearray(b.img.read_bytes()); d[56 * 512:58 * 512] = bytes(1024); b.img.write_bytes(d); b.boot(); b.ok("starts with both boot records gone", b.st()[0] == OLD, b.st())
@group("Formats of USB sticks, plugging and unplugging")
def formats(b):
    P = pack("9.7", 100); v = b.boot(); i = 0
    for name, k in (("FAT16", {}), ("FAT16 scattered", dict(frag=True)), ("FAT32", dict(kind="fat32")), ("FAT32 scattered", dict(kind="fat32", frag=True)), ("exFAT", dict(kind="exfat")), ("exFAT scattered", dict(kind="exfat", frag=True)), ("FAT32 without partitions", dict(kind="fat32", part=False)), ("exFAT GPT", dict(kind="exfat", gpt=True))):
        i += 1; f = b.usb(P, **k); p = str(f).replace("\\", "/"); n = v.out.count("is on the USB memory"); v.mon(f"drive_add 0 if=none,id=d{i},format=raw,file={p}"); v.mon(f"device_add usb-storage,bus=x.0,id=s{i},drive=d{i}"); t = time.time()
        while time.time() - t < 6 and v.out.count("is on the USB memory") == n: v.run("sleep 0.2")
        a = v.out.count("is on the USB memory") > n; r = v.run("update -y", 40); b.ok(name, a and "Ready." in r, "" if a else "no notice"); v.mon(f"device_del s{i}"); time.sleep(.8)
        if "no update file" not in v.run("update"): b.ok(name + ": cannot be read after unplugging", False)
@group("Ways to connect")
def ports(b):
    P = pack("9.8", 100); u = b.usb(P); raw = b.d / "raw.img"; raw.write_bytes(P)
    v = b.boot(u, xhci="qemu-xhci,id=x,p3=0"); b.ok("USB 2 port", "Ready." in v.run("update -y", 40)); v = b.boot(u, xhci="nec-usb-xhci,id=x"); b.ok("another xHCI", "Ready." in v.run("update -y -f", 40)); v = b.boot(u, extra=("-device", "usb-kbd,bus=x.0", "-device", "usb-tablet,bus=x.0")); b.ok("together with a keyboard and more", "Ready." in v.run("update -y -f", 40))
    v = b.boot(xhci=None, extra=("-drive", f"file={u},format=raw,if=ide,index=1")); r = v.run("update -y -f", 40); b.ok("second IDE disk", "second disk" in r and "Ready." in r); v = b.boot(xhci=None, extra=("-drive", f"file={raw},format=raw,if=ide,index=2")); b.ok("update file used directly as a disk", "Ready." in v.run("update -y -f", 40)); v = b.boot(xhci=None); b.ok("a machine without USB ports", "no update file" in v.run("update")); b.ok("the watcher has ended", "--watch" not in v.run("ps"))
    b.off(); v = b.v = VM(b.img, 64, copy=False, extra=("-M", "q35", "-device", "qemu-xhci,id=x", "-drive", f"if=none,id=u,format=raw,file={u}", "-device", "usb-storage,bus=x.0,drive=u")); v.boot(30); b.ok("refused on a SATA machine", "IDE disk is needed" in v.run("update -y -f", 40) or "cannot open" in v.run("update -y -f", 40))
T = dict(normal=normal, hang=hang, crash=crash, damaged=damaged, cut=cut, formats=formats, ports=ports)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(3) as ex:
        for f in [ex.submit(T[k]) for k in (sys.argv[1:] or T)]: print(f.result(), flush=True)
