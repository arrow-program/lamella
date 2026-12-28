"""Tests of the desktop: works with mouse and keyboard and checks the screen, the processes and how much is drawn. --fuzz=N sets the number of random actions"""
import concurrent.futures as cf, pathlib, random, re, sys, time
from PIL import Image, ImageChops
from vm import VM, R
from resize import Vnc, port
import os
BIN = pathlib.Path(os.environ.get("LAMELLA_IMG", R / "build/lamella.img"))
class Desk:
    def __init__(s, dev="virtio-gpu-pci", mem=64, extra=(), img=None):
        p = port(); s.v = VM(img or BIN, mem, extra=("-nodefaults", "-vga", "none", "-device", dev, *extra, "-vnc", f"127.0.0.1:{p - 5900}")); s.o = []; s.n = 0; s.v.boot(40); s.c = Vnc(p); s.dev = dev
    def why(s, e):
        """When it stopped halfway: how QEMU ended, the record of forced CPU resets (fatal kernel errors), and the last output"""
        time.sleep(.5); f = s.v.dir / "cpu.log"; log = f.read_text(errors="replace") if f.exists() else ""; i = log.find("Triple fault"); return f"NG exception {repr(e)[-500:]}\n   QEMU exit code: {s.v.p.poll()}  resets: {log[i:i + 1200] if i >= 0 else 'none'}\n   last output: {s.v.out[-500:]!r}"
    def start(s): s.v.run("desktop >/tmp/desk.log 2>&1 &"); s.wait(lambda: s.stat()[2] == 0, 8); s.v.run("term &"); s.wait(lambda: s.stat()[2] == 1, 8); time.sleep(.4)
    def wait(s, f, t=5):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(.1)
        return False
    def stat(s):
        r = re.findall(r"^(\d+) (\d+) (-?\d+)$", s.v.run("desktop --stat 2>&1"), re.M); return [int(x) for x in r[-1]] if r else [0, 0, -1]
    def shot(s, name):   # saved in the temporary folder of each VM, read once complete. All but a and b are also kept in build/
        s.n += 1; f = s.v.dir / f"{s.n}.png"; s.v.shot(f)
        for _ in range(30):
            try: im = Image.open(f).convert("RGB"); break
            except (OSError, SyntaxError): time.sleep(.1)
        f.unlink(missing_ok=True)
        if name not in ("a", "b"):
            try: im.save(R / f"build/desk-{s.dev}-{name}.png")
            except OSError: pass
        return im
    def ok(s, name, good, info=""): s.o.append(("ok   " if good else "NG   ") + name + (f"  {info}" if info != "" else "")); return good
    def same(s, name):
        """Not a single pixel changes when everything is drawn again = nothing was left undrawn"""
        time.sleep(.3); a = s.shot("a"); s.v.run("desktop --redraw"); time.sleep(.4); b = s.shot("b"); d = ImageChops.difference(a.crop((0, 0, a.width, a.height - 40)), b.crop((0, 0, b.width, b.height - 40))).getbbox() if a.size == b.size else "different size"; return s.ok(name, d is None, d or "")
    def keys(s, t):
        for k in t.split(): s.v.mon("sendkey " + k)
    def ps(s): return s.v.run("ps")
