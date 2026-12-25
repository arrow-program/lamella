"""Tests of UEFI, SATA and NVMe: python tests/uefi.py [name ...]. Installs, starts, saves, updates and goes back. LAMELLA_ISO chooses the ISO"""
import concurrent.futures as cf, hashlib, os, pathlib, shutil, struct, sys, tempfile, time
from vm import VM, R
VER = (R / "VERSION").read_text().split()[0]; ISO = pathlib.Path(os.environ.get("LAMELLA_ISO") or R / f"build/lamella-{VER}.iso"); UPD = pathlib.Path(os.environ.get("LAMELLA_UPD") or R / "build/lamella.upd"); FW = R / "tools/qemu/share/edk2-x86_64-code.fd"
class Box:
    def __init__(s, kind, uefi=True, m="q35", other=None): s.d = pathlib.Path(tempfile.mkdtemp(prefix="lamefi-")); s.kind, s.uefi, s.m, s.v, s.o = kind, uefi, m, None, []; s.img = s.file("h.img", 120); s.x = s.file("x.img", 90, b"keep me " * 131072) if other else None; s.other = other
    def file(s, n, mb, fill=None):
        f = s.d / n
        with open(f, "wb") as o:
            if fill: [o.write(fill) for _ in range(mb)]
            else: o.truncate(mb << 20)
        return f
    def ok(s, t, g, i=""): s.o.append(("   ok   " if g else "   NG   ") + t + (f"  {i}" if i else "")); return g
    def disk(s, k, f, i, at): return ("-drive", f"if=none,id=d{i},format=raw,file={f}", "-device", {"sata": f"ide-hd,bus=ide.{at},drive=d{i},bootindex={i}", "nvme": f"nvme,serial=n{i},drive=d{i},bootindex={i}"}[k])
    def up(s, *a, mem=256, media=None, disk=True, extra=(), t=60):
        s.close(); q = ["-M", s.m, "-nodefaults", "-vga", "std"]
        if s.uefi: q += ["-drive", f"if=pflash,unit=0,format=raw,readonly=on,file={FW}"]
        if disk: q += s.disk(s.kind, s.img, 1, 0)
        if s.x: q += s.disk(s.other, s.x, 2, 1)
        if media == "cd": q += ["-drive", f"if=none,media=cdrom,readonly=on,id=c,file={ISO}", "-device", "ide-cd,bus=ide.4,drive=c,bootindex=0"]
        if media == "stick": q += ["-drive", f"if=none,format=raw,id=c,snapshot=on,file={ISO}", "-device", "qemu-xhci", "-device", "usb-storage,drive=c,bootindex=0"]
        s.v = VM(None, mem, copy=False, drive=(*q, *extra)); s.v.uefi = s.uefi; s.v.cd = bool(media)
        if t: s.v.boot(t)
        return s.v
    def close(s):
        if s.v: s.v.close(); s.v = None
def saved(b, n):
    """Writes files, turns the machine off with poweroff, and looks at them after the next start"""
    v = b.v; r = v.run("head -c 9000000 /dev/urandom > /home/r; echo hi > /etc/new; sync; sha256sum /home/r"); v.send("poweroff\n")
    try: v.p.wait(15); b.ok(f"{n}: poweroff turns the power off", True)
    except Exception: b.ok(f"{n}: poweroff turns the power off", False)
    v = b.up(); b.ok(f"{n}: the files are still there", v.run("sha256sum /home/r") == r and v.run("cat /etc/new") == "hi", r[:16]); return v
