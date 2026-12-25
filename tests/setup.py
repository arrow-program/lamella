"""The installer with pictures, the sign in screen and Settings > Users: python tests/setup.py. Pictures go to build/setup-*.png"""
import pathlib, re, sys, tempfile, time
from vm import VM, R
from iso import ISO
from resize import Vnc, port
P = r"lamell.{0,20}:.{0,30}[#$] (\x1b\[K)?"; O = []; bad = 0
def ok(n, g, i=""):
    global bad; bad += not g; O.append(("ok   " if g else "NG   ") + n + (f"  {i}" if not g and i != "" else "")); return g
class M:
    def __init__(s, img, extra=(), mem=96): p = port(); s.v = VM(img, mem, extra=("-nodefaults", "-vga", "none", "-device", "virtio-gpu-pci", *extra, "-vnc", f"127.0.0.1:{p - 5900}")); s.c = Vnc(p)
    def shot(s, n):
        from PIL import Image; f = s.v.dir / "wait.png" if n == "wait" else R / f"build/setup-{n}.png"; s.v.shot(f)   # tests run side by side
        for _ in range(20):
            try: return Image.open(f).convert("RGB")
            except (OSError, SyntaxError): time.sleep(.1)
    def keys(s, *k):
        for x in k: s.v.m.sendall(f"sendkey {x}\n".encode()); time.sleep(.09)
    def type(s, t): s.keys(*({" ": "spc", "-": "minus"}.get(c, c) for c in t))
    def ready(s, t=25):
        """Until the card is there: the middle of the screen has the color of a panel"""
        e = time.time() + t
        while time.time() < e:
            im = s.shot("wait")
            if im and im.width >= 800 and (38, 44, 58) in {im.getpixel((im.width // 2 + d, im.height // 2 + 100)) for d in (-190, -180, 0, 150)}: time.sleep(.3); return True
            time.sleep(.3)
        return False
def find(im):
    """Place of the contents of the front window: under a title bar in the main color"""
    for y in range(4, im.height - 60):
        x = next((x for x in range(4, im.width - 300, 2) if all(im.getpixel((x + k, y)) == (0x5a, 0xa9, 0xe6) for k in (0, 200, 280))), 0)
        if x:
            while im.getpixel((x, y)) == (0x5a, 0xa9, 0xe6): y += 1
            return x, y
    return 0, 0
def text(m):
    """Esc while starting: sign in in the text screen"""
    for _ in range(40):
        m.v.esc()
        try: return m.v.until("Name: ", .8)
        except TimeoutError: pass
    raise TimeoutError("no text sign in")
def cli():
    """The text installer: command line only, with a user"""
    d = pathlib.Path(tempfile.mkdtemp(prefix="lamset-")); e = d / "e.img"; e.write_bytes(b""); 
    with open(e, "r+b") as f: f.truncate(80 << 20)
    v = VM(e, 40, extra=("-cdrom", ISO, "-boot", "d"))
    try:
        v.until(P, 40); v.send("install\n")
        for w, s in (("Enter: 1.*: ", "3"), ("Enter to go on.*: ", ""), ("Your name.*: ", "Kim"), ("small letters.*Your name.*: ", "kim"), ("Password.*: ", "x y"), ("Again: ", "x y"), ("Type yes to start: ", "yes")): v.until(w, 20); v.send(s + "\n")
        v.until("is installed", 60); v.until(P); v.run("true"); time.sleep(.5); import shutil; shutil.copy(v.img, d / "t.img"); v.close(); v = VM(d / "t.img", 40); v.until("Name: ", 30); v.send("kim\n"); v.until("Password: "); v.send("x y\n"); v.until(P); g = user(v, "id; ls /bin/desktop /lamella/fonts; free"); ok("text installer with 40 MB: command line only, with a user", "uid=1000(kim)" in g and g.count("No such") == 2, g)
    except Exception as x: ok("cli: " + repr(x)[-600:], False)
    finally: v.close()
def user(v, cmd): v.send(cmd + "\necho @@''E\n"); r = v.until("@@E", 15); v.until(r"[#$] (\x1b\[K)?", 5); return r
def main():
    d = pathlib.Path(tempfile.mkdtemp(prefix="lamset-")); e = d / "e.img"
    with open(e, "wb") as f: f.truncate(80 << 20)
    m = M(e, ("-cdrom", ISO, "-boot", "d"))
    try:
        ok("the installer opens by itself", m.ready()); a = m.shot("0-welcome"); w, h = a.size; x0, y0 = (w - 560) // 2, (h - 470) // 2; btn = lambda x, y=470 - 65: m.c.click(x0 + x, y0 + y)
        btn(460); m.shot("1-disk"); btn(460); m.shot("2-style"); btn(460); m.shot("2-parts"); btn(460); time.sleep(.3); m.shot("3a-computer"); m.keys("backspace"); m.type("x"); m.keys("tab"); [m.keys("down") for _ in range(15)]; m.shot("3a-computer-tz"); btn(460); time.sleep(.3); m.type("Ann".lower()); m.keys("tab"); m.type("pw one"); m.keys("tab"); m.type("pw two"); m.keys("ret"); time.sleep(.3); m.shot("3-account-wrong")
        for _ in range(3): m.keys("backspace")
        m.type("one"); m.c.click(x0 + 60, y0 + 318); m.shot("3-account"); m.keys("tab", "tab", "tab", "tab"); m.shot("3-account-focus"); btn(460); time.sleep(.3); m.shot("4-ready"); btn(460); t = time.time(); time.sleep(.5); n = 0
        while time.time() - t < 25:
            im = m.shot(f"5-run{n % 8}"); n += 1
            if im and {im.getpixel((w // 2 + d, y0 + 470 - 98)) for d in (-85, 85)} == {(143, 208, 255)}: break
        else: ok("the installation ends", False)
        m.shot("6-done"); O.append(f"     installed in {time.time() - t:.0f} s, {n} pictures"); img = m.v.img; keep = d / "disk.img"; import shutil; time.sleep(.5); shutil.copy(img, keep); m.v.close()
        m = M(keep, mem=64); ok("the sign in screen comes after the restart", m.ready()); m.shot("7-login"); m.type("nope"); m.keys("ret"); time.sleep(1.5); m.shot("7-login-wrong"); m.type("pw one"); m.keys("ret"); time.sleep(2.5); a = m.shot("8-desktop"); ok("the desktop opens", a.getpixel((a.width // 2, a.height - 20)) == (15, 26, 51), a.getpixel((a.width // 2, a.height - 20)))
        m.keys("meta_l-r"); time.sleep(1.2); m.type("id "); m.keys("shift-dot"); m.type("o"); m.keys("ret"); m.type("settings users"); m.keys("ret"); time.sleep(1.2); a = m.shot("9-users"); X, Y = find(a); ok("the page Users", X > 0)
        m.c.click(X + 265, Y + 250); time.sleep(1.2); m.shot("9-ask"); m.type("bad"); m.keys("ret"); time.sleep(1.8); m.shot("9-ask-wrong"); m.type("pw one"); m.keys("ret"); time.sleep(1.5); m.shot("9-newuser"); m.type("bob"); m.keys("tab"); m.type("b2"); m.keys("tab"); m.type("b2"); m.keys("ret"); time.sleep(1.2); m.shot("9-users2")
        m.c.click(m.shot("wait").width // 2, 10); m.keys("ctrl-shift-esc"); time.sleep(1); m.shot("9-tasks"); m.keys("alt-f4"); time.sleep(.4); m.keys("meta_l"); time.sleep(.5); m.shot("9-menu"); a = m.shot("wait"); m.c.click(100, a.height - 40 - 8 - 4 - 34 * 3 + 17); time.sleep(1); ok("signing out leads back to the sign in screen", m.ready(8)); m.shot("9-login2")
        shutil.copy(m.v.img, d / "two.img"); m.v.close(); m = M(d / "two.img", mem=64); r = text(m); m.v.send("ann\n"); m.v.until("Password: "); m.v.send("pw one\n"); m.v.until(P, 10)
        g = user(m.v, "cat o; id bob; hostname; cat /etc/TZ /etc/start; cat /etc/login; ls -ld /home/bob; ls -l /etc/setup; sync"); ok("everything that was asked for is there", all(x in g for x in ("uid=1000(ann)", "uid=1001(bob)", "lamellx", "EST5EDT", "desktop", "drwx------", "No such")) and "auto" not in g.split("EST5EDT")[1].split("ls")[0], g)
        # again over the old one, keeping /home, only the command line
        img = d / "again.img"; time.sleep(.5); shutil.copy(m.v.img, img); m.v.close(); m = M(img, ("-cdrom", ISO, "-boot", "d")); ok("the installer again", m.ready()); m.c.click(x0 + 230, y0 + 265); time.sleep(.3); m.shot("a0-contrast"); m.c.click(x0 + 230, y0 + 265); m.keys("tab"); btn(460); time.sleep(.3); m.shot("a1-keep"); btn(460); m.c.click(x0 + 200, y0 + 300); time.sleep(.2); m.shot("a2-style"); btn(460); time.sleep(.2); m.shot("a3-parts"); btn(460); btn(460); time.sleep(.2); m.type("ann"); btn(460); time.sleep(.2); m.shot("a4-ready"); btn(460); time.sleep(12); m.shot("a5-done"); shutil.copy(m.v.img, d / "cli.img"); m.v.close()
        m = M(d / "cli.img", mem=48); m.v.until(P, 30); g = user(m.v, "id; ls -l /home/ann/o /home; ls /bin/desktop; ls /home/ann/o && sudo whoami"); ok("command line only, no password, the old files are mine again", all(x in g for x in ("uid=1000(ann)", "ann      ann", "No such", "root")), g)
        return m, d, keep
    except Exception as x: ok("setup: " + repr(x)[-600:], False); m.v.close(); return None, d, None
if __name__ == "__main__":
    import threading; t = threading.Thread(target=cli); t.start(); m, d, k = main(); t.join()
    if m: m.v.close()
    print("\n".join(O)); print("NG:", bad); sys.exit(bool(bad))
