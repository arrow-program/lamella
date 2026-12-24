"""Update window (QEMU), updates by USB in VirtualBox, and moving on from the disk of an older version. Arguments: gui / setgui / vbox / migrate"""
import pathlib, struct, sys, time, zipfile
from vm import R
from update import pack, usbimg, OLD
from desktop import Desk, BIN, win
def gui():
    f = R / "build/tmp-usb.img"; f.write_bytes(usbimg.make(pack("9.1", 100), kind="fat32")); d = Desk(extra=("-device", "qemu-xhci,id=x")); c, v = d.c, d.v
    try:
        d.start(); n = d.stat()[2]; v.mon(f"drive_add 0 if=none,id=d1,format=raw,file={str(f)}".replace("\\", "/")); v.mon("device_add usb-storage,bus=x.0,id=s1,drive=d1"); d.ok("the update window opens when a stick is plugged in", d.wait(lambda: d.stat()[2] == n + 1, 8)); time.sleep(.5); d.same("Update window"); d.shot("up1")
        x, y = 130 + 1, 46 + 32; c.click(x + 80, y + 218); time.sleep(.4); d.shot("up2"); d.ok("Install works", d.wait(lambda: "other" in (t := v.run("cat /dev/boot")) and "9.1" in t, 30)); time.sleep(1); d.shot("up3"); d.same("window when done"); d.ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close(); f.unlink()
    return "== Update window\n   " + "\n   ".join(d.o)
def setgui():
    """Installs an update from Settings, restarts, and checks for the new version"""
    f = R / "build/tmp-usb2.img"; f.write_bytes(usbimg.make(pack("9.2", 100), kind="fat32")); d = Desk(extra=("-device", "qemu-xhci,id=x", "-drive", f"if=none,id=d1,format=raw,file={f}", "-device", "usb-storage,bus=x.0,drive=d1")); c, v = d.c, d.v
    try:
        d.start(); time.sleep(1.5); n = d.stat()[2]; d.ok("only one update window", n == 2, n); v.run("settings update > /dev/null 2>&1 &"); d.wait(lambda: d.stat()[2] == n + 1, 8); time.sleep(1.5); X, Y = win(d.shot("set-new")); d.same("window with the update found")
        c.click(X + 276, Y + 204); time.sleep(.25); d.shot("set-prog"); d.ok("Install in Settings works", d.wait(lambda: "other" in (t := v.run("cat /dev/boot")) and "9.2" in t, 30)); time.sleep(1); d.shot("set-done"); d.same("window when done"); d.ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close(); f.unlink()
    return "== Update from Settings\n   " + "\n   ".join(d.o)
def vbox():
    from vbox import Box, vb; o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + f"  {i}"); f = R / "build/tmp-usbv.img"; f.write_bytes(usbimg.make(pack("9.1", 100)))
    try:
        v = Box("vboxvga", extra=("--usb-xhci", "on")); v.boot(40); vb("controlvm", v.name, "poweroff"); time.sleep(2); v.s.close(); u = v.dir / "u.vdi"; vb("convertfromraw", f, u, "--format", "VDI"); vb("storagectl", v.name, "--name", "U", "--add", "usb"); vb("storageattach", v.name, "--storagectl", "U", "--port", 0, "--device", 0, "--type", "hdd", "--medium", u); v.start(); v.boot(40); time.sleep(1)
        r = v.run("update -y", 60); ok("installs from USB in VirtualBox", "Ready." in r, "" if "Ready." in r else r[-300:]); v.send("reboot\n"); v.until("Lamella", 40); v.boot(40); t = v.run("cat /dev/boot"); ok("the new version starts by itself", "this" in t and "9.1" in t.split("this")[1].split("\n")[0], t.replace("\n", " | "))
    except Exception as e: o.append("NG exception " + repr(e)[-700:])
    finally:
        if v: v.close(); vb("closemedium", "disk", v.dir / "u.vdi", ok=False)
        f.unlink()
    return "== VirtualBox\n   " + "\n   ".join(o)
def vnet():
    """Can the card of VirtualBox reach the real GitHub"""
    from vbox import Box; o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + f"  {i}")
    try:
        v = Box("vboxvga", extra=("--nic1", "nat", "--nictype1", "82540EM", "--cableconnected1", "on")); v.boot(40); r = v.run("net dhcp", 20); ok("gets an address", "state ready" in r, r.replace("\n", " | ")[:150]); ok("connects to the real GitHub over TLS", "github.com" not in (r := v.run("time update --check", 40)) and ("signed" in r or "up to date" in r), r.replace("\n", " | ")[-260:])
    except Exception as e: o.append("NG exception " + repr(e)[-700:])
    finally:
        if v: v.close()
    return "== Network of VirtualBox\n   " + "\n   ".join(o)
def migrate():
    """Moves a disk with the old layout (a single system) to the current one with vboxupdate.py"""
    from vbox import Box, vb; sys.path.insert(0, str(R / "tools")); import vboxupdate; o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + f"  {i}"); old = R / "build/tmp-old.img"
    try:
        old.write_bytes(zipfile.ZipFile(R / "build/old-layout.zip").read("lamella/build/lamella.img")); v = Box("vboxvga", img=old); v.boot(40); ok("start the old version", "missing" in v.run("ls /dev/boot 2>&1") or "No such" in v.run("ls /dev/boot 2>&1")); v.run("echo keep > /home/m"); v.send("poweroff\n"); t = time.time()
        while v.state() != "poweroff" and time.time() - t < 15: time.sleep(.5)
        time.sleep(1); v.s.close(); vboxupdate.update(v.name); v.start(); v.boot(40); ok("now this version, and /home is kept", v.run("cat /home/m") == "keep" and OLD in v.run("cat /dev/boot"), v.run("cat /dev/boot").replace("\n", " | "))
    except (Exception, SystemExit) as e: o.append("NG exception " + repr(e)[-700:])
    finally:
        if v:
            v.close()
        old.unlink(missing_ok=True)
    return "== Moving from the old version\n   " + "\n   ".join(o)
if __name__ == "__main__":
    for k in sys.argv[1:] or ("gui", "setgui", "vbox"): print(globals()[k](), flush=True)