def install(kind, uefi, media, other=None):
    b = Box(kind, uefi, other=other); n = f"{'UEFI' if uefi else 'BIOS'}, {media}, {kind}" + (f" next to {other}" if other else "")
    try:
        v = b.up(media=media); b.ok(f"{n}: starts from the {media}", "state live" in v.run("cat /dev/boot"), f"{v.boot_time:.1f} s")
        if other:
            h = hashlib.sha256(b.x.read_bytes()).digest(); r = v.run("install --yes-erase-disk"); b.ok(f"{n}: does not guess the disk", "has 2 disks" in r and "say which one" in r and "Lamella is installed" not in r, r[:300])
            k = next(l.split()[0] for l in r.split("\n") if " 120 MB" in l); r = v.run(f"install --yes-erase-disk --disk={k}", 60)
        else: r = v.run("install --yes-erase-disk", 60)
        if not b.ok(f"{n}: installs", "Lamella is installed" in r, r[-200:]): return b.o
        v = b.up(); b.ok(f"{n}: starts from the disk", "state ok" in v.run("cat /dev/boot"), f"{v.boot_time:.1f} s"); b.ok(f"{n}: the right kind of disk", {"sata": "SATA", "nvme": "NVMe"}[kind] in v.run("grep K4 /dev/bootlog")); b.ok(f"{n}: uses the whole disk", "Size 87 MB" in v.run("disk"), v.run("disk").split("\n")[1:2])
        saved(b, n); d = b.img.read_bytes()[:2048 * 512]; b.ok(f"{n}: table of partitions", d[450] == 0x83 and d[466] == 0xef and struct.unpack_from("<II", d, 454) == (2048, 120 * 2048 - 2048 - (120 * 2048 - struct.unpack_from("<I", d, 454)[0] - struct.unpack_from("<I", d, 458)[0])), struct.unpack_from("<II", d, 454))
        if other: b.close(); b.ok(f"{n}: nothing was written to the other disk", hashlib.sha256(b.x.read_bytes()).digest() == h)
    except Exception as e: b.ok(f"{n}: " + repr(e)[-900:], False)
    finally: b.close(); shutil.rmtree(b.d, ignore_errors=True)
    return b.o
def update():
    """With UEFI: a good update, one that hangs (the old version comes back), and one that is damaged on the disk"""
    b = Box("nvme"); n = "UEFI update"
    def stick(test=0, build=0):
        h = bytearray(UPD.read_bytes()); struct.pack_into("<I", h, 8, build); struct.pack_into("<I", h, 412, test); h[32:64] = bytes(32); h[336:400] = bytes(64); h[32:64] = hashlib.sha256(h).digest(); f = b.d / "u.img"; f.write_bytes(h); return ("-drive", f"if=none,format=raw,id=u,file={f}", "-device", "qemu-xhci", "-device", "usb-storage,drive=u")
    try:
        b.up(media="cd").run("install --yes-erase-disk", 60); now = struct.unpack_from("<I", UPD.read_bytes(), 8)[0]
        v = b.up(extra=stick(0, now + 100)); r = v.run("update -y", 60); b.ok(f"{n}: installs", "Ready" in r, r[-150:]); v = b.up(); r = v.run("cat /dev/boot"); time.sleep(1); b.ok(f"{n}: the new version starts", "slot 1" in r and str(now + 100) in r.split("other")[0], r.replace("\n", " | ")); v.run("sleep 3; sync")
        v = b.up(); b.ok(f"{n}: and stays", "slot 1" in v.run("cat /dev/boot"))
        v = b.up(extra=stick(5, now + 200)); v.run("update -y", 60); v = b.up(t=0); time.sleep(12); v = b.up(); r = v.run("cat /dev/boot"); b.ok(f"{n}: after one that hangs, the old one is back", "slot 1" in r and "fellback" in r, r.replace("\n", " | ")); v.run("sleep 3; sync")
        v = b.up(extra=stick(0, now + 300)); v.run("update -y", 60); b.close()
        with open(b.img, "r+b") as f: f.seek((2048 + 3000) * 512); f.write(b"damage" * 50)
        v = b.up(); r = v.run("cat /dev/boot"); b.ok(f"{n}: a damaged one is not started", "slot 1" in r and "fellback" in r, r.replace("\n", " | "))
    except Exception as e: b.ok(f"{n}: " + repr(e)[-900:], False)
    finally: b.close(); shutil.rmtree(b.d, ignore_errors=True)
    return b.o
