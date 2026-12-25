"""Tests of apt. Uses a small sample repository signed with its own key (never the internet).  python tests/apt.py [flow] [evil] [full] [power1] [power2]   (all if left out, two at a time)"""
import base64, concurrent.futures as cf, email.utils, gzip, hashlib, io, lzma, pathlib, random, re, shutil, struct, sys, tarfile, time
from cryptography.hazmat.primitives.asymmetric import ed25519
from debmirror import Mirror
from vm import VM, R
IMG = R / "build/lamella.img"
class Key:
    def __init__(s): s.k = ed25519.Ed25519PrivateKey.generate(); s.line = f"ed25519 TEST 0 {s.k.public_key().public_bytes_raw().hex()}"
    def sign(s, t):   # clearsign of OpenPGP (RFC 4880)
        h = bytes([4, 1, 22, 8, 0, 6, 5, 2]) + struct.pack(">I", int(time.time()) - 60); m = lambda v: struct.pack(">H", int.from_bytes(v, "big").bit_length()) + v.lstrip(b"\0")
        d = hashlib.sha256(b"\r\n".join(l.rstrip() for l in t.split(b"\n")) + h + b"\4\xff" + struct.pack(">I", len(h))).digest(); g = s.k.sign(d); p = h + b"\0\0" + d[:2] + m(g[:32]) + m(g[32:])
        return b"-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA256\n\n" + t + b"\n-----BEGIN PGP SIGNATURE-----\n\n" + base64.encodebytes(b"\xc2\xff" + struct.pack(">I", len(p)) + p) + b"-----END PGP SIGNATURE-----\n"
def tarx(files):   # {name: contents, or ("link", target), or (mode, contents)}
    b = io.BytesIO(); t = tarfile.open(fileobj=b, mode="w", format=tarfile.GNU_FORMAT); done = set()
    for n, c in files.items():
        for i in range(1, n.count("/")):
            d = "/".join(n.split("/")[:i + 1])
            if d not in done and d != "..": done.add(d); x = tarfile.TarInfo(d); x.type = tarfile.DIRTYPE; x.mode = 0o755; t.addfile(x)
        x = tarfile.TarInfo(n); x.mtime = 1700000000; x.mode = 0o644
        if isinstance(c, tuple) and c[0] == "link": x.type = tarfile.SYMTYPE; x.linkname = c[1]; t.addfile(x); continue
        if isinstance(c, tuple): x.mode, c = c
        c = c.encode() if isinstance(c, str) else c; x.size = len(c); t.addfile(x, io.BytesIO(c))
    t.close(); return lzma.compress(b.getvalue(), preset=1)
def deb(name, ver, files, ctl="", scripts={}, inner=None):
    size = sum(len(c[1] if isinstance(c, tuple) else c) for c in files.values()) // 1024 + 1; para = f"Package: {name}\nVersion: {inner or ver}\nArchitecture: amd64\nInstalled-Size: {size}\n{ctl}Description: test package {name}\n"
    c = tarx({"./control": para, **{"./" + k: (0o755, v) if k != "conffiles" else v for k, v in scripts.items()}}); o = b"!<arch>\n"
    for n, d in (("debian-binary", b"2.0\n"), ("control.tar.xz", c), ("data.tar.xz", tarx(files))): o += f"{n:<16}{0:<12}{0:<6}{0:<6}{100644:<8}{len(d):<10}`\n".encode() + d + b"\n" * (len(d) & 1)
    return name, ver, para.replace(f"Version: {inner or ver}", f"Version: {ver}"), o
class Repo(Mirror):
    def __init__(s): super().__init__(True); s.d = {}; s.key = Key(); s.tamper = {}; s.cut = {}
    def data(s, p): return s.tamper.get(p, s.d.get(p))
    def list(s): return f"deb http://10.0.2.2:{s.port}/debian trixie main\n"
    def put(s, debs, days=0, valid=7, suite="stable", code="trixie", key=None, keep=False):
        if not keep: s.d = {}
        s.tamper = {}; s.hook = None; L = ""
        for n, v, para, o in debs: f = f"pool/{n}_{v}.deb"; s.d["/debian/" + f] = o; L += para + f"Size: {len(o)}\nSHA256: {hashlib.sha256(o).hexdigest()}\nFilename: {f}\n\n"
        z = gzip.compress(L.encode()); s.idx = "/debian/dists/trixie/main/binary-amd64/Packages.gz"; s.d[s.idx] = z; w = lambda d: email.utils.formatdate(time.time() + d * 86400, usegmt=True).replace("GMT", "UTC")
        rel = f"Origin: Test\nSuite: {suite}\nCodename: {code}\nDate: {w(days - .01)}\nValid-Until: {w(days + valid)}\nSHA256:\n {hashlib.sha256(z).hexdigest()} {len(z)} main/binary-amd64/Packages.gz"; s.rel = "/debian/dists/trixie/InRelease"; s.d[s.rel] = (key or s.key).sign(rel.encode())
