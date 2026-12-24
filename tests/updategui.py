"""更新画面 (QEMU) と、VirtualBox での USB 更新・前の版のディスクからの移行。引数: gui / setgui / vbox / migrate"""
import pathlib, struct, sys, time, zipfile
from vm import R
from update import pack, usbimg, OLD
from desktop import Desk, BIN, win
def gui():
    f = R / "build/tmp-usb.img"; f.write_bytes(usbimg.make(pack("9.1", 100), kind="fat32")); d = Desk(extra=("-device", "qemu-xhci,id=x")); c, v = d.c, d.v
    try:
        d.start(); n = d.stat()[2]; v.mon(f"drive_add 0 if=none,id=d1,format=raw,file={str(f)}".replace("\\", "/")); v.mon("device_add usb-storage,bus=x.0,id=s1,drive=d1"); d.ok("USB を刺すと更新画面が出る", d.wait(lambda: d.stat()[2] == n + 1, 8)); time.sleep(.5); d.same("更新画面"); d.shot("up1")
        x, y = 130 + 1, 46 + 32; c.click(x + 80, y + 218); time.sleep(.4); d.shot("up2"); d.ok("Install で入る", d.wait(lambda: "other" in (t := v.run("cat /dev/boot")) and "9.1" in t, 30)); time.sleep(1); d.shot("up3"); d.same("終わった画面"); d.ok("記録に誤りなし", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close(); f.unlink()
    return "== 更新画面\n   " + "\n   ".join(d.o)
def setgui():
    """設定画面から更新を入れて、起動し直すと新しい版になるか"""
    f = R / "build/tmp-usb2.img"; f.write_bytes(usbimg.make(pack("9.2", 100), kind="fat32")); d = Desk(extra=("-device", "qemu-xhci,id=x", "-drive", f"if=none,id=d1,format=raw,file={f}", "-device", "usb-storage,bus=x.0,drive=d1")); c, v = d.c, d.v
    try:
        d.start(); time.sleep(1.5); n = d.stat()[2]; d.ok("更新ウィンドウは 1 枚だけ", n == 2, n); v.run("settings update > /dev/null 2>&1 &"); d.wait(lambda: d.stat()[2] == n + 1, 8); time.sleep(1.5); X, Y = win(d.shot("set-new")); d.same("見つけた画面")
        c.click(X + 276, Y + 204); time.sleep(.25); d.shot("set-prog"); d.ok("設定画面の Install で入る", d.wait(lambda: "other" in (t := v.run("cat /dev/boot")) and "9.2" in t, 30)); time.sleep(1); d.shot("set-done"); d.same("終わった画面"); d.ok("記録に誤りなし", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close(); f.unlink()
    return "== 設定画面からの更新\n   " + "\n   ".join(d.o)
def vbox():
    from vbox import Box, vb; o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + f"  {i}"); f = R / "build/tmp-usbv.img"; f.write_bytes(usbimg.make(pack("9.1", 100)))
    try:
        v = Box("vboxvga", extra=("--usb-xhci", "on")); v.boot(40); vb("controlvm", v.name, "poweroff"); time.sleep(2); v.s.close(); u = v.dir / "u.vdi"; vb("convertfromraw", f, u, "--format", "VDI"); vb("storagectl", v.name, "--name", "U", "--add", "usb"); vb("storageattach", v.name, "--storagectl", "U", "--port", 0, "--device", 0, "--type", "hdd", "--medium", u); v.start(); v.boot(40); time.sleep(1)
        r = v.run("update -y", 60); ok("VirtualBox の USB から入る", "Ready." in r, "" if "Ready." in r else r[-300:]); v.send("reboot\n"); v.until("Lamella", 40); v.boot(40); t = v.run("cat /dev/boot"); ok("自動で新しい版に", "this" in t and "9.1" in t.split("this")[1].split("\n")[0], t.replace("\n", " | "))
    except Exception as e: o.append("NG 例外 " + repr(e)[-700:])
    finally:
        if v: v.close(); vb("closemedium", "disk", v.dir / "u.vdi", ok=False)
        f.unlink()
    return "== VirtualBox\n   " + "\n   ".join(o)
def vnet():
    """VirtualBox のカードで本物の GitHub まで届くか"""
    from vbox import Box; o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + f"  {i}")
    try:
        v = Box("vboxvga", extra=("--nic1", "nat", "--nictype1", "82540EM", "--cableconnected1", "on")); v.boot(40); r = v.run("net dhcp", 20); ok("住所をもらう", "state ready" in r, r.replace("\n", " | ")[:150]); ok("本物の GitHub へ TLS でつなぐ", "github.com" not in (r := v.run("time update --check", 40)) and ("signed" in r or "up to date" in r), r.replace("\n", " | ")[-260:])
    except Exception as e: o.append("NG 例外 " + repr(e)[-700:])
    finally:
        if v: v.close()
    return "== VirtualBox のネットワーク\n   " + "\n   ".join(o)
def migrate():
    """前の形 (OS 本体が 1 つ) のディスクを、vboxupdate.py で今の形にする"""
    from vbox import Box, vb; sys.path.insert(0, str(R / "tools")); import vboxupdate; o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + f"  {i}"); old = R / "build/tmp-old.img"
    try:
        old.write_bytes(zipfile.ZipFile(R / "build/old-layout.zip").read("lamella/build/lamella.img")); v = Box("vboxvga", img=old); v.boot(40); ok("前の版で起動", "missing" in v.run("ls /dev/boot 2>&1") or "No such" in v.run("ls /dev/boot 2>&1")); v.run("echo keep > /home/m"); v.send("poweroff\n"); t = time.time()
        while v.state() != "poweroff" and time.time() - t < 15: time.sleep(.5)
        time.sleep(1); v.s.close(); vboxupdate.update(v.name); v.start(); v.boot(40); ok("今の版になり /home が残る", v.run("cat /home/m") == "keep" and OLD in v.run("cat /dev/boot"), v.run("cat /dev/boot").replace("\n", " | "))
    except (Exception, SystemExit) as e: o.append("NG 例外 " + repr(e)[-700:])
    finally:
        if v:
            v.close()
        old.unlink(missing_ok=True)
    return "== 前の版からの移行\n   " + "\n   ".join(o)
if __name__ == "__main__":
    for k in sys.argv[1:] or ("gui", "setgui", "vbox"): print(globals()[k](), flush=True)
