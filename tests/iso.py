"""Tests of the ISO for installing: start from a CD and a USB stick, choose groups, install again, refusals, VirtualBox. Arguments choose the groups"""
import concurrent.futures as cf, os, pathlib, re, shutil, struct, sys, tempfile, time
from vm import VM, R
sys.path.insert(0, str(R / "tools"))
VER = (R / "VERSION").read_text().split()[0]; ISO = pathlib.Path(os.environ.get("LAMELLA_ISO") or R / f"build/lamella-{VER}.iso")
class Box:
    def __init__(s, name, mb=80): s.name = name; s.o = []; s.d = pathlib.Path(tempfile.mkdtemp(prefix="lamiso-")); s.img = s.d / "disk.img"; s.disk(mb); s.v = None
    def disk(s, mb):
        with open(s.img, "wb") as f: f.truncate(mb << 20)
    def cd(s, disk=True, extra=(), mem=64): return s.up(s.img if disk else None, ("-cdrom", ISO, "-boot", "d", *extra), mem)
    def up(s, img, extra=(), mem=64):
        s.off(); none = s.d / "none.img"; none.write_bytes(bytes(512)); v = s.v = VM.__new__(VM); s.start(v, img, extra, mem); v.boot(40); time.sleep(.5); return v
    def start(s, v, img, extra, mem):
        import socket, subprocess; v.dir = s.d / "vm"; v.dir.mkdir(exist_ok=True); v.pos = 0; v.out = ""; v.t0 = time.time(); ps = [socket.socket() for _ in "ab"]; [k.bind(("127.0.0.1", 0)) for k in ps]; a, b = [k.getsockname()[1] for k in ps]; [k.close() for k in ps]
        v.p = subprocess.Popen([R / "tools/qemu/qemu-system-x86_64.exe", "-m", str(mem), *(("-drive", f"file={img},format=raw,if=ide,index=0") if img else ()), "-display", "none", "-no-reboot", "-net", "none", *extra, "-serial", f"tcp:127.0.0.1:{a},server=on,wait=on", "-monitor", f"tcp:127.0.0.1:{b},server=on,wait=off"], stderr=subprocess.PIPE); v.s, v.m = v.conn(a), v.conn(b)
    def off(s):
        if s.v: s.v.close(); s.v = None
    def ok(s, n, g, i=""): s.o.append(("ok   " if g else "NG   ") + n + (f"  {i}" if i != "" else "")); return g
def group(name):
    def deco(f):
        def g():
            b = Box(name)
            try: f(b)
            except Exception as e: b.o.append(f"NG exception {repr(e)[-1200:]}")
            b.off(); shutil.rmtree(b.d, ignore_errors=True); return f"== {name}\n   " + "\n   ".join(b.o)
        return g
    return deco
def talk(v, *steps, t=60):
    for want, say in steps: v.until(want, t); v.send(say + "\n")
