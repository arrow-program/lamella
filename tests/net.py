"""ネットワークの試験: カード 2 種、意地悪な回線 (落とす・入れ替える・二重・壊す)、断られる接続、DHCP、でたらめなパケット。引数で組を選べる"""
import concurrent.futures as cf, hashlib, http.server, os, random, socket, struct, subprocess, sys, threading, time
from vm import VM, R
Q = R / "tools/qemu/qemu-system-x86_64.exe"; DATA = random.Random(1).randbytes(2_000_000); HASH = hashlib.sha256(DATA).hexdigest()
class Web(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"
    def do_GET(s): d = DATA[:int(s.path[1:] or len(DATA))]; s.send_response(200); s.send_header("Content-Length", str(len(d))); s.end_headers(); s.wfile.write(d)
    def log_message(s, *a): pass
web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Web); threading.Thread(target=web.serve_forever, daemon=True).start(); WEB = web.server_port
def sink(n):
    """n バイト受け取り、ハッシュを返して閉じる"""
    k = socket.create_server(("127.0.0.1", 0))
    def f():
        while True:
            c, _ = k.accept(); b = b""; c.settimeout(60)
            while len(b) < n and (d := c.recv(65536)): b += d
            c.sendall(hashlib.sha256(b).hexdigest().encode() + b"\n"); c.close()
    threading.Thread(target=f, daemon=True).start(); return k.getsockname()[1]
class Wire:
    """VM の線をこちらで受ける。peer="slirp" なら別の QEMU (外につながる側) へ、意地悪をしながら中継する"""
    def __init__(s, slirp=True, drop=0, dup=0, swap=0, bad=0, seed=1):
        s.r = random.Random(seed); s.p = (drop, dup, swap, bad); s.seen = []; s.hook = None; s.n = [0] * 5; s.held = {}; s.lock = threading.Lock()
        s.k = [socket.create_server(("127.0.0.1", 0)) for _ in range(2)]; s.c = [None, None]; s.args = ("-netdev", f"socket,id=n,connect=127.0.0.1:{s.k[0].getsockname()[1]}", "-device", "e1000,netdev=n"); s.q = None
        for i in range(2 if slirp else 1): threading.Thread(target=s.loop, args=(i,), daemon=True).start()
        if slirp: s.q = subprocess.Popen([Q, "-machine", "none", "-nodefaults", "-display", "none", "-netdev", "user,id=u", "-netdev", f"socket,id=s,connect=127.0.0.1:{s.k[1].getsockname()[1]}", "-netdev", "hubport,hubid=0,id=a,netdev=u", "-netdev", "hubport,hubid=0,id=b,netdev=s"])
    def loop(s, i):
        s.k[i].settimeout(60); c, _ = s.k[i].accept(); s.c[i] = c; f = c.makefile("rb")
        try:
            while len(h := f.read(4)) == 4: s.frame(i, f.read(struct.unpack(">I", h)[0]))
        except OSError: pass
    def put(s, i, b):
        with s.lock:
            if s.c[i]:
                try: s.c[i].sendall(struct.pack(">I", len(b)) + b)
                except OSError: pass
    def frame(s, i, b):
        if s.hook and s.hook(i, b): return
        drop, dup, swap, bad = s.p; x = s.r.random; s.n[0] += 1
        if x() < drop: s.n[1] += 1; return
        if x() < bad and len(b) > 60: k = s.r.randrange(14, len(b)); b = b[:k] + bytes([b[k] ^ 1 << s.r.randrange(8)]) + b[k + 1:]; s.n[4] += 1
        if x() < swap and i not in s.held: s.held[i] = b; s.n[3] += 1; threading.Timer(.03, s.flush, (i,)).start(); return
        s.put(1 - i, b)
        if x() < dup: s.put(1 - i, b); s.n[2] += 1
        s.flush(i)
    def flush(s, i):
        b = s.held.pop(i, None)
        if b: s.put(1 - i, b)
    def close(s):
        for c in (*s.c, *s.k):
            if c: c.close()
        if s.q: s.q.kill(); s.q.wait()
class Out:
    def __init__(s, name): s.name = name; s.o = []
    def ok(s, n, g, i=""): s.o.append(("ok   " if g else "NG   ") + n + (f"  {i}" if i != "" else "")); return g
def group(name):
    def deco(f):
        def g(*a):
            b = Out(name); res = []
            try: f(b, res, *a)
            except Exception as e: b.o.append(f"NG 例外 {repr(e)[-1100:]}")
            for x in res: x.close()
            return f"== {name}{' ' + a[0] if a else ''}\n   " + "\n   ".join(b.o)
        return g
    return deco