def basic():
    d = Desk(); c = d.c; v = d.v
    try:
        m0 = int(v.run("free | tail -n 1").split()[2][:-1]); d.start(); d.ok("start and terminal", d.stat()[2] == 1, f"memory +{int(v.run('free | tail -n 1').split()[2][:-1]) - m0}KB"); d.same("right after the start")
        d.keys("e c h o spc h i shift-dot slash t m p slash q ret"); d.ok("keys reach the shell in the window", d.wait(lambda: v.run("cat /tmp/q 2>/dev/null") == "hi"))
        q = []
        for _ in range(2): a = d.stat(); d.keys("a b c"); time.sleep(.3); q.append((d.stat()[0] - a[0]) // 3)   # the clock may redraw when the minute changes, so take the smaller one
        d.ok("drawn for each typed character", min(q) < 600, f"{min(q)} pixels"); d.keys("ctrl-c")
        a = d.stat(); c.drag(300, 32, 340, 72, 8); b = d.stat(); d.ok("move a window", True, f"for each move {(b[0] - a[0]) // 8} pixels (the window is {650 * 425})"); d.same("after the move")
        c.drag(787, 479, 640, 380); d.same("drag the edge to shrink");
        d.keys("b u s y b o x spc s t t y spc s i z e shift-dot slash t m p slash s ret"); d.ok("columns of the terminal follow", d.wait(lambda: re.match(r"^\d+ \d+$", v.run("cat /tmp/s 2>/dev/null")) and v.run("cat /tmp/s") != "24 80"), v.run("cat /tmp/s"))
        c.click(300, 72, 2); d.same("double-click maximizes"); c.click(300, 12, 2); d.same("and again restores")
        c.click(20, 580); d.same("menu"); c.click(68, 293); d.ok("Files from the menu", d.wait(lambda: d.stat()[2] == 2)); d.same("2 windows")
        d.keys("meta_l"); time.sleep(.3); c.click(68, 327); d.ok("Settings from the menu", d.wait(lambda: d.stat()[2] == 3)); d.same("3 windows"); d.shot("three")
        d.keys("alt-tab"); d.same("Alt+Tab"); d.keys("alt-f4"); d.ok("Alt+F4 closes", d.wait(lambda: d.stat()[2] == 2)); d.same("after closing")
        d.keys("meta_l-left"); d.same("Win+Left fills the left half"); im = d.shot("snap"); d.keys("meta_l-down"); d.same("Win+Down restores"); d.keys("meta_l-d"); time.sleep(.3); d.same("Win+D hides everything"); d.keys("alt-tab alt-tab"); d.same("show hidden windows")
        c.drag(400, 40, 799, 300); d.same("to the right edge"); c.click(700, 560, 1); c.ptr(790, 560, 4); c.ptr(790, 560); d.same("right button")
        d.keys("meta_l-d"); time.sleep(.3); c.ptr(500, 300, 4); c.ptr(500, 300); time.sleep(.2); d.shot("ctx"); d.same("right click on an empty place"); c.ptr(520, 320); d.same("point at an item"); d.keys("esc"); c.click(50, 50, 1); d.same("select an icon"); d.keys("alt-tab alt-tab")
        c.click(120, 580); d.same("switch with the taskbar"); c.click(120, 580); d.same("hide and show with the taskbar")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== Actions\n   " + "\n   ".join(d.o)
def robust():
    d = Desk(); c = d.c; v = d.v
    try:
        d.start(); v.run("files &"); d.wait(lambda: d.stat()[2] == 2)
        # the screen survives when an app crashes
        pid = re.findall(r"^\s*(\d+).* term$", d.ps(), re.M); v.run("term & sleep 1"); d.ok("start term from the serial side", d.wait(lambda: d.stat()[2] == 3)); new = [p for p in re.findall(r"^\s*(\d+).* term$", d.ps(), re.M) if p not in pid]; v.run(f"kill -9 {new[0]}"); d.ok("the window of a crashed app goes away", d.wait(lambda: d.stat()[2] == 2)); d.same("after the crash")
        d.ok("the shell inside is gone too", d.wait(lambda: len(re.findall(r"-sh$", d.ps(), re.M)) <= 3), len(re.findall(r"-sh$", d.ps(), re.M)))
        c.size(1024, 700); time.sleep(.5); d.ok("change the size of the screen", d.shot("big").size == (1024, 700)); d.same("after changing the size"); c.size(800, 600); time.sleep(.5); d.same("the original size")
        # opening and closing again and again does not use more memory
        mem = lambda: int(v.run("sleep 0.5; free | tail -n 1").split()[2][:-1]); v.run("files & sleep 1"); 
        def cyc():
            v.run("for i in 1 2 3 4 5; do files /bin & p=$!; sleep 0.4; kill $p; done", 20); time.sleep(.5)
        cyc(); m1 = mem(); cyc(); cyc(); m2 = mem(); d.ok("open and close a window 10 times", m2 - m1 < 100, f"{m1} -> {m2} KB")
        i0 = re.search(r"\S+ /?\S*desktop", d.ps()); a = d.stat(); time.sleep(3); b = d.stat(); d.ok("draws nothing while idle", b[0] - a[0] < 3000, b[0] - a[0])
        # run a full-screen program in the terminal. Closing it also ends the program
        v.run("term edit /etc/motd & sleep 1"); d.shot("edit"); k = "edit /etc/motd"; d.ok("edit in the terminal", len(re.findall(k, d.ps())) == 2); d.keys("alt-f4"); d.ok("closing ends the edit inside", d.wait(lambda: k not in d.ps())); v.run("term /windows/hello.exe & sleep 1.5"); d.shot("win"); d.ok("a Windows program in a window", "hello.exe" in d.ps()); d.keys("spc")
        # back to the text screen even if the server crashes
        p = re.search(r"^\s*(\d+).* desktop", d.ps(), re.M)[1]; v.run(f"kill -9 {p}"); time.sleep(1); left = [x for x in d.ps().split("\n") if re.search(r" (term|files|settings)\b", x) and x.split()[2] != "Z"]; d.ok("apps end when the server is killed", not left, left); im = d.shot("console"); d.ok("back to the text screen", im.getpixel((790, 590)) == (0, 0, 0) and im.getbbox() is not None)
        d.start(); d.ok("can be started again", d.stat()[2] == 1); c.click(20, 580); c.click(68, 453); d.ok("Back to console", d.wait(lambda: "desktop" not in d.ps())); 
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== Robustness\n   " + "\n   ".join(d.o)
def fuzz(seed, n):
    d = Desk(); g = random.Random(seed); c = d.c; W, H = 800, 600
    try:
        d.start(); d.v.run("files /bin & settings & term & sleep 2"); bad = 0
        for i in range(n):
            k = g.randrange(12); x, y = g.randrange(W), g.randrange(H)
            if k < 6: c.drag(x, y, g.randrange(W), g.randrange(H), 4)
            elif k < 8: c.click(x, min(y, H - 44), g.choice((1, 1, 2)))
            elif k == 11 and g.random() < .5: d.keys(g.choice(("meta_l-left", "meta_l-right", "meta_l-up", "meta_l-down", "meta_l esc")))
            elif k == 8: d.keys("alt-tab")
            elif k == 9: c.click(60 + g.randrange(4) * 160, H - 12)
            elif k == 10: c.ptr(x, y, 8); c.ptr(x, y)
            else: d.v.run(["files /linux &", "settings &", "term &"][g.randrange(3)])
            if i % 5 == 4 and not d.same(f"random actions {i + 1} times"): bad += 1
            if d.stat()[2] < 0: d.ok(f"{i}: the server stopped at this action", False, d.v.run("cat /tmp/desk.log")); break
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    ng = [x for x in d.o if x.startswith("NG")]; return f"== Random actions seed={seed}: {len(d.o)} comparisons, differences {len(ng)}" + "".join("\n   " + x for x in ng)
def win(im):
    """Top left of the contents of the front window (found by the color of the title bar)"""
    p = im.load(); T = {(0x5a, 0xa9, 0xe6), (0x20, 0xa0, 0x96)}
    for y in range(12, 540):
        r = [x for x in range(im.width) if p[x, y] in T]
        if len(r) > 250: return next(x for x in range(im.width) if p[x, y + 12] in T) + 1, y + 32
    raise RuntimeError("window not found")
def text():
    """3 ways to draw text, and Japanese. The share of colored pixels tells which way was used"""
    d = Desk(); c = d.c; v = d.v
    def look(name):   # cut out only the values on the About page and return the number of colors used
        at(60, 390); im = d.shot(name); at(60, 70); return len(im.crop((X + 348, Y + 234, X + 640, Y + 280)).getcolors(1 << 20))
    try:
        v.run("mkdir /tmp/j; echo x > '/tmp/j/\u65e5\u672c\u8a9e\u306e\u30e1\u30e2.txt'; echo x > '/tmp/j/\u30ab\u30bf\u30ab\u30ca ABC.txt'; echo x > /tmp/j/bad$(busybox printf '\\377\\376').txt; desktop >/tmp/desk.log 2>&1 &"); d.wait(lambda: d.stat()[2] == 0, 8)
        v.run("files /tmp/j & sleep 1; settings &"); d.wait(lambda: d.stat()[2] == 2); time.sleep(.8); X, Y = win(d.shot("w")); at = lambda x, y: (c.click(X + x, Y + y), time.sleep(.3)); px = lambda im, x, y: im.getpixel((X + x, Y + y)); conf = lambda: v.run("cat /home/.desktop"); show = lambda: v.run("grep -c . /home/.desktop")
        for i, n in enumerate("Display Appearance Accessibility Keyboard Startup Network Storage Update Users About".split()): at(60, 30 + i * 40); d.same(n)
        at(140, 475); d.same("Advanced"); at(60, 70); sm = look("t-smooth"); at(492, 192); d.same("ClearType"); ct = look("t-clear"); at(268, 192); d.same("dot text"); dt = look("t-dots")
        d.ok("dot text: only 2 colors", dt == 2, dt); d.ok("Smooth: shades of one color", 20 < sm <= 256, sm); d.ok("ClearType: a different strength for each color", ct > sm * 2, ct)
        at(492, 192); d.ok("the setting stays", conf() == "text 2\ncolor 0\nsettings advanced"); at(140, 475)
        im = d.shot("blue"); at(576, 83); d.same("switch to teal"); jm = d.shot("teal"); d.ok("the title bar changes color", im.getpixel((X + 200, Y - 18)) == (0x5a, 0xa9, 0xe6) and jm.getpixel((X + 200, Y - 18)) == (0x20, 0xa0, 0x96)); d.ok("the setting stays (color)", conf() == "text 2\ncolor 1\nwas 1")
        d.keys("alt-f4"); time.sleep(.5); d.shot("t-jp"); d.same("Japanese file names"); d.ok("the server is still running", d.stat()[2] == 1)
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== Text\n   " + "\n   ".join(d.o)
def settings():
    """Settings: high contrast, large pointer, keyboard only, actions that ask first"""
    d = Desk(); c = d.c; v = d.v
    try:
        d.start(); v.run("printf 'text 2\\ncolor 1\\nwas 1\\n' > /home/.desktop; settings &"); d.wait(lambda: d.stat()[2] == 2); time.sleep(.8); X, Y = win(d.shot("w")); at = lambda x, y: (c.click(X + x, Y + y), time.sleep(.3)); px = lambda im, x, y: im.getpixel((X + x, Y + y)); conf = lambda: v.run("cat /home/.desktop")
        at(60, 110); at(590, 83); d.same("high contrast"); d.shot("hc"); d.ok("   stays", conf() == "text 2\ncolor 2\nwas 1"); at(590, 149); d.same("large pointer"); d.shot("hc-big"); d.ok("   stays", "pointer 1" in conf()); c.ptr(X + 300, Y + 380); d.same("   after moving it"); at(590, 149); at(590, 83); d.ok("   the old color returns when turned off", conf() == "text 2\ncolor 1\nwas 1")
        at(60, 150); at(578, 83); d.ok("layout to US", v.run("cat /dev/keymap") == "us"); d.keys("alt-f4"); time.sleep(.4); v.run("keymap us; settings keyboard & sleep 1"); k = d.shot("k"); X, Y = win(k); q = (px(k, 420, 83), px(k, 534, 83)); d.ok("US is still selected after opening again", q == ((0x3a, 0x44, 0x59), (0x6e, 0xdc, 0xcd)), q); v.run("keymap jp"); at(60, 70); at(472, 83); d.same("back to blue"); d.ok("   stays", conf() == "text 2\ncolor 0")
        # without the mouse: Tab to Accessibility, open it, turn High contrast on and off
        at(60, 70); d.keys("tab"); d.keys("shift-tab"); d.keys("down"); d.keys("up"); d.keys("down"); time.sleep(.2); d.shot("kb"); d.same("focus moves with the keys"); d.keys("ret"); time.sleep(.3); d.keys("right"); time.sleep(.2); d.shot("kb2"); d.same("   into the page"); d.keys("spc"); time.sleep(.4); d.ok("high contrast with the keys alone", "color 2" in conf(), conf()); d.keys("spc"); time.sleep(.3); d.ok("   and off again", "color 0" in conf(), conf()); d.keys("left"); d.keys("up"); d.keys("ret"); time.sleep(.3); d.same("   left arrow returns to the list"); d.keys("shift-tab"); d.same("   Shift+Tab")
        at(60, 190); at(480, 83); d.ok("Startup: desktop", v.run("cat /etc/start") == "desktop"); d.shot("set-start"); at(576, 83); d.ok("   shell", v.run("cat /etc/start") == "shell"); d.same("   display"); v.run("rm /etc/start"); at(60, 310); at(276, 130); d.wait(lambda: 0, 2); d.shot("set-online"); d.same("Check online (no line)")
        at(140, 475); v.run("echo x > /etc/zz"); at(60, 270); at(304, 232); d.shot("set-sure"); d.ok("asks before undoing", "zz" in v.run("cat /dev/changes") and d.stat()[2] == 2); d.same("the question is shown"); at(460, 232); d.same("cancel")
        d.ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    return "== Settings\n   " + "\n   ".join(d.o)

def select():
    """Selection box on the Display page: open, choose and cancel with mouse and keys. The screen size and the FPS limit change"""
    d = Desk(); c = d.c; v = d.v
    try:
        d.start(); v.run("settings display &"); d.wait(lambda: d.stat()[2] == 2); time.sleep(.8); size = lambda: v.run("display").split()[1]; pos = lambda n="w": win(d.shot(n)); X, Y = pos(); fit = "auto" if v.run("display auto >/dev/null 2>&1; echo $?") == "0" else ""; time.sleep(.6); X, Y = pos(); s0 = size(); k = 1 if fit else 0
        opn = lambda: (c.click(X + 540, Y + 83), time.sleep(.3)); item = lambda i: (X + 540, Y + 121 + 28 * (i + k)); opn(); a = d.shot("sel"); d.same("open the list"); c.ptr(*item(2)); time.sleep(.2); b = d.shot("sel-hot"); q = [m.getpixel((X + 620, item(i)[1])) for m in (a, b) for i in (0, 2)]; d.ok("the item under the mouse is colored", q[0] == q[3] != q[1] == q[2], q); d.same("   nothing left undrawn")
        c.click(X + 300, Y + 300); time.sleep(.3); d.ok("a click outside only closes it", size() == s0, size()); d.same("   after closing"); opn(); c.click(*item(1)); d.ok("choosing changes it", d.wait(lambda: size() == "1024x768"), size()); time.sleep(.5); d.shot("sel-new"); d.same("   display")
        X, Y = pos(); d.keys("down up"); time.sleep(.2); d.keys("ret"); time.sleep(.4); d.shot("sel-key"); d.same("open with a key"); d.keys("down ret"); d.ok("choose with a key", d.wait(lambda: size() == "1280x720"), size()); time.sleep(.4); d.keys("ret"); time.sleep(.3); d.keys("up esc"); time.sleep(.3); d.ok("Esc cancels", size() == "1280x720", size()); d.same("   after closing")
        X, Y = pos(); c.click(X + 236 + 100, Y + 54 + 66 + 58 + 16); time.sleep(.4); d.ok("FPS limit", "fps 120" in v.run("cat /home/.desktop"), v.run("cat /home/.desktop").replace("\n", " / ")); d.shot("sel-fps"); d.ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    return "== Selection box\n   " + "\n   ".join(d.o)

def motion():
    """Animations: a step in between is really drawn, the end is the same as without, and Off draws no steps. The task manager and the settings of the wheel and pointer"""
    d = Desk(); c = d.c; v = d.v
    try:
        steps = lambda: int(re.search(r"moving (\d+)", v.run("desktop --stat"))[1]); v.run("echo 'anim 3' > /home/.desktop"); d.start(); p = re.search(r"^\s*(\d+).* desktop", d.ps(), re.M)[1]; a = d.shot("a"); v.run(f"files & sleep 0.1; kill -STOP {p}"); b = d.shot("mid"); v.run(f"kill -CONT {p}"); time.sleep(.8); e = d.shot("b")
        q = [im.getpixel((400, 470)) for im in (a, b, e)]; d.ok("a window fades in", q[1] not in (q[0], q[2]) and q[0] != q[2], q); d.same("   the end"); n = steps(); d.keys("alt-f4"); time.sleep(.7); d.ok("a window fades out", steps() > n, f"{steps() - n} steps"); d.same("   the end")
        d.keys("meta_l-up"); d.same("maximize"); d.keys("meta_l-down"); d.same("restore"); d.keys("meta_l-down"); d.same("minimize"); d.keys("alt-tab"); d.same("show again"); d.keys("meta_l"); d.same("menu"); d.keys("esc"); d.same("close the menu"); v.run("files & sleep .05; kill $!"); time.sleep(.4); d.same("closed while opening"); d.keys("meta_l-left meta_l-right meta_l-up meta_l-down"); d.same("one after another")
        v.run("settings appearance & sleep 1"); X, Y = win(d.shot("mo-set")); c.click(X + 540, Y + 149); time.sleep(.5); c.click(X + 540, Y + 187); time.sleep(.6); d.ok("Animations: Off", "anim 0" in v.run("cat /home/.desktop"), v.run("cat /home/.desktop").replace("\n", " / ")); n = steps(); d.keys("alt-f4"); time.sleep(.3); d.ok("   no steps when off", steps() == n); d.same("   the end")
        # task manager: a busy program is on top, is ended with the button, and Lamella itself cannot be
        v.run("(while :; do :; done) & echo $! > /tmp/p"); d.keys("ctrl-shift-esc"); d.ok("Ctrl+Shift+Esc opens the task manager", d.wait(lambda: d.stat()[2] == 2)); time.sleep(2.5); X, Y = win(d.shot("tasks")); busy = lambda: re.search(r"^\s*\d+\s+\d+ R .* -sh$", d.ps(), re.M); d.ok("   something is busy", busy() is not None); c.click(X + 100, Y + 154); time.sleep(.3); d.shot("tasks-sel"); c.click(X + 480, Y + 414); d.ok("   End task ends the busy one", d.wait(lambda: not busy())); d.shot("tasks-end")
        n = v.run("ps"); c.click(X + 60, Y + 125); time.sleep(.3); c.click(X + 100, Y + 154); time.sleep(.2); d.keys("delete"); time.sleep(.5); d.shot("tasks-need"); d.ok("   the desktop cannot be ended", d.stat()[2] == 2); d.keys("alt-f4"); d.ok("   closes", d.wait(lambda: d.stat()[2] == 1))
        # wheel and pointer. Files in a folder with a long list: how far one step of the wheel goes
        v.run("files /linux & sleep .8"); X, Y = win(d.shot("wh0")); c.ptr(X + 300, Y + 200)
        def turn(b): c.ptr(X + 300, Y + 200, b); c.ptr(X + 300, Y + 200); time.sleep(.4); return d.shot("wheel")
        same = lambda a, b: ImageChops.difference(a.crop((0, 0, 800, 560)), b.crop((0, 0, 800, 560))).getbbox() is None; t0 = turn(8); t1 = turn(16); t2 = turn(8); d.ok("the wheel moves the list and back", not same(t0, t1) and same(t0, t2)); v.run("settings mouse & sleep 1"); X2, Y2 = win(d.shot("mouse")); d.same("the page for the mouse")
        c.click(X2 + 590, Y2 + 149); time.sleep(.4); c.click(X2 + 560, Y2 + 215); time.sleep(.3); d.shot("mouse2"); c.click(X2 + 560, Y2 + 253); time.sleep(.4); d.same("   after choosing"); d.ok("the settings are kept together", {"natural 1", "lines 1", "anim 0"} <= set(v.run("cat /home/.desktop").split("\n")), v.run("cat /home/.desktop").replace("\n", " / ")); d.keys("alt-f4"); time.sleep(.4); t3 = turn(8); t4 = turn(16); d.ok("natural scrolling is the other way around", not same(t0, t3) and same(t0, t4))
        d.ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    return "== Movement, tasks, wheel\n   " + "\n   ".join(d.o)

def card(dev, extra, name):
    """Changes the kind of graphics card and mouse, and checks only start, movement and end"""
    d = Desk(dev, extra=extra); c = d.c
    try:
        d.start(); d.ok("start", d.stat()[2] == 1); d.same("right after the start"); c.ptr(400, 300); a = d.shot("m1"); c.ptr(430, 320); c.ptr(460, 340); b = d.shot("m2"); d.ok("the mouse moves the screen", ImageChops.difference(a, b).getbbox() is not None); c.drag(300, 32, 200, 120); d.same("after the move"); d.keys("alt-f4"); d.ok("close", d.wait(lambda: d.stat()[2] == 0)); d.shot(name)
        if name == "ps2":   # the speed of a mouse that only tells how much it moved
            def far(n): [d.v.mon(x) or time.sleep(.2) for x in ("mouse_move -100 -100", "mouse_move 30 50")]; a = d.shot("a"); d.v.mon("mouse_move 40 0"); time.sleep(.2); q = ImageChops.difference(a, d.shot("b")).getbbox(); return q[2] - q[0] - 11
            n = far(0); d.keys("meta_l up up up ret"); d.wait(lambda: "desktop" not in d.ps()); d.v.run("echo 'speed 250' > /home/.desktop"); d.start(); m = far(1); d.ok("pointer speed", n == 40 and m == 100, f"{n} {m}")
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    return f"== {name}\n   " + "\n   ".join(d.o)
def x11():
    """Programs made for X11: requests and answers (tests/xtest.c), then mouse, wheel, keyboard, closing, a window without a frame, and what is left afterwards. The start menu shows installed programs. Needs build.py --test"""
    d = Desk(img=R / "build/test.img"); c = d.c; v = d.v
    try:
        d.start(); r = v.run("xtest", 30); d.ok("protocol", r.endswith("0 failures"), r if "NG" in r or "0 failures" not in r else f"{r.count('ok  ')} checks"); d.ok("   its windows are gone", d.wait(lambda: d.stat()[2] == 1)); d.same("   the screen")
        v.run("xtest wait >/tmp/xt 2>&1 &"); d.ok("ready", d.wait(lambda: "ready" in v.run("cat /tmp/xt"), 12)); X, Y = win(d.shot("x11")); im = d.shot("a"); d.ok("the picture is in the window", im.getpixel((X + 20, Y + 20)) == (255, 0, 0) and im.getpixel((X + 200, Y + 100)) == (255, 255, 255), [im.getpixel((X + a, Y + b)) for a, b in ((20, 20), (200, 100))]); d.ok("menu window at its place", im.getpixel((425, 305)) == (0, 0, 255)); d.same("   put together")
        c.click(X + 50, Y + 60); c.ptr(X + 60, Y + 70); [(c.ptr(X + 60, Y + 70, 16), c.ptr(X + 60, Y + 70)) for _ in range(3)]; d.keys("a"); time.sleep(.3); d.keys("alt-f4"); d.ok("closes", d.wait(lambda: "failures" in v.run("cat /tmp/xt"))); r = v.run("cat /tmp/xt"); d.ok("mouse, wheel, keyboard", r.endswith("0 failures"), "" if "NG" not in r else r[-400:]); d.same("   the screen")
        v.run("mkdir -p /usr/share/applications; printf '[Desktop Entry]\\nName=Test Program\\nExec=/bin/xtest wait %U\\n' > /usr/share/applications/t.desktop"); d.keys("meta_l"); time.sleep(.5); im = d.shot("x11-menu"); d.keys("down"); d.keys("ret"); d.ok("start from the menu", d.wait(lambda: d.stat()[2] == 3, 8)); d.keys("alt-f4"); d.ok("   closes", d.wait(lambda: d.stat()[2] == 1)); v.run("rm /usr/share/applications/t.desktop"); d.same("   the screen")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== X11 programs\n" + "\n".join(d.o)
def clip():
    """The clipboard in the terminal: select with the mouse, copy and paste with the right button and the keys, and nothing gets in that would act as a control key"""
    d = Desk(); c = d.c; v = d.v; put = lambda t: v.run(f"clip '{t}'"); got = lambda: v.run("clip -o; echo")
    try:
        d.start(); X, Y = win(d.shot("clip0")); at = lambda col, row: (X + 4 + col * 8 + 4, Y + 4 + row * 16 + 8); d.keys("c l e a r ret"); time.sleep(.4); d.keys("e c h o spc o n e spc t w o ret"); time.sleep(.4)
        a, b = at(4, 1), at(6, 1); c.drag(*at(0, 1), *b, 4); im = d.shot("clip1"); d.ok("the selection is visible", ImageChops.difference(im, d.shot("a")).getbbox() is None and im.getpixel((at(0, 1)[0] - 4, at(0, 1)[1] - 7)) != im.getpixel((at(20, 1)[0], at(20, 1)[1])))
        c.ptr(*b, 4); c.ptr(*b); d.ok("the right button copies", d.wait(lambda: got() == "one two"), got()); time.sleep(.2)
        put("echo right > /tmp/r"); c.ptr(*b, 4); c.ptr(*b); time.sleep(.3); d.keys("ret"); d.ok("and pastes when nothing is selected", d.wait(lambda: v.run("cat /tmp/r 2>/dev/null") == "right"))
        put("echo keys > /tmp/k"); d.keys("ctrl-shift-v ret"); d.ok("Ctrl+Shift+V", d.wait(lambda: v.run("cat /tmp/k 2>/dev/null") == "keys")); put("echo ins > /tmp/i"); d.keys("shift-insert ret"); d.ok("Shift+Insert", d.wait(lambda: v.run("cat /tmp/i 2>/dev/null") == "ins"))
        c.click(*at(1, 1), 2); d.keys("ctrl-shift-c"); d.ok("double-click selects a word", d.wait(lambda: got() == "one"), got())
        v.run("printf 'echo sa\\003\\033fe > /tmp/c' | clip"); d.keys("ctrl-shift-v ret"); d.ok("no control keys get in", d.wait(lambda: v.run("cat /tmp/c 2>/dev/null").startswith("sa")), v.run("cat /tmp/c"))
        v.run("seq 1 5000 | clip"); d.keys("c a t spc shift-dot slash t m p slash l ret"); time.sleep(.3); d.keys("ctrl-shift-v"); d.wait(lambda: v.run("wc -l < /tmp/l").strip() == "5000", 15); d.keys("ctrl-d"); d.ok("a long text arrives whole", v.run("seq 1 5000 > /tmp/w; cmp /tmp/l /tmp/w && echo same") == "same", v.run("wc /tmp/l"))
        d.keys("e c h o spc z ret"); time.sleep(.3); d.same("the screen"); d.ok("no errors", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== Clipboard\n   " + "\n   ".join(d.o)
if __name__ == "__main__":
    n = next((int(a[7:]) for a in sys.argv if a.startswith("--fuzz=")), 15); pick = [a for a in sys.argv[1:] if a[0] != "-"]
    T = {"basic": (basic,), "robust": (robust,), "text": (text,), "settings": (settings,), "select": (select,), "motion": (motion,), "x11": (x11,), "clip": (clip,), "vga": (card, "VGA", (), "vga"), "ps2": (card, "bochs-display", ("-machine", "pc,vmport=off"), "ps2"), "fuzz1": (fuzz, 1, n), "fuzz2": (fuzz, 2, n)}
    with cf.ThreadPoolExecutor(2) as ex:
        for f in [ex.submit(*T[k]) for k in (pick or T)]: print(f.result(), flush=True)