def odd():
    """PCs without the old timer, with little memory, a lot of memory, and without a display"""
    o = []
    for n, m, mem, extra in (("without a PIT", "q35,pit=off", 256, ()), ("128 MB", "q35", 128, ()), ("6 GB", "q35", 6144, ()), ("i440FX", "pc", 256, ()), ("NVMe behind a bridge", "q35", 256, ("-device", "pcie-root-port,id=rp,chassis=1", "-device", "qemu-xhci,bus=rp"))):
        b = Box("nvme", m=m); b.img.write_bytes((R / "build/lamella.img").read_bytes())
        try:
            v = b.up(mem=mem, extra=extra, disk="bridge" not in n) if "bridge" not in n else b.up(mem=mem, disk=False, extra=("-device", "pcie-root-port,id=rp,chassis=1", "-drive", f"if=none,id=d1,format=raw,file={b.img}", "-device", "nvme,bus=rp,serial=a,drive=d1"))
            t = time.time(); r = v.run("sleep 3; echo yes"); t = time.time() - t; b.ok(f"{n}: starts, and time goes right", "yes" in r and 2.8 < t < 4.5 and "state ok" in v.run("cat /dev/boot"), f"{v.boot_time:.1f} s, 3 s took {t:.1f}, " + v.run("grep K3 /dev/bootlog").split("\t")[-1])
        except Exception as e: b.ok(f"{n}: " + repr(e)[-700:], False)
        finally: b.close(); shutil.rmtree(b.d, ignore_errors=True)
        o += b.o
    return o
def virtualbox():
    """VirtualBox with EFI: start, screen, saving"""
    from vbox import Box as VB; o = []
    for n, bus, fw in (("EFI, SATA", "sata", "efi64"), ("BIOS, SATA", "sata", "bios")):
        v = None; ok = lambda t, g, i="": o.append(("   ok   " if g else "   NG   ") + f"VirtualBox, {n}: {t}" + (f"  {i}" if i else ""))
        try:
            v = VB("vmsvga", mem=256, bus=bus, extra=("--chipset", "ich9", "--firmware", fw)); v.boot(60); ok("starts", "state ok" in v.run("cat /dev/boot"), f"{v.boot_time:.1f} s, " + v.run("grep K4 /dev/bootlog; cat /dev/display").replace("\n", " | ")); v.shot(R / f"build/vbox-{fw}.png"); t = time.time(); v.run("sleep 3"); t = time.time() - t; ok("time goes right", 2.8 < t < 4.5, f"{t:.1f}")
            v.run("echo kept > /home/k; sync"); v.send("poweroff\n"); e = time.time() + 20
            while v.state() != "poweroff" and time.time() < e: time.sleep(.5)
            ok("poweroff turns the power off", v.state() == "poweroff"); v.s.close(); v.start(); v.boot(60); ok("the file is still there", v.run("cat /home/k") == "kept")
        except Exception as e: ok(repr(e)[-700:], False)
        finally:
            if v: v.close()
    return o
T = {"cd-sata": lambda: install("sata", 1, "cd"), "cd-nvme": lambda: install("nvme", 1, "cd"), "stick": lambda: install("sata", 1, "stick", "nvme"), "two": lambda: install("nvme", 1, "cd", "sata"), "bios-sata": lambda: install("sata", 0, "cd"), "bios-nvme": lambda: install("nvme", 0, "cd"), "update": update, "odd": odd, "vbox": virtualbox}
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(2) as ex: r = [x for f in [ex.submit(T[k]) for k in (sys.argv[1:] or T)] for x in (f"{chr(10).join(f.result())}",)]
    print("\n".join(r)); n = "\n".join(r).count("   NG"); print("failed", n); sys.exit(n > 0)
