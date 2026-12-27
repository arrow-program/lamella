"""Opens the desktop in a temporary VirtualBox VM and checks screen, keys and mouse. Argument: name of the graphics card (3 kinds if left out)"""
import concurrent.futures as cf, sys, time
from PIL import Image, ImageChops
from vbox import Box, vb, R, ECHO
def go(gpu):
    o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + (f"  {i}" if i != "" else ""))
    try:
        v = Box(gpu, extra=("--cpus", "4")); v.boot(40); f = lambda n: R / f"build/vbd-{gpu}-{n}.png"; stat = lambda: v.run("desktop --stat 2>&1").split("\n")[0].split()
        def shot(n): v.shot(f(n)); im = Image.open(f(n)).convert("RGB"); im.load(); return im
        v.run("desktop >/tmp/desk.log 2>&1 &"); time.sleep(1.5); st = stat(); ok("start", st[-1] == "0", " ".join(st)); a = shot("1"); ok("a picture is shown", len(a.getcolors(1 << 24) or range(99)) > 20, a.size)
        v.run("term & sleep 1"); v.keys(ECHO); time.sleep(.7); b = shot("2"); ok("window and keys", ImageChops.difference(a, b).getbbox() is not None and stat()[-1] == "1")
        vb("controlvm", v.name, "setvideomodehint", 1000, 700, 32); time.sleep(1.5); c = shot("3"); ok("follows the size of the window", c.size == (1000, 700), c.size)
        v.run("display 800x600"); time.sleep(1); vb("controlvm", v.name, "setvideomodehint", 1000, 700, 32); time.sleep(1); v.run("display auto"); time.sleep(1); ok("can fit the window again after choosing a size by hand", shot("3").size == (1000, 700)); ok("   remembers the size", v.run("cat /etc/display") == "1000x700")
        try:
            import pythoncom, win32com.client; pythoncom.CoInitialize(); box = win32com.client.Dispatch("VirtualBox.VirtualBox"); s = win32com.client.Dispatch("VirtualBox.Session"); box.FindMachine(v.name).LockMachine(s, 1); m = s.Console.Mouse
            def at(x, y, b=0): m.PutMouseEventAbsolute(x, y, 0, 0, b); time.sleep(.15)
            ok("mouse with absolute coordinates", m.AbsoluteSupported)
            if m.AbsoluteSupported:
                at(60, 40); at(60, 40, 1); at(60, 40); at(60, 40, 1); at(60, 40); time.sleep(1); ok("double-clicking the icon opens Files", stat()[-1] == "2"); at(400, 35)
            else:
                m.PutMouseEvent(30, 30, 0, 0, 0); time.sleep(.3); ok("relative mouse", ImageChops.difference(c, shot("3b")).getbbox() is not None)
            s.UnlockMachine()
        except Exception as e: o.append("--   the mouse cannot be tested: " + repr(e)[-200:])
        shot("4"); v.run("free"); ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
        v.run("echo desktop > /etc/start; sync"); v.send("reboot\n"); time.sleep(14); ok("opens with the last size after a restart", shot("5").size == (1000, 700), Image.open(f("5")).size)
    except Exception as e: o.append("NG exception " + repr(e)[-500:])
    finally:
        if v: v.close()
    return f"== {gpu}\n   " + "\n   ".join(o)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(2) as ex: print("\n".join(ex.map(go, sys.argv[1:] or ["vmsvga", "vboxvga", "vboxsvga"])))