def online(v, t=12):
    e = time.time() + t
    while time.time() < e:
        if "state ready" in (r := v.run("cat /dev/net")): return r
        v.run("sleep 0.2")
    raise TimeoutError("DHCP " + r)
@group("カード")
def card(b, res, kind):
    v = VM(None, 64, extra=("-netdev", "user,id=n", "-device", f"{kind},netdev=n")); res.append(v); v.boot(40); r = online(v); b.ok("自動設定", "ip 10.0.2.15" in r and "gateway 10.0.2.2" in r and v.run("cat /etc/resolv.conf") == "nameserver 10.0.2.3"); b.ok("ping", "3 packets received" in v.run("busybox ping -c 3 -i 0.2 10.0.2.2"))
    r = v.run(f"time busybox wget -q -O /tmp/a http://10.0.2.2:{WEB}/ && sha256sum /tmp/a", 30); b.ok("受け取る 2MB", HASH in r, r.split("\n")[0]); p = sink(len(DATA)); r = v.run(f"time busybox nc 10.0.2.2 {p} < /tmp/a", 30); b.ok("送る 2MB", HASH in r, r.split("\n")[-1])
    f0 = v.run("free | tail -n 1"); v.run(f"i=0; while [ $i -lt 40 ]; do busybox wget -q -O /dev/null http://10.0.2.2:{WEB}/; i=$((i+1)); done", 60); v.run("sleep 2"); f1 = v.run("free | tail -n 1"); b.ok("40 回つないでもメモリが減らない", abs(int(f0.split()[3][:-1]) - int(f1.split()[3][:-1])) < 300, f0.split()[3] + " -> " + f1.split()[3])
    r = v.run(" & ".join(f"busybox wget -q -O /tmp/p{i} http://10.0.2.2:{WEB}/" for i in range(5)) + " & wait; sha256sum /tmp/p?", 40); b.ok("5 本同時", r.count(HASH) == 5); b.ok("乱数が毎回違う", len({v.run("head -c 16 /dev/urandom | hexdump") for _ in range(4)}) == 4); b.ok("切る", "state off" in v.run("echo off > /dev/net; cat /dev/net")); b.ok("切れば届かない", v.run("busybox ping -c 1 -W 1 10.0.2.2 > /dev/null 2>&1; echo $?") == "1"); v.run("echo static 10.0.2.77 255.255.255.0 10.0.2.2 10.0.2.3 > /dev/net"); b.ok("手で設定", HASH in v.run(f"busybox wget -q -O - http://10.0.2.2:{WEB}/ | sha256sum", 20))
@group("意地悪な回線")
def rough(b, res, mode):
    w = Wire(**dict(落とす=dict(drop=.04), 入れ替えと二重=dict(swap=.15, dup=.1), 全部=dict(drop=.02, swap=.05, dup=.03, bad=.02))[mode]); res.append(w); v = VM(None, 64, extra=w.args); res.insert(0, v); v.boot(40); online(v, 30)
    n = 300_000; h = hashlib.sha256(DATA[:n]).hexdigest(); r = v.run(f"time busybox wget -q -O /tmp/a http://10.0.2.2:{WEB}/{n} && sha256sum /tmp/a", 90); b.ok("受け取る 0.3MB", h in r, r.split("\n")[0]); p = sink(n); r = v.run(f"time busybox nc 10.0.2.2 {p} < /tmp/a", 90); b.ok("送る 0.3MB", h in r, r.split("\n")[-1]); b.ok("意地悪の数", w.n[0] > 100, f"全{w.n[0]} 落{w.n[1]} 二重{w.n[2]} 入替{w.n[3]} 壊{w.n[4]}")
