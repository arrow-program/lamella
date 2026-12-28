"""Tests of saving to the disk.  python tests/disk.py [crash] [ops] [big] [full] [safe] [old] ...   (any order, all if left out)"""
import sys, pathlib, tempfile, shutil, struct, random, hashlib, time, re, os
sys.path[:0] = [str(pathlib.Path(__file__).resolve().parent.parent / "tools")]
from vm import VM, R
import lamfs, concurrent.futures as cf
IMG = R / "build/lamella.img"
def rdimg(b): return lambda a, n: bytes(b[a * 512:(a + n) * 512])
class Box:
    ALL = []
    def __init__(s, name, img=IMG, size=0): s.name = name; s.o = []; s.v = None; s.t0 = time.time(); Box.ALL.append(s); s.d = pathlib.Path(tempfile.mkdtemp(prefix="lamdisk-")); s.img = s.d / "d.img"; shutil.copy(img, s.img); size and s.grow(size)
    def grow(s, mb): open(s.img, "r+b").truncate(mb << 20)
    def ok(s, n, g, i=""): s.o.append(("   ok   " if g else "   NG   ") + f"{time.time() - s.t0:4.0f}s " + n + (f"  {i}" if i != "" else ""))
    def up(s, mem=64, **k):
        s.off(); s.v = VM(s.img, mem, copy=False, **k); s.v.boot(40); s.v.run("sleep 0.3"); s.v.run("true"); return s.v
    def off(s):
        if s.v: s.v.close(); s.v = None
    def halt(s): s.v.send("poweroff\n"); s.v.p.wait(30); s.off()
    def state(s): return dict(x.split(None, 1) for x in s.v.run("cat /dev/disk").split("\n"))
    def tree(s): f = open(s.img, "rb"); r = lambda a, n: (f.seek(a * 512), f.read(n * 512))[1]; k = lamfs.newest(r); t = lamfs.tree(r, k); f.close(); return k, t[0], t[1]
    def end(s): s.off(); shutil.rmtree(s.d, ignore_errors=True)

