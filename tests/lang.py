"""Languages of the installer: python tests/lang.py [pages|more|again]. pages: pictures in every built-in language. more: a language from a (local) server, bad files, and whether it is still there after installing. Pictures go to build/lang-*.png"""
import http.server, os, pathlib, shutil, sys, tempfile, threading, time
import setup as S
from vm import R
from iso import ISO
sys.path.insert(0, str(R / "tools")); import lang, sign
SEED = os.urandom(32); KEY = sign.public(SEED).hex(); ok = S.ok
def disk(d, mb=80):
    f = pathlib.Path(d) / "d.img"
    with open(f, "wb") as o: o.truncate(mb << 20)
    return f
class UI:
    def __init__(s, m): s.m = m; im = m.shot("wait"); s.x = (im.width - 560) // 2; s.y = (im.height - 470) // 2
    def at(s, x, y, w=.35): s.m.c.click(s.x + x, s.y + y); time.sleep(w)
    def next(s): s.at(460, 405)
    def lang(s, i): s.at(140 + 76 * i + 30, 203, .5)
    def shot(s, n): im = s.m.shot("wait"); im.crop((s.x, s.y, s.x + 560, s.y + 470)).save(R / f"build/lang-{n}.png")
def pages(which=(0, 1, 2, 3)):
    d = tempfile.mkdtemp(prefix="lamlang-"); m = S.M(disk(d), ("-cdrom", ISO, "-boot", "d"))
    try:
        ok("the installer opens", m.ready()); u = UI(m); im = m.shot("wait").crop((u.x + 385, u.y + 192, u.x + 427, u.y + 214)); u.lang(1); u.lang(0); jm = m.shot("wait").crop((u.x + 385, u.y + 192, u.x + 427, u.y + 214)); ok("the name of Korean can be read from the beginning", im.tobytes() == jm.tobytes())
        for i in which:
            c = ("en", "ja", "zh", "ko")[i]; u.lang(i); u.shot(f"{c}-0"); u.next(); u.shot(f"{c}-1"); u.next(); u.shot(f"{c}-2"); u.next(); u.shot(f"{c}-3"); u.next(); u.shot(f"{c}-4"); u.next(); u.shot(f"{c}-5"); u.next(); u.shot(f"{c}-5e"); u.at(200, 405); u.shot(f"{c}-6")
            for _ in range(6): u.at(90, 405, .25)
        u.lang(0); u.at(170, 283); u.lang(1); im = m.shot("wait"); ok("high contrast stays when the language changes", im.getpixel((u.x + 20, u.y + 20)) == (0, 0, 0), im.getpixel((u.x + 20, u.y + 20))); u.shot("ja-contrast"); u.at(170, 283)
        import hashlib; h = {hashlib.sha256((R / f"build/lang-{c}-{p}.png").read_bytes()).digest() for c in ("en", "ja", "zh", "ko") for p in range(7)}; ok("every page looks different in every language", len(h) == 28, len(h))
    except Exception as e: ok("pages: " + repr(e)[-500:], False)
    finally: m.v.close()
