"""Tests of disks and CDs in every place of the IDE cables: install, start, save. LAMELLA_ISO chooses the ISO"""
import concurrent.futures as cf, os, pathlib, re, shutil, sys, tempfile, time
from vm import VM, R
VER = (R / "VERSION").read_text().split()[0]; ISO = pathlib.Path(os.environ.get("LAMELLA_ISO") or R / f"build/lamella-{VER}.iso")
P = ["primary master", "primary slave", "secondary master", "secondary slave"]
# where the CD is, where the disk is, and another disk with data that must not be touched
C = [(0, 1, None), (0, 2, None), (0, 3, None), (2, 0, None), (1, 0, 3), (1, 3, None), (0, 1, 3)]
def dev(kind, at, f, i, boot): return ("-drive", f"if=none,id=d{i},format=raw,file={f}" + (",media=cdrom,readonly=on" if kind == "cd" else ""), "-device", f"ide-{kind},bus=ide.{at//2},unit={at%2},drive=d{i},bootindex={boot}")
def go(c):
    cd, hd, other = c; n = f"CD {P[cd]}, disk {P[hd]}" + (f", another disk {P[other]}" if other is not None else ""); o = []; d = pathlib.Path(tempfile.mkdtemp(prefix="lamide-")); v = None
    def ok(t, g, i=""): o.append(("ok   " if g else "NG   ") + t + (f"  {i}" if i else "")); return g
    def up(*a, extra=()): return VM(None, 128, copy=False, drive=("-nodefaults", "-vga", "std", *a), extra=extra)
    try:
        img = d / "hd.img"; img.write_bytes(b""); os.truncate(img, 80 << 20); x = d / "other.img"; x.write_bytes(b"keep me " * 131072 * 66)
        D = dev("hd", hd, img, 1, 1); X = dev("hd", other, x, 2, 2) if other is not None else ()
        v = up(*dev("cd", cd, ISO, 0, 0), *D, *X); v.boot(40); v.send("install\n")
        if other is not None: r = v.until(r"Which disk.*: ", 20); v.send(re.search(rf"(\d)  IDE {P[hd]} ", r)[1] + "\n")
        for want, say in ((r"Enter: 1.*: ", "2"), (r"Enter to go on.*: ", ""), (r"Your name.*: ", ""), (r"yes.*: ", "yes")): v.until(want, 20); v.send(say + "\n")
        v.until(r"nstalled|Done|done", 60); v.until(r"# (\x1b\[K)?", 20); v.close()
        v = up(*D, *X); v.boot(40); ok("starts from the disk", "state ok" in (s := v.run("cat /dev/boot")), s); v.run("echo kept > /home/k; echo changed > /etc/motd; sync"); v.close()
        v = up(*dev("cd", cd, ISO, 0, 9), *D, *X); v.boot(40); a, b = v.run1("cat /home/k"), v.run1("cat /etc/motd"); ok("files are kept, also with the CD in", (a, b) == ("kept", "changed"), "" if (a, b) == ("kept", "changed") else f"{a!r} {b!r} " + v.run1("cat /dev/disk /dev/boot") + v.out[-1500:]); s = v.run("startup log | grep 'K4 '"); ok("uses DMA", "DMA" in s, " ".join(s.split())[:60])
        if other is not None: v.run("busybox dd if=/dev/hdb of=/tmp/x bs=8 count=1 2>/dev/null"); ok("the other disk is /dev/hdb", "keep me" in v.run("cat /tmp/x; echo")); v.close(); ok("and nothing was written to it", x.read_bytes() == b"keep me " * 131072 * 66)
    except Exception as e: ok("stopped halfway", False, repr(e)[-900:])
    finally:
        if v: v.close()
        shutil.rmtree(d, ignore_errors=True)
    return f"== {n}\n   " + "\n   ".join(o)
with cf.ThreadPoolExecutor(2) as ex: r = list(ex.map(go, [C[int(i)] for i in sys.argv[1:]] or C)); print("\n".join(r)); sys.exit(any("NG " in x for x in r))