def crash(seed=1, both=False):
    """Records every write. Wherever the power goes out, the disk must hold either the state before or the state after. both: files change while a save is on its way, so each file is looked at by itself"""
    b = Box(f"Power loss {seed}" + (" while files change" if both else "")); log = b.d / "log"; open(log, "wb").truncate(400 << 20); base = b.img.read_bytes()
    f = lambda p: str(p).replace("\\", "/")
    v = b.up(drive=("-blockdev", f"driver=file,node-name=a,filename={f(b.img)}", "-blockdev", f"driver=file,node-name=l,filename={f(log)}", "-blockdev", "driver=blklogwrites,node-name=c,file=a,log=l,log-super-update-interval=1", "-device", "ide-hd,drive=c,bus=ide.0,unit=0"), extra=("-smp", "3") if both else ())
    # in round n, n decides the contents of every file. Mixes rewriting, renaming, deleting, appending and large files
    v.run("mkdir /home/w; cd /home/w", 10); N = 22
    if both: free = int(b.state()["free"]); v.run(f"head -c {(free - 3500) * 1024} /dev/zero > /home/fill; sync; sync", 40); left = int(b.state()["free"]); b.ok("the disk is nearly full", left < 4000, f"{left} KB left")   # little room, so that freed blocks are soon used again
    if both: v.run("(while [ ! -e /tmp/end ]; do sync; done) &", 10); v.run("for n in $(seq 1 70); do for k in 0 1 2 3 4; do seq $n $((n + 300 + n * 311 % 4000 + k)) > t$k && mv t$k f$k || echo $n >> /tmp/full; done; rm -f g$((n - 3)); seq $n > g$n; done; touch /tmp/end; sleep 1; sync", 60); b.ok("room for every file", "0" == v.run("cat /tmp/full 2>/dev/null | wc -l").strip())
    else:
     for n in range(N): v.run(f"seq {n} {n + 3000 + n * 311 % 9000} > big; echo {n} > tmp; mv tmp now; rm -rf d{n - 2}; mkdir d{n}; echo {n} > d{n}/x; echo {n} >> /etc/log; ln now l{n}; rm l{n - 1}; seq {n} > s; sync", 30)
    v.run("cd"); b.off(); d = log.read_bytes(); magic, ver, cnt, ss = struct.unpack_from("<QQQI", d); assert magic == 0x6a736677736872
    W, o = [], ss
    for _ in range(cnt):
        a, n, fl, _x = struct.unpack_from("<QQQQ", d, o); o += ss; W.append((a, d[o:o + n * 512] if not fl & 4 and n else b"", fl)); o += n * 512 if not fl & 4 else 0
    b.ok("record of the writes", len(W) > 100, f"{len(W)} writes, commits among them {sum(1 for w in W if w[2] & 1)}"); r = random.Random(seed); img = bytearray(base); bad = []; tried = 0; seen = set(); low = -1; keep = {}
    def each(t):   # every file is complete, and none is older than in a save before
        got = []
        for k in range(5):
            p = f"/home/w/f{k}"
            if p not in t: got.append(0); continue
            x = t[p][2].decode("latin1"); n = int(re.match(r"\d*", x)[0] or 0)
            if x != "".join(f"{y}\n" for y in range(n, n + 301 + n * 311 % 4000 + k)): return f"f{k} n={n} is damaged"
            got.append(n)
        for p, e in t.items():
            if p.startswith("/home/w/g") and e[2] and e[2].decode("latin1") != "".join(f"{y}\n" for y in range(1, int(p[9:]) + 1)): return p + " is damaged"
        seen.add(tuple(got)); return min(got)
    def model(t):
        if both: return each(t)
        g = lambda p: t[p][2].decode() if p in t and t[p][0] == "file" else None; n = g("/home/w/now")
        if n is None: return "now is missing" if "/home/w/s" in t else None
        n = int(n); seen.add(n); e = {"/home/w/big": "".join(f"{x}\n" for x in range(n, n + 3000 + n * 311 % 9000 + 1)), "/home/w/s": "".join(f"{x}\n" for x in range(1, n + 1)), "/etc/log": "".join(f"{x}\n" for x in range(n + 1))}
        for p, x in e.items():
            if (g(p) or "") != x: return f"n={n} {p} is wrong"
        for k in (n, n - 1):
            if k >= 0 and g(f"/home/w/d{k}/x") != f"{k}\n": return f"n={n} d{k}"
        if f"/home/w/d{n - 2}" in t or g(f"/home/w/l{n}") != f"{n}\n": return f"n={n} should be gone"
        return n
    def check(im, what, least):
        nonlocal tried; tried += 1
        try: s = lamfs.newest(rdimg(im)); t, _ = lamfs.tree(rdimg(im), s); m = model(t)
        except lamfs.Bad as e: m = str(e)
        if isinstance(m, str) or (isinstance(m, int) and m < least): bad.append((what, m, least)); return -1
        return -1 if m is None else m
    last = 0; pend = []; t0 = time.time(); step = max(1, len(W) // 260)
    for k, (a, x, fl) in enumerate(W):
        if x: pend.append((a, x)); 
        if (x or fl & 1) and low >= 0 or k > len(W) // 20:
            if k % step == 0 or (len(x) == 4096 and a in (64, 72)):
                im = bytearray(img)   # of the writes that are not confirmed, some arrived and some did not. The last one is cut short
                for q, (a2, x2) in enumerate(pend):
                    if r.random() < .5: c = len(x2) if r.random() < .7 else r.randrange(0, len(x2) // 512 + 1) * 512; im[a2 * 512:a2 * 512 + c] = x2[:c]
                check(im, f"{k}: write", low)
        if fl & 1:
            for a2, x2 in pend: img[a2 * 512:a2 * 512 + len(x2)] = x2
            sup = any(a2 in (64, 72) for a2, _ in pend); pend = []
            if sup: low = max(low, check(img, f"{k}: writes after the save", low)); keep[k] = bytes(img) if len(keep) < 3 or k % 7 == 0 else b""
        if time.time() - t0 > 45: break
    b.ok("before or after, wherever it is cut", not bad and len(seen) >= N - 2, f"{tried} cases, generations {len(seen)} kinds  {bad[:3]}")
    # is it the same when really started
    if both: return b
    g = [x for x in keep.values() if x]; good = 0; pick = r.sample(g, min(3, len(g)))
    for im in pick:
        s = lamfs.newest(rdimg(im)); t, _ = lamfs.tree(rdimg(im), s); b.img.write_bytes(im); v = b.up(); w = v.run("cat /home/w/now; sha256sum < /home/w/big | cut -c1-64").split(); good += w == [t["/home/w/now"][2].decode().strip(), hashlib.sha256(t["/home/w/big"][2]).hexdigest()] if "/home/w/now" in t else "No such" in " ".join(w)
    b.ok("start from a cut disk", good == len(pick), f"{good}/{len(pick)}"); return b

def ops(seed=1):
    """Goes on with random actions and compares a model on the PC, the contents of the disk and the contents after a restart"""
    b = Box(f"random actions {seed}"); r = random.Random(seed); v = b.up(); m = {"/home/t": None, "/usr": None}; v.run("rm -r /usr; mkdir /home/t /usr"); boots = 0
    dirs = lambda: [p for p, x in m.items() if x is None]; files = lambda: [p for p, x in m.items() if x is not None]; under = lambda p: [q for q in m if q == p or q.startswith(p + "/")]; links = {}   # links: path -> group with the same contents
    def new(): return f"{r.choice(dirs())}/{r.choice('abcdefgh')}{r.randrange(30)}"
    def setf(p, x):
        for q in links.get(p, {p}): m[q] = x
    def gone(p):
        for q in under(p): m.pop(q, None); g = links.pop(q, None); g and g.discard(q)
    for rnd in range(4):
        cmds = []
        for _ in range(60):
            k = r.randrange(11); F = files()
            if k <= 2 or not F:
                p = new()
                if p in m and m[p] is None: continue
                n = r.choice((0, 1, 3, 800, 1200, r.randrange(1, 20000))); a = r.randrange(1000); cmds.append(f"seq {a} {a + n - 1} > {p}" if n else f"true > {p}"); m.setdefault(p, b""); setf(p, "".join(f"{x}\n" for x in range(a, a + n)).encode())
            elif k == 3: p = r.choice(F); cmds.append(f"echo add{len(m)} >> {p}"); setf(p, m[p] + f"add{len(m)}\n".encode())
            elif k == 4: p = new(); (p in m) or (cmds.append(f"mkdir {p}"), m.__setitem__(p, None))
            elif k == 5: p = r.choice(F); cmds.append(f"rm {p}"); gone(p)
            elif k == 6:
                p = r.choice([x for x in m if x not in ("/home/t", "/usr")] or [None]); q = new()
                if not p or q in m or q.startswith(p + "/"): continue
                cmds.append(f"mv {p} {q}"); U = [(x, m.pop(x)) for x in under(p)]
                for x, y in U:
                    z = q + x[len(p):]; m[z] = y; g = links.pop(x, None)
                    if g: g.discard(x); g.add(z); links[z] = g
            elif k == 7:
                p = r.choice(F); q = new()
                if q in m: continue
                cmds.append(f"ln {p} {q}"); g = links.setdefault(p, {p}); g.add(q); links[q] = g; m[q] = m[p]
            elif k == 8:   # overwrite only the middle
                p = r.choice(F); L = len(m[p]); o = r.randrange(0, L + 5000); cmds.append(f"/linux/busybox printf XYZ | /linux/busybox dd of={p} bs=1 seek={o} conv=notrunc 2>/dev/null"); x = bytearray(m[p].ljust(o, b"\0")); x[o:o + 3] = b"XYZ"; setf(p, bytes(x))
            elif k == 9: p = r.choice(F); L = r.randrange(0, len(m[p]) + 9000); cmds.append(f"/linux/busybox truncate -s {L} {p}"); setf(p, m[p][:L].ljust(L, b"\0"))
            else:
                p = r.choice([d for d in dirs() if d not in ("/home/t", "/usr")] or [None])
                if p: cmds.append(f"rm -r {p}"); gone(p)
        for q in range(0, len(cmds), 6): v.run("; ".join(cmds[q:q + 6]), 30)
        v.run("sync"); err = ""
        try: _, t, used = b.tree(); have = {p: (x[2] if x[0] == "file" else None) for p, x in t.items() if (p.startswith("/home/t") or p.startswith("/usr")) and x[0] in ("file", "dir")}
        except lamfs.Bad as e: err = str(e); have = {}
        d = [p for p in set(m) | set(have) if p not in have or p not in m or m[p] != have[p]]; b.ok(f"{rnd + 1}: rounds, contents of the disk", not d and not err, f"{len(m)} files {err} {[(p, len(m.get(p) or b''), len(have.get(p) or b'')) for p in d[:3]]}")
        if rnd % 2: b.halt()
        v = b.up(); free = int(b.state()["free"]); w = dict(reversed(x.split(None, 1)) for x in v.run("find /home/t /usr -type f | xargs sha256sum", 60).split("\n") if len(x) > 66); e = {p: hashlib.sha256(x).hexdigest() for p, x in m.items() if x is not None}; b.ok("   after a restart", w == e, [p for p in set(w) | set(e) if w.get(p) != e.get(p)][:3])
    v.run("rm -r /home/t /usr; sync; sync; sync; sync"); f2 = int(b.state()["free"]); b.ok("space returns after deleting", f2 >= 32768 - 400, f"{f2} KB"); return b

def big():
    """Files larger than memory"""
    b = Box("Files larger than memory (150MB with 64MB)", size=400); v = b.up(); s = b.state(); b.ok("uses the whole disk", int(s["total"]) > 360 * 1024, s["total"])
    r = v.run("time seq 1 20000000 > /home/big; ls -l /home/big", 60); b.ok("write", "168888897" in r, r.replace("\n", " | ")); b.ok("read", v.run("time sha256sum /home/big", 60).startswith(h := hashlib.sha256(b"".join(b"%d\n" % x for x in range(1, 20000001))).hexdigest())); b.ok("keeps running", v.run("echo ok") == "ok", v.run("free").split("\n")[-1])
    b.ok("a copy is the same", v.run("cp /home/big /tmp/b2 && cmp /home/big /tmp/b2 && rm /tmp/b2 && echo same", 60) == "same"); b.halt(); v = b.up(); b.ok("the same after a restart", v.run("sha256sum /home/big", 60).startswith(h)); v.run("rm /home/big; sync; sync; sync"); s = b.state(); b.ok("space returns after deleting", int(s["free"]) > 370000, s["free"]); return b

def full():
    b = Box("When the disk is full"); v = b.up(); v.run("echo keep > /home/k; sync"); r = v.run("seq 1 9000000 > /home/f; echo $?; ls -l /home/f", 60); b.ok("writes are refused", "space" in r.lower(), r.replace("\n", " | ")[:160])
    q = v.run("cat /home/k; sync; echo $?"); b.ok("the rest is fine", q.split() == ["keep", "0"], q); r = v.run("echo x > /home/g; cat /home/g"); s = b.state(); b.ok("state", s["state"] == "ok", s); v.run("rm /home/f; seq 1 3000000 > /home/h; sync", 40); b.ok("can write again after deleting", v.run("tail -n 1 /home/h") == "3000000"); b.ok("/tmp can be used", v.run("echo t > /tmp/t; cat /tmp/t") == "t"); b.halt(); b.tree(); v = b.up(); b.ok("after a restart", v.run("cat /home/k; tail -n 1 /home/h") == "keep\n3000000"); return b

def safe():
    """Can we get back after breaking system files"""
    b = Box("Back from a broken system"); v = b.up(); v.run("echo mine > /home/m; echo 'echo RC-HERE' >> /etc/rc; echo x > /etc/new; sync"); v = b.up(); b.ok("the changed rc runs", "RC-HERE" in v.out); v.run("rm /bin/sh; sync"); b.off()
    n = 0
    for _ in range(2):
        v = b.v = VM(b.img, 64, copy=False); v.until("shell ended", 30); b.off()
    v = b.up(); b.ok("safe start after failing twice", "Safe start" in v.out and b.state()["state"] == "safe"); b.ok("/home can be seen", v.run("cat /home/m; ls /etc/new 2>&1").startswith("mine\nls:")); v.run("echo lost > /home/m; sync"); v.send("disk reset\n"); v.until("go on: "); v.send("yes\n"); v.until("reboot"); v = b.up(); s = b.state(); b.ok("reset undoes everything and keeps /home", v.run("cat /home/m; ls -l /bin/sh /etc/new").startswith("mine\n-rwx") and s["state"] == "ok" and s["changed"] == "0", s)
    v.run("echo y > /etc/new; disk safe; sync"); v = b.up(); b.ok("disk safe works just once", b.state()["state"] == "safe"); v = b.up(); b.ok("   the next start is normal", b.state()["state"] == "ok" and v.run("cat /etc/new") == "y"); b.halt()
    k, t, u = b.tree(); im = bytearray(b.img.read_bytes()); at = (k["start"] + k["mx"][0][0] * 8) * 512; im[at + 40] ^= 255; b.img.write_bytes(im); v = b.up(); b.ok("back to the previous index if it is damaged", "going back one" in v.out and v.run("cat /home/m") == "mine"); b.off()
    im[64 * 512 + 100] ^= 1; im[72 * 512 + 100] ^= 1; b.img.write_bytes(im); v = b.up(); b.ok("if both are damaged, tell and do not write", b.state()["state"] == "damaged" and "cannot be read" in v.out); v.run("echo z > /home/z; sync; sleep 4"); b.off(); b.ok("   the disk is not touched", b.img.read_bytes() == bytes(im)); v = b.up(); v.send("disk erase\n"); v.until("go on: "); v.send("yes\n"); v.until("reboot"); v = b.up(); b.ok("   erase starts over", b.state()["state"] == "ok" and v.run("ls /home") == ""); return b

def mapped():
    b = Box("Shared maps, fsync, long paths"); v = b.up(); r = v.run("cd /home; i=0; while [ $i -lt 120 ]; do mkdir deepdirectory; cd deepdirectory; i=$((i+1)); done; echo end > f; sync; cd /home; /linux/busybox find . -name f | wc -c", 60); b.ok("deep folders", int(r.split()[-1]) > 1600, r); b.halt(); v = b.up(); r = v.run("cd /home; /linux/busybox find . -name f | wc -c; cd", 30); b.ok("   after a restart", int(r.split()[-1]) > 1600, r)
    v.run("mkdir /home/many; cd /home/many; for i in $(seq 1 1500); do echo $i > n$i; done; cd; sync", 90); t = v.run("time sync"); b.halt(); v = b.up(); b.ok("1500 files", v.run("ls /home/many | wc -l; cat /home/many/n1500").split() == ["1500", "1500"], f"start {v.boot_time:.2f} s {t}"); b.ok("saved after 3 seconds while still writing", v.run("echo a > /home/auto; sleep 4; cat /dev/disk").count("unsaved 0") == 1); b.off(); b.ok("   still there after the power goes out", b.tree()[1]["/home/auto"][2] == b"a\n"); return b
REL = R / "build/release-0.3/lamella.upd"
def img03(b):
    d = bytearray(IMG.read_bytes()); u = REL.read_bytes(); a = 2048 * 512; d[a:67584 * 512] = u.ljust((67584 - 2048) * 512, b"\0"); d[64 * 512:81 * 512] = bytes(17 * 512); d[67584 * 512:] = bytes(len(d) - 67584 * 512); b.img.write_bytes(d)
def old():
    """Moving from 0.3, back to 0.3, and forward again"""
    import update
    b = Box("Moving from 0.3"); img03(b); v = b.up(); v.run("mkdir /home/d; echo keep > /home/k; seq 1 700000 > /home/d/big; ln -s k /home/l; chmod 700 /home/k; sync; echo two >> /home/k; sync", 60); S = v.run("sha256sum /home/d/big"); b.ok("start 0.3", "0.3" in v.run("cat /dev/boot"))
    new = b.d / "new.upd"; new.write_bytes(update.pack("8.1", 100)); H = ("-drive", f"file={new},format=raw,if=ide,index=1"); v = b.up(extra=H); b.ok("install the new version", "Ready" in v.run("update -y", 40)); v.run("sync"); b.off(); before = b.img.read_bytes()
    f = lambda p: str(p).replace("\\", "/"); log = b.d / "log"; open(log, "wb").truncate(200 << 20)
    v = b.up(drive=("-blockdev", f"driver=file,node-name=a,filename={f(b.img)}", "-blockdev", f"driver=file,node-name=l,filename={f(log)}", "-blockdev", "driver=blklogwrites,node-name=c,file=a,log=l,log-super-update-interval=1", "-device", "ide-hd,drive=c,bus=ide.0,unit=0")); time.sleep(1)
    chk = lambda v: v.run("cat /home/k /home/l; ls -l /home/k; sha256sum /home/d/big"); r = re.sub(r"\n+", "\n", chk(v)); b.ok("/home is taken over", r.startswith("keep\ntwo\nkeep\ntwo\n-rwx------") and r.endswith(S), r[:200]); s = b.state(); b.ok("keeps half of the space for 0.3", s["state"] == "ok" and s["kept"] == "16384", s); v.run("sync"); b.off()
    # even if the move is cut off, either the old or the new /home can always be read
    d = log.read_bytes(); cnt, ss = struct.unpack_from("<QI", d, 16); o = ss; im = bytearray(before); bad = []; kinds = set(); rnd = random.Random(5); pend = []
    def home(x):
        s = [k for k in (lamfs.sup(x[64 * 512:72 * 512]), lamfs.sup(x[72 * 512:80 * 512])) if k]
        if s: t, _ = lamfs.tree(rdimg(x), lamfs.newest(rdimg(x))); return "new", t["/home/k"][2] == b"keep\ntwo\n" and len(t["/home/d/big"][2]) == 4788895
        for h in (67584, 67584 + 32768):
            m, g, n, c = struct.unpack_from("<8sQQQ", x, h * 512)
            if m == b"KASANE1\0" and g == G: return "old", bytes(x[h * 512:h * 512 + 512 + n]) == bytes(before[h * 512:h * 512 + 512 + n])
        return "none", False
    G = max(struct.unpack_from("<Q", before, h * 512 + 8)[0] for h in (67584, 67584 + 32768))
    for k in range(cnt):
        a, n, fl, _ = struct.unpack_from("<QQQQ", d, o); o += ss; x = d[o:o + n * 512]; o += n * 512; pend.append((a, x))
        if k % 9 == 0 or fl & 1:
            y = bytearray(im)
            for a2, x2 in pend:
                if rnd.random() < .5: y[a2 * 512:a2 * 512 + len(x2)] = x2
            try: w, g = home(y)
            except (lamfs.Bad, KeyError) as e: w, g = str(e), False
            kinds.add(w); g or bad.append((k, w))
        if fl & 1:
            for a2, x2 in pend: im[a2 * 512:a2 * 512 + len(x2)] = x2
            pend = []
    b.ok("safe even if the move is cut off", not bad and kinds == {"old", "new"}, f"{cnt} cases {kinds} {bad[:3]}")
    v = b.up(); v.run("echo new > /home/new; echo x > /etc/x; sync"); r = v.run("update --rollback"); b.ok("back to 0.3 (with an explanation)", "keeps its own copy" in r); b.halt(); T = b.tree()[1]
    v = b.up(); r = chk(v); b.ok("   the /home of 0.3 is as it was at the move", "0.3" in v.run("cat /dev/boot") and r.endswith(S) and "new" not in v.run("ls /home"), r[:80]); v.run("echo from03 > /home/n3; seq 1 1000000 > /home/fill; sync; sync; rm /home/fill; sync"); b.ok("   files of the new version are untouched", b.tree()[1] == T); v.run("update --rollback"); b.halt()
    v = b.up(); r = chk(v); b.ok("to the new version again", r.endswith(S) and v.run("cat /home/new /etc/x /home/older-version/n3") == "new\nx\nfrom03", v.run("ls /home /home/older-version")); f0 = int(b.state()["free"]); b.halt()
    new.write_bytes(REL.read_bytes()); v = b.up(extra=H); r = v.run("update -y -f /dev/hdb", 40); b.ok("refuses to put 0.3 on top", "too old" in r, r[-160:]); b.halt(); new.write_bytes(update.pack("8.2", 200)); v = b.up(extra=H); v.run("update -y", 40); b.halt()
    v = b.up(); s = b.state(); b.ok("uses everything once the other slot is new too", s["kept"] == "0" and int(s["free"]) > f0 + 16000 and chk(v).endswith(S) and "8.2" in v.run("cat /dev/boot"), s); b.halt(); b.tree(); b.ok("   the record in the boot part is right again", struct.unpack_from("<II", b.img.read_bytes(), 512 + 24) == (67584, 65536)); v = b.up(); b.ok("   after a restart", chk(v).endswith(S))
    return b
def old2():
    import update; b = Box("When moving from 0.3 fails"); new = b.d / "new.upd"; H = ("-drive", f"file={new},format=raw,if=ide,index=1")
    # 0.3 and /home survive a version that does not work
    u = bytearray(update.UPD[512:]); i = u.index(b"bin/init\0"); u[i:i + 9] = b"bin/inix\0"; img03(b); v = b.up(); v.run("echo keep > /home/k; sync"); b.off(); new.write_bytes(update.pack("8.3", 300, bytes(u))); v = b.up(extra=H); v.run("update -y", 40); b.off(); v = b.v = VM(b.img, 64, copy=False); time.sleep(3); b.off(); v = b.up(); b.ok("back to 0.3 by itself from a version that does not work", "0.3" in v.run("cat /dev/boot") and v.run("cat /home/k") == "keep"); b.off()
    # /home is almost full
    img03(b); v = b.up(); v.run("seq 1 2100000 > /home/a; seq 1 170000 > /home/b; sync", 60); b.off(); new.write_bytes(update.pack("8.4", 400)); v = b.up(extra=H); r = v.run("ls -l /home; update -y", 40); b.off(); v = b.up(); time.sleep(1); s = b.state(); b.ok("a /home that is too large is reported and left alone", s["state"] == "full", s); v.run("rm /home/b; sync"); s = b.state(); b.ok("   moves on sync after making it smaller", s["state"] == "ok" and v.run("tail -n 1 /home/a") == "2100000", s); b.halt(); v = b.up(); b.ok("   after a restart", v.run("tail -n 1 /home/a; ls /home") == "2100000\na"); return b
ALL = {"old": [old, old2], "crash": [lambda: crash(1), lambda: crash(2), lambda: crash(3, True)], "ops": [lambda: ops(1), lambda: ops(2), lambda: ops(3)], "big": [big], "full": [full], "safe": [safe], "map": [mapped]}
def main(table=ALL):
    import traceback; ng = 0; done = set(); jobs = [f for k in (sys.argv[1:] or table) for f in table[k]]
    def run(f):
        try: return f()
        except Exception as e: return traceback.format_exc()[-1500:] + f" QEMU exit code {[x.v.p.poll() for x in Box.ALL if x.v]}"
    with cf.ThreadPoolExecutor(3) as ex:
        for b in ex.map(run, jobs):
            if isinstance(b, str): print("NG exception", b); ng = 1; [print(x.name, "\n" + "\n".join(x.o)) for x in Box.ALL if x.v or x.name not in done]; [x.off() for x in Box.ALL if "NG" in "".join(x.o)]; continue
            done.add(b.name); print("==", b.name); print("\n".join(b.o)); ng |= any("NG" in x for x in b.o); b.end()
    [x.off() for x in Box.ALL]; sys.exit(ng)
if __name__ == "__main__": main()