NET = ("-netdev", "user,id=n", "-device", "e1000,netdev=n")
class T:
    def __init__(s, name): s.name = name; s.o = []; s.t0 = time.time(); s.v = None; s.r = Repo()
    def ok(s, n, g, i=""): s.o.append(("   ok   " if g else "   NG   ") + f"{time.time() - s.t0:4.0f}s " + n + (f"\n{i}" if not g else "")); return g
    def up(s, img=IMG, **k): s.v and s.v.close(); s.v = VM(img, 64, extra=NET, **k); s.v.boot(40); return s.v
    def setup(s): s.v.run(f"echo '{s.r.list().strip()}' > /etc/apt/sources.list; echo '{s.r.key.line}' > /etc/apt/debian.keys; sync")
    def sh(s, c, t=30): return s.v.run(c, t) if "\n" in c or c.rstrip().endswith("&") else s.v.run1(c, t)
    def st(s): return s.sh("cat /var/lib/dpkg/status; busybox find /usr /var/lib/dpkg/info /etc/app* | busybox sort | busybox md5sum")
sh = lambda t: (0o755, "#!/bin/sh\n" + t)
def app(v, **k): return deb("app", v, {"./usr/bin/app": sh(f"echo app {v} $(libtool)\n"), "./etc/app.conf": f"level={v}\n", "./etc/app2.conf": f"two={v}\n", "./usr/share/doc/app/copyright": "free\n", "./usr/share/doc/app/README": "x\n", f"./usr/share/app/only-{v}": "x"}, "Depends: lib1 (>= 1.0), helper | nothing\n", {"conffiles": "/etc/app.conf\n/etc/app2.conf\n", "postinst": "#!/bin/sh\nset -e\necho configured $1 $2 >> /var/log/app-setup\n", "prerm": "#!/bin/sh\necho prerm $1 >> /var/log/app-setup\n", "postrm": "#!/bin/sh\necho postrm $1 >> /var/log/app-setup\n"}, **k)
lib = lambda v="1.0-1": deb("lib1", v, {"./usr/bin/libtool": sh(f"echo lib {v}\n"), "./usr/lib/x86_64/lib1.so.1": "x", "./usr/lib/x86_64/lib1.so": ("link", "lib1.so.1")})
helper = deb("helper", "2", {"./bin/helper": sh("echo helped\n")})
def flow():
    t = T("Normal use"); r = t.r; r.put([app("1.0"), lib(), helper]); t.up(); t.setup()
    o = t.sh("apt install -y app"); t.ok("says what to do next when there is no list", "apt update" in o, o); o = t.sh("apt update"); t.ok("update", "The lists are up to date" in o, o)
    o = t.sh("apt install -y app"); t.ok("installed together with what it needs", "Done." in o and t.sh("app; helper") == "app 1.0 lib 1.0-1\nhelped", o); t.ok("setup scripts run", t.sh("cat /var/log/app-setup") == "configured configure", t.sh("cat /var/log/app-setup"))
    t.ok("no documentation, but the copyright stays", t.sh("ls /usr/share/doc/app") .split() == ["copyright"], t.sh("ls /usr/share/doc/app")); o = t.sh("apt update"); t.ok("the second update downloads nothing again", "Hit" in o, o)
    t.sh("echo mine >> /etc/app.conf"); r.put([app("1.0"), app("2.0~rc1"), app("2.0"), lib(), lib("1.2"), helper], days=.001); o = t.sh("apt update; apt upgrade -y"); t.ok("upgrade to a new version", t.sh("app") == "app 2.0 lib 1.2", o)
    t.ok("settings you changed stay, the others are renewed", "mine" in t.sh("cat /etc/app.conf") and t.sh("cat /etc/app2.conf /etc/app.conf.dpkg-dist") == "two=2.0\nlevel=2.0", o); t.ok("files of the old version are gone", t.sh("ls /usr/share/app") == "only-2.0", t.sh("ls /usr/share/app"))
    o = t.sh("apt install -y app=1.0; app"); t.ok("can go back to a given version", "app 1.0" in o, o); o = t.sh("apt install -y app"); t.ok("and up again", t.sh("app") == "app 2.0 lib 1.2", o)
    t.v.run("sync"); shutil.copy(t.v.img, t.v.dir / "k.img"); d = pathlib.Path(str(t.v.dir / "k.img")); n = VM(d, 64, extra=NET); t.v.close(); t.v = n; n.boot(40); t.ok("still works after power off and on", t.sh("app") == "app 2.0 lib 1.2")
    o = t.sh("dpkg -S /usr/bin/app; dpkg -s app | grep Version; apt show helper | grep Version"); t.ok("look things up", o.split("\n") == ["app: /usr/bin/app", "Version: 2.0", "Version: 2"], o)
    o = t.sh("apt remove -y lib1; ls /usr/bin/app /usr/bin/libtool /etc/app.conf"); t.ok("removing something in use removes its users too", o.count("No such file") == 2 and "/etc/app.conf\n" in o + "\n", o); o = t.sh("apt autoremove -y; ls /usr/bin/helper"); t.ok("clean up what is no longer needed", "No such file" in o, o)
    r.put([deb("x1", "1", {"./usr/bin/same": "1"}), deb("x2", "1", {"./usr/bin/same": "2"}), deb("x3", "1", {"./usr/bin/x3": "3"}, "Conflicts: x1\n"), deb("x4", "1", {"./usr/bin/x4": "4"}, "Depends: missing\n"), deb("x5", "1", {"./usr/bin/x5": sh("echo 5\n")}, "", {"postinst": "#!/bin/sh\nexit 3\n"}), deb("x6", "1", {"./usr/bin/x6": "6"}, "", {"preinst": "#!/bin/sh\nexit 1\n"})], days=.002)
    t.sh("apt update; apt install -y x1"); o = t.sh("apt install -y x2; cat /usr/bin/same; echo"); t.ok("does not overwrite files of another package", "also in the package x1" in o and o.endswith("1"), o); o = t.sh("apt install -y x3; ls /usr/bin/x3 /usr/bin/same"); t.ok("refuses packages that conflict", "No such file" in o and "/usr/bin/same" in o, o)
    o = t.sh("apt install -y x4"); t.ok("names a missing dependency and refuses", "missing" in o and "Done" not in o, o); o = t.sh("apt install -y x5; x5"); t.ok("usable even if the setup fails, and says so", "failed" in o and o.endswith("5"), o); o = t.sh("apt install -y x6; apt list --installed | grep x6; ls /usr/bin/x6"); t.ok("not installed if its first script refuses", "refused" in o and "No such file" in o, o); return t