@group("Install from a CD")
def cd(b):
    v = b.cd(); t = time.time()
    while "running from the CD" not in v.out and time.time() - t < 5: v.run("sleep 0.2")
    b.ok("start from the CD, with a hint", "running from the CD" in v.out, f"{v.boot_time:.1f} s"); b.ok("memory", True, v.run("free | tail -n 1")); b.ok("state while trying", "state live" in v.run("cat /dev/boot")); b.ok("the disk is not changed", not any(b.img.read_bytes()[:1 << 20]))
    v.send("install\n"); talk(v, (r"Enter: 1.*: ", ""), (r"Enter to go on.*: ", "q")); b.ok("can be cancelled", "Nothing was changed" in v.until(r"# (\x1b\[K)?", 10)); b.ok("nothing changes when cancelled", not any(b.img.read_bytes()[:1 << 20]))
    v.send("install\n"); talk(v, (r"Enter: 1.*: ", "2"), (r"Enter to go on.*: ", ""), (r"Your name.*: ", ""), (r"Type yes to start: ", "y")); b.ok("does not begin without yes", "Nothing was changed" in v.until(r"# (\x1b\[K)?", 10))
    v.send("install\n"); talk(v, (r"Enter: 1.*: ", "2"), (r"Enter to go on.*: ", ""), (r"Your name.*: ", ""), (r"Type yes to start: ", "yes")); r = v.until(r"type: reboot|install: .*\n", 60); b.ok("install everything", "installed" in r, r[-200:] if "installed" not in r else ""); v.until("# "); v.run("sync")
    v = b.up(b.img); s = v.run("cat /dev/boot"); b.ok("start from the disk", "state ok" in s and "skip 0" in s, s.replace("\n", " | ")); b.ok("all groups are there", v.run("ls /bin/desktop /lamella/fonts/sans.ttf /bin/winrun; ls /lamella/boot.bin 2>&1 | head -n 1").count("No such") == 1); v.run("echo keep > /home/k; sync"); b.ok("files can be saved", b"KASANE1" in b.img.read_bytes()); b.ok("install is refused unless started from a CD", "from the Lamella CD" in v.run("install"))
    v = b.cd(); v.send("install\n"); talk(v, (r"Enter: 1.*: ", "2"), (r"Enter to go on.*: ", "1"), (r"Enter to go on.*: ", "3"), (r"Enter to go on.*: ", "5"), (r"Enter to go on.*: ", ""), (r"Keep the files.*\] ", ""), (r"Your name.*: ", ""), (r"Type yes to start: ", "yes")); r = v.until(r"type: reboot|install: .*\n", 60); v.until("# ")
    v = b.up(b.img); b.ok("apt can be chosen too", "bin/apt" in v.run("ls /bin/apt /bin/dpkg")); b.ok("only the chosen groups go in", "skip 21" in v.run("cat /dev/boot") and "No such" in v.run("ls /bin/apt 2>&1") and v.run("ls /bin/desktop /windows 2>&1").count("No such") == 2 and "sans.ttf" in v.run("ls /lamella/fonts")); b.ok("install again and keep /home", v.run("cat /home/k") == "keep"); b.ok("memory in use", True, v.run("free | tail -n 1"))
    from update import pack, usbimg; u = b.d / "u.img"; u.write_bytes(usbimg.make(pack("9.1", 100))); v = b.up(b.img, ("-device", "qemu-xhci,id=x", "-drive", f"if=none,id=u,format=raw,file={u}", "-device", "usb-storage,drive=u")); b.ok("even after an update", "Ready." in v.run("update -y", 40)); v = b.up(b.img); s = v.run("cat /dev/boot"); b.ok("groups that were left out do not come in", "9.1" in s.split("this")[1].split("\n")[0] and "skip 21" in s and "No such" in v.run("ls /bin/desktop 2>&1"), s.replace("\n", " | "))
@group("Refusals and starting from a USB stick")
def refuse(b):
    v = b.cd(disk=False); b.ok("no disk", "no disk was found" in v.run("install")); b.disk(40); v = b.cd(); b.ok("disk too small", "too small" in v.run("install")); b.disk(80); d = bytearray(b.img.read_bytes()[:512]); d[510:512] = b"\x55\xaa"
    with open(b.img, "r+b") as f: f.write(d)
    v = b.cd(); v.send("install\n"); r = v.until(r"Enter: 1.*: ", 20); b.ok("says that the disk has data on it", "has data on it" in r); v.send("q\n"); v.until("# "); b.ok("update is refused on the CD", "runs from the CD" in v.run("update")); v.send("install --yes-erase-disk\n"); v.until(r"Copying 4\d%", 40); b.off(); d = b.img.read_bytes(); b.ok("no boot mark if cut off halfway", d[510:512] == b"\0\0")
    v = b.up(ISO, ("-device", "qemu-xhci")); b.ok("start the ISO directly as a disk (as if written to a USB stick)", "state live" in v.run("cat /dev/boot"), f"{v.boot_time:.1f} s"); v = b.cd(mem=48); b.ok("48MB of memory", "state live" in v.run("cat /dev/boot"), v.run("free | tail -n 1"))
@group("VirtualBox")
def vbox(b):
    from vbox import Box as VB, vb
    v = VB("vboxvga", img=b.img); n = v.name
    try:
        v.s.close(); vb("controlvm", n, "poweroff"); time.sleep(2); vb("storageattach", n, "--storagectl", "D", "--port", 1, "--device", 0, "--type", "dvddrive", "--medium", ISO); vb("modifyvm", n, "--boot1", "dvd", "--boot2", "disk"); v.cd = True; v.start(); v.boot(40); b.ok("start from the CD", "state live" in v.run("cat /dev/boot"), f"{v.boot_time:.1f} s"); r = v.run("install --yes-erase-disk", 60); b.ok("install it", "installed" in r, "" if "installed" in r else r[-300:]); v.run("desktop & sleep 1"); b.ok("desktop from the CD", "0" in v.run("desktop --stat"))
        vb("controlvm", n, "poweroff"); time.sleep(2); v.s.close(); vb("storageattach", n, "--storagectl", "D", "--port", 1, "--device", 0, "--type", "dvddrive", "--medium", "none"); v.cd = False; v.start(); v.boot(40); b.ok("start from the disk", "state ok" in v.run("cat /dev/boot")); v.shot(R / "build/tmp-iso.png")
    finally: v.close(); vb("closemedium", "dvd", ISO, ok=False)
T = dict(cd=cd, refuse=refuse, vbox=vbox)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(2) as ex:
        for f in [ex.submit(T[k]) for k in (sys.argv[1:] or T)]: print(f.result(), flush=True)