# ---- 相手を全部こちらで演じる ----
def csum(b): b += b"\0" * (len(b) % 2); s = sum(struct.unpack(f">{len(b) // 2}H", b)); s = (s & 0xffff) + (s >> 16); return ~(s + (s >> 16)) & 0xffff
GM = b"\x52\x55\x0a\0\x02\x02"; GW = bytes((10, 9, 0, 1)); ME = bytes((10, 9, 0, 50))
def ip4(proto, p, src=GW, dst=ME, mac=b"\xff" * 6): h = struct.pack(">BBHHHBBH4s4s", 0x45, 0, 20 + len(p), 7, 0, 64, proto, 0, src, dst); return mac + GM + b"\x08\0" + h[:10] + struct.pack(">H", csum(h)) + h[12:] + p
def tcp(sp, dp, seq, ack, fl, d=b"", win=65000, opt=b""): t = struct.pack(">HHIIBBHHH", sp, dp, seq & 0xffffffff, ack & 0xffffffff, (5 + len(opt) // 4) << 4, fl, win, 0, 0) + opt + d; return t[:16] + struct.pack(">H", csum(GW + ME + struct.pack(">BBH", 0, 6, len(t)) + t)) + t[18:]
class Peer(Wire):
    lease = 3600; mode = "ok"
    def __init__(s): super().__init__(slirp=False); s.hook = s.see; s.dhcp = []; s.tcp = []; s.mac = b"\xff" * 6; s.on = None; s.opts = []
    def see(s, i, b):
        t = b[12:14]
        if t == b"\x08\x06" and b[20:22] == b"\0\1" and b[38:42] == GW: s.put(0, b[6:12] + GM + b[12:20] + b"\0\2" + GM + GW + b[22:32])
        elif t == b"\x08\0":
            l4 = b[14 + (b[14] & 15) * 4:14 + struct.unpack(">H", b[16:18])[0]]; s.mac = b[6:12]
            if b[23] == 17 and l4[2:4] == b"\0\x43":
                d = l4[8:]; k = d[242]; s.dhcp.append((time.time(), k, d[12:16]))
                if s.mode == "silent": return True
                kind = {1: 2, 3: 5}[k] if s.mode != "nak" or k == 1 else 6; o = bytes((53, 1, kind, 54, 4)) + GW + b"\x33\4" + struct.pack(">I", s.lease) + b"\1\4\xff\xff\xff\0\3\4" + GW + b"\6\4" + GW + b"\xff"
                r = b"\2\1\6\0" + d[4:8] + bytes(8) + ME + bytes(8) + d[28:44] + bytes(192) + b"\x63\x82\x53\x63" + o; u = struct.pack(">HHHH", 67, 68, 8 + len(r), 0) + r; s.put(0, ip4(17, u, dst=b"\xff" * 4))
            elif b[23] == 6:
                sp, dp, seq, ack, off, fl, win = struct.unpack(">HHIIBBH", l4[:16]); x = (sp, dp, seq, ack, fl, win, l4[(off >> 4) * 4:]); s.tcp.append(x); s.opts.append(l4[20:(off >> 4) * 4])
                if s.on: s.on(*x)
        return True
    def say(s, *a, **k): s.put(0, ip4(6, tcp(*a, **k), mac=s.mac))
@group("断られる・途中で切れる・待たされる")
def refuse(b, res):
    w = Peer(); res.append(w); v = VM(None, 64, extra=w.args); res.insert(0, v); v.boot(40); online(v)
    w.on = lambda sp, dp, seq, ack, fl, win, d: fl & 2 and w.say(dp, sp, 0, seq + 1, 0x14); t = time.time(); r = v.run("busybox wget -O - http://10.9.0.1:5/ 2>&1"); b.ok("断られたらすぐ分かる", "refused" in r and time.time() - t < 1.5, r.replace("\n", " "))
    st = {}
    def serve(sp, dp, seq, ack, fl, win, d):
        if fl & 2: st.clear(); st.update(got=b"", me=1000); w.say(dp, sp, 1000, seq + 1, 0x12, opt=b"\2\4\5\xb4\4\2\1\1"); st["me"] += 1; return
        if fl & 4: st["rst"] = 1; return
        if d and seq == st.get("exp", seq): st["got"] += d; st["exp"] = seq + len(d)
        if d or fl & 1: st["play"](sp, dp, seq + len(d) + (fl & 1), fl)
    w.on = serve
    st0 = lambda f: st.__setitem__("play", f)
    def with_play(f):
        def g(*a):
            if a[4] & 2: serve(*a); st["play"] = f; return
            serve(*a)
        w.on = g
    def cut(sp, dp, ack, fl): w.say(dp, sp, st["me"], ack, 0x18, b"hello"); w.say(dp, sp, st["me"] + 5, ack, 0x14)
    with_play(cut); r = v.run("busybox wget -O - http://10.9.0.1/ 2>&1"); b.ok("途中で切られる", "hello" not in r and "reset" in r, r.replace("\n", " "))
    def fake(sp, dp, ack, fl): w.say(dp, sp, st["me"] + 5000, ack, 4); w.say(dp, sp, st["me"] - 1, ack, 4); w.say(dp, sp, st["me"], ack, 0x18, b"alive"); w.say(dp, sp, st["me"] + 5, ack, 0x11)
    with_play(fake); r = v.run("echo x | busybox nc 10.9.0.1 80 2>&1; echo $?"); b.ok("番号の合わない切断 (なりすまし) は無視", r == "alive0", r.replace("\n", " "))
    def holes(sp, dp, ack, fl):   # 後ろから順に、重なりありで届く
        if st.get("done"): return
        st["done"] = 1; t = bytes(range(65, 91)) * 40; m = st["me"]
        for a, z in ((900, 1040), (500, 700), (650, 950), (100, 510), (0, 120)): w.say(dp, sp, m + a, ack, 0x10, t[a:z])
        w.say(dp, sp, m + 1040, ack, 0x11)
    n = len(w.tcp); with_play(holes); r = v.run("echo x | busybox nc 10.9.0.1 80 | sha256sum"); b.ok("逆順・重なりを組み立てる", hashlib.sha256(bytes(range(65, 91)) * 40).hexdigest() in r)
    want = b"\1\1\5\x0a" + struct.pack(">II", 1001 + 900, 1001 + 1040); b.ok("先に届いた範囲を教える (SACK)", want in w.opts, len(w.opts))
    box = dict(win=0, got=b"", n=0)
    def full(sp, dp, seq, ack, fl, win, d):   # 相手の受け口がいっぱい → しばらくして空く
        if fl & 2: box.update(base=seq + 1, t=time.time()); w.say(dp, sp, 1000, seq + 1, 0x12, win=0, opt=b"\2\4\5\xb4"); return
        if fl & 4: return
        wn = 0 if time.time() - box["t"] < 2.5 else 3000; o = seq - box["base"]
        if d and wn and o <= len(box["got"]): box["got"] = box["got"][:o] + d
        box["n"] += len(d) == 1; w.say(dp, sp, 1001, box["base"] + len(box["got"]), 0x10, win=wn)
        if len(box["got"]) >= 20000 and not box.get("end"): box["end"] = 1; w.say(dp, sp, 1001, box["base"] + len(box["got"]), 0x11, win=3000)
    w.on = full; v.run("head -c 20000 /bin/kbox > /tmp/k; busybox nc 10.9.0.1 81 < /tmp/k", 30); b.ok("相手がいっぱいなら待ち、空いたら続ける", box["got"][:20000] == (R / "build/kbox").read_bytes()[:20000], f"空き確認 {box['n']} 回")
    w.on = None; n = len(w.tcp); v.run("busybox timeout 8 busybox nc 10.9.0.1 82 < /dev/null", 20); s = [x for x in w.tcp[n:] if x[1] == 82]; b.ok("返事がなければ間をあけて聞き直す", 3 <= len(s) <= 5 and len({x[2] for x in s}) == 1, len(s)); b.ok("つなぐたびに番号が変わる", len({x[2] for x in w.tcp if x[4] & 2}) >= 5 and len({x[0] for x in w.tcp if x[4] & 2}) >= 5)
    n = len(w.tcp); w.say(99, 22, 5, 0, 2); time.sleep(.5); r = w.tcp[n:]; b.ok("外からの接続は断る", len(r) == 1 and r[0][4] == 0x14, r)
@group("DHCP")
def dhcp(b, res):
    w = Peer(); w.lease = 60; w.mode = "silent"; res.append(w); v = VM(None, 64, extra=w.args); res.insert(0, v); v.boot(40); time.sleep(4); b.ok("返事がなくても動く", "state asking" in v.run("cat /dev/net") and len(w.dhcp) in (2, 3, 4), len(w.dhcp)); w.mode = "ok"; online(v, 15); b.ok("あとから返事が来ればつながる", "ip 10.9.0.50" in v.run("cat /dev/net"))
    n = len(w.dhcp); w.mode = "nak"; t0 = time.time(); u0 = float(v.run("cat /proc/uptime").split()[0])
    while len(w.dhcp) == n and time.time() - t0 < 60: time.sleep(.2)
    time.sleep(1); b.ok("   待った秒数 (PC の時計 / OS の時計)", True, f'{time.time() - t0:.0f} / {float(v.run("cat /proc/uptime").split()[0]) - u0:.0f}'); k = w.dhcp[n:]; b.ok("期限の半分で延長を頼む", bool(k) and k[0][1:] == (3, ME), k[:1]); b.ok("断られたら住所を返す", "ip 0.0.0.0" in v.run("cat /dev/net")); w.mode = "ok"; online(v, 40); b.ok("取り直す", True)
@group("でたらめなパケット")
def fuzz(b, res, seed):
    w = Peer(); res.append(w); v = VM(None, 64, extra=w.args); res.insert(0, v); v.boot(40); online(v); r = random.Random(int(seed)); cap = []; st = {}
    def on(sp, dp, seq, ack, fl, win, d): st.update(sp=sp, dp=dp, seq=seq + len(d) + (fl & 1) + (fl >> 1 & 1), ack=ack); cap.append(1); fl & 2 and w.say(dp, sp, 1000, seq + 1, 0x12, opt=b"\2\4\5\xb4")
    w.on = on; v.run("busybox sleep 100 | busybox nc 10.9.0.1 80 > /dev/null 2>&1 &"); time.sleep(1); mem = lambda c, t=15: int(__import__("re").search(r"Mem:\s+\d+K\s+\d+K\s+(\d+)K", v.run(c, t)).group(1)); f0 = mem("free"); sent = 0; t = time.time()
    while time.time() - t < 14:
        k = r.randrange(7); p = r.randbytes(r.choice((0, 1, 8, 20, 60, 500, 1460)))
        if k == 0: f = w.mac + GM + r.choice((b"\x08\0", b"\x08\6", r.randbytes(2))) + p
        elif k == 1: f = ip4(r.choice((1, 6, 17, r.randrange(256))), p, mac=w.mac)
        elif k == 2: f = ip4(6, tcp(80, st.get("sp", 1), st.get("ack", 1001) + r.choice((0, 0, 1, -1, 1000, 60000, 1 << 31)), st.get("seq", 0) + r.choice((0, 0, 1, -1, 5000)), r.randrange(64) & ~4, p, r.choice((0, 1, 65535)), r.randbytes(4 * r.randrange(0, 11))), mac=w.mac)
        elif k == 3: u = struct.pack(">HHHH", 67, 68, r.choice((8 + len(p), r.randrange(65536))), 0) + p; f = ip4(17, u, dst=b"\xff" * 4)
        elif k == 6:   # 名前引きの返事らしきもの
            q = b"\0\1\x81\x80\0\1" + struct.pack(">H", r.choice((1, 2, 65535))) + bytes(4) + b"".join(bytes([len(x)]) + x for x in (r.randbytes(r.randrange(1, 64)) for _ in range(r.randrange(1, 5)))) + b"\0\0\1\0\1" + (b"\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4" + r.randbytes(4)) * r.randrange(1, 4); q = bytearray(q); [q.__setitem__(r.randrange(len(q)), r.randrange(256)) for _ in range(r.randrange(4))]; q = bytes(q[:r.randrange(1, len(q) + 1)] if r.random() < .3 else q); f = ip4(17, struct.pack(">HHHH", 53, r.randrange(65536), 8 + len(q), 0) + q, mac=w.mac)
        elif k == 4: f = ip4(1, b"\x08\0" + struct.pack(">H", csum(b"\x08\0\0\0" + p)) + p, mac=w.mac)
        else: f = bytearray(ip4(6, tcp(80, st.get("sp", 1), st.get("ack", 1001), st.get("seq", 0), 16, p), mac=w.mac)); f[14 + r.randrange(40)] = r.randrange(256); f = bytes(f)
        w.put(0, f[:1514]); sent += 1
        if sent % 40 == 0: time.sleep(.01)
    r1 = v.run("echo alive", 20); b.ok("止まらない", r1 == "alive", f"{sent} 個"); v.run("busybox killall busybox; sleep 1"); time.sleep(1); online(v, 90); f1 = mem("sleep 21; free", 40); b.ok("メモリが減らない", f0 - f1 < 300, f"{f0}K -> {f1}K"); n = v.run("grep -c name /dev/netcon"); b.ok("覚えた名前", n == "16", n); b.ok("コンソールに異常なし", "PANIC" not in v.out and "exception" not in v.out)
NAME = {card: "card", rough: "rough", refuse: "refuse", dhcp: "dhcp", fuzz: "fuzz"}
T = [(card, "e1000"), (card, "virtio-net-pci"), (rough, "落とす"), (rough, "入れ替えと二重"), (rough, "全部"), (refuse,), (dhcp,), (fuzz, "1"), (fuzz, "2")]
if __name__ == "__main__":
    A = sys.argv[1:]
    with cf.ThreadPoolExecutor(3) as ex:
        for f in [ex.submit(x[0], *x[1:]) for x in T if not A or NAME[x[0]] in A or set(x[1:]) & set(A)]: print(f.result(), flush=True)