def evil():
    t = T("Bad servers and damaged files"); r = t.r; good = [app("1.0"), lib(), helper]; r.put(good); t.up(); t.setup(); o = t.sh("apt update; apt install -y lib1"); t.ok("the state at first", "Done." in o, o); base = t.st(); d0 = dict(r.d)
    def no(name, *say, cmd="apt update"):   # refuses, says why, and changes neither what is installed nor the lists
        o = t.sh(cmd, 60); same = t.st() == base; r.d = dict(d0); r.tamper = {}; r.hook = None; r.cut = {}; k = t.sh("apt show app | grep Version"); t.ok(name, all(s in o for s in say) and "Done." not in o and same and k == "Version: 1.0", f"{o}\nunchanged={same} {k}")
    new = [app("9.0"), lib("9.0"), helper]; r.put(new, days=.001, key=Key()); no("signature of an unknown key", "Err"); r.put(new, days=.001); x = r.d[r.rel]; r.d[r.rel] = x.replace(b"Origin: Test", b"Origin: Tesu"); no("index changed after signing", "Err"); r.put(new, days=.001); r.d[r.rel] = x.split(b"\n\n", 1)[1].split(b"\n-----BEGIN")[0]; no("index without a signature", "Err")
    r.put(new, days=-3, valid=1); no("expired index", "too old"); r.put(new, days=-.1, valid=7); no("back to an older index", "older list than before"); r.put(new, days=.001, suite="oldstable", code="bookworm"); no("index of another release", "another release")
    r.put(new, days=.001); z = bytearray(r.d[r.idx]); z[len(z) // 2] ^= 1; r.d[r.idx] = bytes(z); no("list was changed", "does not match the signed list"); r.put(new, days=.001); del r.d[r.idx]; no("no list", "not on the server"); r.put(new, days=.001); r.d = {}; no("a server with nothing", "not on the server")
    p = "/debian/pool/app_1.0.deb"; r.put(good, days=.002); d0 = dict(r.d); t.sh("apt update"); b = bytearray(d0[p]); b[-40] ^= 1; r.d[p] = bytes(b); no("package was changed", "does not match the signed list", "Nothing was changed", cmd="apt install -y app"); r.d[p] = d0[p][:-100]; no("package too short", "Nothing was changed", cmd="apt install -y app"); del r.d[p]; no("no package", "not on the server", cmd="apt install -y app")
    def cut(k):   # send half and hang up, up to k times
        def f(h, d):
            if h.path != p or cut.n >= k: return d
            cut.n += 1; m = re.match(r"bytes=(\d+)-(\d+)", h.headers.get("Range", "")); a = int(m[1]) if m else 0; e = d[a:]; h.send_response(206 if m else 200); h.send_header("Content-Length", str(len(e))); m and h.send_header("Content-Range", f"bytes {a}-{len(d) - 1}/{len(d)}"); h.end_headers(); h.wfile.write(e[:len(e) // 2] if k < 99 else b""); h.wfile.flush(); h.close_connection = True; return False
        cut.n = 0; return f
    r.hook = cut(99); no("always cut off halfway", "Nothing was changed", cmd="apt install -y app")
    big = [deb("ghost", "1", {"./usr/bin/ghost": "g"}, inner="2"), deb("climb", "1", {"./usr/../../etc/climb": "c", "./usr/bin/climb": "c"}), deb("grab", "1", {"./etc/passwd": "evil::0:0::/:/bin/sh\n", "./etc/apt/debian.keys": "x", "./lamella/x": "x", "./home/x": "x", "./usr/bin/grab": "g"}), ("junk", "1", "Package: junk\nVersion: 1\nArchitecture: amd64\nInstalled-Size: 1\nDescription: j\n", random.Random(1).randbytes(9000)), ("half", "1", "Package: half\nVersion: 1\nArchitecture: amd64\nInstalled-Size: 1\nDescription: j\n", deb("half", "1", {"./usr/bin/half": random.Random(2).randbytes(90000)})[3][:50000])]
    r.put(good + big, days=.003); d0 = dict(r.d); t.sh("apt update"); no("package with another version inside", "not the one in the list", cmd="apt install -y ghost"); no("random contents", "not a Debian package", cmd="apt install -y junk"); o = t.sh("apt install -y climb; ls /etc/climb"); t.ok("refuses names that climb out of the folder", "bad file name" in o and "No such file" in o, o); o = t.sh("apt install -y half; apt remove -y half climb; ls /usr/bin/half"); t.ok("refuses contents that end halfway, and cleans up later", "was not installed" in o and "No such file" in o, o)
    o = t.sh("apt install -y grab; cat /etc/passwd /etc/apt/debian.keys; ls /lamella/x /home/x /usr/bin/grab"); t.ok("cannot touch important system files or /home", "evil" not in o and "TEST" in o and o.count("No such file") == 2 and "/usr/bin/grab" in o, o)
    def long(h, d):   # ignores the requested range and sends extra data at the end
        if h.path != p: return d
        h.send_response(200); h.send_header("Content-Length", str(len(d) + 5000)); h.end_headers(); h.wfile.write(d + b"x" * 5000); h.close_connection = True; return False
    base = t.st(); r.hook = long; o = t.sh("apt install -y app"); t.ok("extra data from a server that sends too much is not taken", ("Done." in o and t.sh("app") == "app 1.0 lib 1.0-1") or ("Nothing was changed" in o and t.st() == base), o); t.sh("apt remove -y app"); t.sh("apt clean")
    r.hook = cut(3); o = t.sh("apt install -y app; app", 60); t.ok("goes on from there when cut off", "app 1.0" in o and cut.n == 3, o); o = t.sh("apt install -y helper & apt install -y helper; wait", 40); t.ok("two cannot run at the same time", o.count("Done.") <= 1 and t.sh("helper") == "helped", o); return t
def power(half=0):
    """Turns the power off while installing. After the next start the records must be readable, removing must leave nothing behind, and trying again must install everything properly"""
    t = T(f"Power loss while installing {half + 1}"); r = t.r; q = random.Random(7); L = [deb(f"p{i}", "1", {f"./usr/lib/p{i}/f{j}": q.randbytes(q.choice([10, 3000, 40000])) for j in range(40)} | {f"./usr/bin/p{i}": sh(f"echo p{i}\n")}, f"Depends: p{i - 1}\n" if i else "") for i in range(8)]; r.put(L); t.up(); t.setup()
    t.sh("apt update; sync"); base = t.v.dir.parent / f"{t.v.dir.name}-b.img"; shutil.copy(t.v.img, base); LOOP = "(while true; do sync; done) &"; t.sh(LOOP); a = time.time(); t.sh("apt install -y p7", 60); D = time.time() - a; seen = set(); bad = []; N = 6   # keep saving in the background, so that states from the middle reach the disk
    want = "\n".join(f"{hashlib.md5(b).hexdigest()}  {n}" for n, b in sorted((m.name[1:], tf.extractfile(m).read()) for x in L for tf in [tarfile.open(fileobj=io.BytesIO(lzma.decompress(x[3][x[3].index(b"data.tar.xz") + 60:])))] for m in tf if m.isfile())); ls = "busybox find /usr/bin /usr/lib -type f 2>/dev/null | busybox grep '/p[0-7]' | busybox sort"
    for k in range(N):
        t.up(base); t.sh(LOOP); t.v.send("apt install -y p7\n"); time.sleep(D * (.35 + .8 * (2 * k + half) / (2 * N))); t.v.p.kill(); t.v.p.wait(); old = t.v; t.v = None; c = old.dir / "c.img"; shutil.copy(old.img, c); t.v = VM(c, 64, extra=NET); old.close(); t.v.boot(40)
        s = t.sh("cat /var/lib/dpkg/status"); seen.add((s.count("ok installed"), s.count("half-installed"))); lost = ""
        if k & 1: t.sh("apt remove -y p0 p1 p2 p3 p4 p5 p6 p7"); lost = t.sh(ls)   # in half of the cases, first check that removing leaves nothing behind
        o = t.sh("apt install -y p7", 40); g = t.sh(f"busybox md5sum $({ls})", 20); s = t.sh("cat /var/lib/dpkg/status")
        if g != want or lost or s.count("ok installed") != 8 or "half" in s: bad.append(f"{k}: {seen} {len(g)}/{len(want)} left={lost[:300]} {o[-500:]}")
    base.unlink(); t.ok(f"{N} times: removing leaves nothing, trying again completes it (cut within{D:.1f} s. installed/half installed: {' '.join(f'{a}/{b}' for a, b in sorted(seen))})", not bad and len(seen) > 2, "\n".join(bad) or str(seen)); return t
power1 = lambda: power(0); power2 = lambda: power(1)
def full():
    t = T("Full disk"); r = t.r; q = random.Random(3); huge = deb("huge", "1", {f"./usr/lib/huge/{i}": q.randbytes(1 << 20) for i in range(26)}); liar = deb("liar", "1", {f"./usr/lib/liar/{i}": bytes(1 << 20) + q.randbytes(9) for i in range(60)}); liar = (*liar[:2], re.sub(r"Installed-Size: \d+", "Installed-Size: 1", liar[2]), liar[3]); r.put([huge, liar, lib()]); t.up(); t.setup(); t.sh("apt update"); a = t.sh("df").split("\n")[-1]
    o = t.sh("apt install -y huge", 60); t.ok("refuses before starting if it does not fit", "Done." not in o and "disk" in o.lower() and "huge" not in t.sh("cat /var/lib/dpkg/status"), a + "\n" + o); o = t.sh("apt install -y liar", 60); t.ok("says so and stops if it lied about its size and space runs out", "was not installed" in o and "Done." not in o, o)
    o = t.sh("apt remove -y liar; apt clean; ls /usr/lib/liar; df", 40); t.ok("removing gives the space back", "No such file" in o, o); o = t.sh("apt install -y lib1; libtool"); t.ok("works normally afterwards", "lib 1.0-1" in o, o); return t
if __name__ == "__main__":
    A = sys.argv[1:] or ["flow", "evil", "full", "power1", "power2"]; bad = 0
    def go(n):
        try: return globals()[n]()
        except Exception as e: x = T(n); x.ok("stopped", False, str(e)[-1800:]); return x
    with cf.ThreadPoolExecutor(2) as P:
        for t in P.map(go, A): print(t.name); print("\n".join(t.o), flush=True); bad += sum("NG" in x for x in t.o); t.v and t.v.close()
    print("failed", bad); sys.exit(bool(bad))