def again():
    """The language is still there when a window is opened again (Settings > About > Change), and on the sign in screen"""
    m = S.M(R / "build/lamella.img", mem=96); v = m.v; PRI = (0x8f, 0xd0, 0xff)
    try:
        v.boot(30); v.run("desktop >/dev/null 2>&1 & sleep 3; region & sleep 2.5"); X, Y = S.find(m.shot("wait")); on = lambda i: (lambda p: p[2] > 240 and p[0] > 120)(m.shot("wait").getpixel((X + 24 + 79 * i + 6, Y + 45)))
        ok("English at first", on(0) and not on(1)); m.c.click(X + 24 + 79 + 30, Y + 57); time.sleep(.6); ok("changes at once", on(1) and not on(0)); m.c.click(X + 366, Y + 399); time.sleep(1); v.run("region & sleep 1.5"); X, Y = S.find(m.shot("wait")); ok("still there when opened again", on(1) and not on(0)); m.keys("esc")
        P = [m.shot("wait")]; r = v.run("cat /etc/lang; useradd --no-password ann; startup desktop; sync"); ok("saved", r.startswith("ja\n"), r); D = {}
        for c in ("ja", "en"):
            v.run(f"echo {c} > /etc/lang; sync"); d = pathlib.Path(tempfile.mkdtemp(prefix="lamlang-")) / "d.img"; shutil.copy(v.img, d); n = S.M(d, mem=64); g = n.ready(); time.sleep(.5); D[c] = n.shot("lang-login-" + c); n.v.close(); ok(f"sign in screen: {c}", g)
        w, h = D["ja"].size; q = (w // 2 - 160, h // 2 + 40, w // 2 + 160, h // 2 + 160); ok("the sign in screen is translated", D["ja"].crop(q).tobytes() != D["en"].crop(q).tobytes())
    except Exception as e: ok("again: " + repr(e)[-500:], False)
    finally: v.close()
def more():
    L = [(f.stem, dict(lang.pairs(f))["@name"], f.read_bytes(), b"") for f in sorted((R / "lang").glob("*.txt"))]; good = lang.pack(SEED, L); flip = bytearray(good); flip[5000] ^= 1
    evil = {"flipped": bytes(flip), "other key": lang.pack(os.urandom(32), L), "short": good[:3000], "not a pack": b"<html>" * 100, "path": lang.pack(SEED, [("../x", "Bad", b"a\tb\n", b"")]), "lengths": lang.pack(SEED, [])[:72]}; import struct, hashlib
    p = b"es\0\0\0\0\0\0" + b"X".ljust(32, b"\0") + struct.pack("<II", 0xfffffff0, 0x40) + b"zz"; evil["lengths"] = b"LAMLANG1" + sign.sign(SEED, b"Lamella lang\0" + hashlib.sha256(p).digest()) + p; F = {"/good": good, **{f"/{i}": b for i, b in enumerate(evil.values())}}
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(s, *a): pass
        def do_GET(s): b = F.get(s.path); s.send_response(200 if b else 404); s.send_header("Content-Length", str(len(b or b""))); s.end_headers(); s.wfile.write(b or b"")
    h = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H); threading.Thread(target=h.serve_forever, daemon=True).start(); url = f"http://10.0.2.2:{h.server_port}"
    d = pathlib.Path(tempfile.mkdtemp(prefix="lamlang-")); f = disk(d); m = S.M(f, ("-cdrom", ISO, "-boot", "d", "-nic", "user,model=e1000"))
    try:
        m.v.boot(40); conf = lambda p: m.v.run(f"echo key {KEY} > /etc/update.conf; echo lang {url}{p} >> /etc/update.conf"); m.v.run("rm -f /tmp/r")
        for i, n in enumerate([*evil, "missing"]):
            conf(f"/{i}"); m.v.send("desktop --greet setup; true\n"); ok("card", m.ready()); u = UI(m); u.lang(4); time.sleep(1.5); u.shot(f"bad-{i}"); m.keys("esc"); time.sleep(.4); m.keys("esc"); m.v.until(S.P, 10); r = m.v.run("ls /lamella/lang"); ok(f"refused: {n}", "es.txt" not in r and "x.txt" not in r, r)
        conf("/good"); m.v.send("desktop --greet setup; true\n"); m.ready(); u = UI(m); u.lang(4); time.sleep(1.5); u.shot("more"); codes = [x[0] for x in L]
        for k, c in enumerate(codes):
            if k: u.lang(4); time.sleep(1.2)
            u.at(40 + k % 3 * 162 + 60, 129 + k // 3 * 42, .6); u.shot(f"{c}-0"); u.next(); u.shot(f"{c}-1"); u.next(); u.shot(f"{c}-2"); u.next(); u.shot(f"{c}-3"); u.next(); u.shot(f"{c}-4"); u.next(); u.shot(f"{c}-5"); u.at(200, 405); u.shot(f"{c}-6")
            for _ in range(6): u.at(90, 405, .25)
        k = codes.index("es"); u.lang(4); time.sleep(1.2); u.at(40 + k % 3 * 162 + 60, 129 + k // 3 * 42, .6)
        for _ in range(5): u.next()
        m.type("ana"); m.keys("tab"); m.type("x"); m.keys("tab"); m.type("x"); u.at(60, 318); u.next(); u.shot("es-ready"); u.next(); time.sleep(10); u.shot("es-done"); shutil.copy(m.v.img, d / "two.img"); m.v.close()
        m = S.M(d / "two.img", mem=64); ok("sign in screen", m.ready()); m.shot("lang-es-login"); m.type("x"); m.keys("ret"); time.sleep(2); m.keys("meta_l-r"); time.sleep(1); shutil.copy(m.v.img, d / "three.img"); m.v.close(); m = S.M(d / "three.img", mem=64); S.text(m); m.v.send("ana\n"); m.v.until("Password: "); m.v.send("x\n"); m.v.until(S.P); r = S.user(m.v, "cat /etc/lang; wc -c /lamella/lang/es.txt; cat /etc/TZ"); ok("the language came along to the disk", "es" in r and str(len(dict((c, t) for c, _, t, _ in L)["es"])) in r and "CET" in r, r)
    except Exception as e: ok("more: " + repr(e)[-700:], False)
    finally: m.v.close(); h.shutdown()
if __name__ == "__main__":
    A = sys.argv[1:] or ["pages", "more", "again"]; T = [threading.Thread(target={"pages": pages, "more": more, "again": again}[a]) for a in A]; [t.start() for t in T]; [t.join() for t in T]
    print(*S.O, sep="\n"); print("NG:", S.bad); sys.exit(S.bad > 0)
