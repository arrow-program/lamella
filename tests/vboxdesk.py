"""VirtualBox の一時 VM でデスクトップを開き、表示・キー・マウスを確かめる。引数: 画面カード名 (省略時は 3 種類)"""
import concurrent.futures as cf, sys, time
from PIL import Image, ImageChops
from vbox import Box, vb, R, ECHO
def go(gpu):
    o = []; v = None; ok = lambda n, g, i="": o.append(("ok   " if g else "NG   ") + n + (f"  {i}" if i != "" else ""))
    try:
        v = Box(gpu); v.boot(40); f = lambda n: R / f"build/vbd-{gpu}-{n}.png"; stat = lambda: v.run("desktop --stat 2>&1").split()
        def shot(n): v.shot(f(n)); im = Image.open(f(n)).convert("RGB"); im.load(); return im
        v.run("desktop >/tmp/desk.log 2>&1 &"); time.sleep(1.5); st = stat(); ok("起動", st[-1] == "0", " ".join(st)); a = shot("1"); ok("絵が出ている", len(a.getcolors(1 << 24) or range(99)) > 20, a.size)
        v.run("term & sleep 1"); v.keys(ECHO); time.sleep(.7); b = shot("2"); ok("窓とキー入力", ImageChops.difference(a, b).getbbox() is not None and stat()[-1] == "1")
        vb("controlvm", v.name, "setvideomodehint", 1000, 700, 32); time.sleep(1.5); c = shot("3"); ok("ウィンドウの大きさに追従", c.size == (1000, 700), c.size)
        v.run("display 800x600"); time.sleep(1); vb("controlvm", v.name, "setvideomodehint", 1000, 700, 32); time.sleep(1); v.run("display auto"); time.sleep(1); ok("手で選んだ後も、窓に合わせ直せる", shot("3").size == (1000, 700)); ok("   大きさを覚える", v.run("cat /etc/display") == "1000x700")
        try:
            import pythoncom, win32com.client; pythoncom.CoInitialize(); box = win32com.client.Dispatch("VirtualBox.VirtualBox"); s = win32com.client.Dispatch("VirtualBox.Session"); box.FindMachine(v.name).LockMachine(s, 1); m = s.Console.Mouse
            def at(x, y, b=0): m.PutMouseEventAbsolute(x, y, 0, 0, b); time.sleep(.15)
            ok("絶対座標のマウス", m.AbsoluteSupported)
            if m.AbsoluteSupported:
                at(60, 40); at(60, 40, 1); at(60, 40); at(60, 40, 1); at(60, 40); time.sleep(1); ok("アイコンの二度押しで Files", stat()[-1] == "2"); at(400, 35)
            else:
                m.PutMouseEvent(30, 30, 0, 0, 0); time.sleep(.3); ok("相対のマウス", ImageChops.difference(c, shot("3b")).getbbox() is not None)
            s.UnlockMachine()
        except Exception as e: o.append("--   マウスは試せない: " + repr(e)[-200:])
        shot("4"); v.run("free"); ok("記録に誤りなし", v.run("cat /tmp/desk.log") == "")
        v.run("echo desktop > /etc/start; sync"); v.send("reboot\n"); time.sleep(14); ok("再起動しても前の大きさで開く", shot("5").size == (1000, 700), Image.open(f("5")).size)
    except Exception as e: o.append("NG 例外 " + repr(e)[-500:])
    finally:
        if v: v.close()
    return f"== {gpu}\n   " + "\n   ".join(o)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(2) as ex: print("\n".join(ex.map(go, sys.argv[1:] or ["vmsvga", "vboxvga", "vboxsvga"])))
