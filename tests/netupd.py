"""Tests of updates from the internet: a fake GitHub on this PC (TLS 1.3, with redirects) tries normal updates, cuts, tampering, no signature, a wrong key and more. Arguments choose the groups"""
import concurrent.futures as cf, http.server, os, pathlib, re, shutil, socket, ssl, subprocess, sys, tempfile, threading, time
from vm import VM, R
sys.path.insert(0, str(R / "tools")); import sign, usbimg
from update import pack, Box, OLD
SEED = os.urandom(32); PUB = sign.public(SEED).hex(); CD = pathlib.Path(tempfile.mkdtemp(prefix="lamcert-"))
subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-keyout", CD / "k.pem", "-out", CD / "c.pem", "-days", "2", "-subj", "/CN=test"], check=True, capture_output=True, env={**os.environ, "MSYS2_ARG_CONV_EXCL": "*"})
def signed(d, seed=SEED): d = bytearray(d); d[336:400] = sign.sign(seed, sign.digest(bytes(d))); return bytes(d)
class Srv:
    """Changing mode changes what it does"""
    def __init__(s, data, tls=True, only12=False):
        s.data = data; s.mode = "ok"; s.log = []; s.cuts = 0; o = s
        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"
            def log_message(h, *a): pass
            def go(h, code, body=b"", **k):
                h.send_response(code)
                for a, b in k.items(): h.send_header(a.replace("_", "-"), b)
                h.send_header("Content-Length", str(len(body))); h.end_headers(); h.wfile.write(body)
            def do_GET(h):
                o.log.append((h.path[:60], h.headers.get("Range"))); m = o.mode; base = f"{'https' if tls else 'http'}://10.0.2.2:{o.port}"
                if m == "404": return h.go(404, b"no")
                if m == "loop": return h.go(302, Location=h.path + "x")
                if m == "down": return h.go(302, Location="http://10.0.2.2:1/x")
                if h.path == "/latest": return h.go(302, Location="/v9/lamella.upd")
                if h.path.startswith("/v9"): return h.go(302, Location=base + "/asset?" + "s=%2B" * 200)
                a, b = map(int, re.match(r"bytes=(\d+)-(\d+)", h.headers["Range"]).groups()); d = o.data
                if m == "norange": return h.go(200, d)
                if m == "swap" and b > 600: d = d[:700000] + b"\0\1\2\3" + d[700004:]
                if m == "short": d = d[:300000]
                if a >= len(d): return h.go(416)
                p = d[a:b + 1]; h.send_response(206); h.send_header("Content-Range", f"bytes {a}-{a + len(p) - 1}/{len(d)}"); h.send_header("Content-Length", str(len(p))); h.end_headers()
                if m.startswith("cut") and len(p) > 600:
                    n = int(m[3:]); o.cuts += 1; h.wfile.write(p[:n]); h.wfile.flush(); time.sleep(.05); h.connection.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, b"\1\0\0\0"); socket.socket.close(h.connection); h.close_connection = True; return
                h.wfile.write(p)
            def handle_one_request(h):
                try: super().handle_one_request()
                except (OSError, ValueError, AttributeError): h.close_connection = True
        class T(http.server.ThreadingHTTPServer):
            daemon_threads = True
            def handle_error(t, *a): pass
            def finish_request(t, c, a):
                if tls:
                    try: c = o.ctx.wrap_socket(c, server_side=True)
                    except (OSError, ssl.SSLError) as e: o.log.append(("TLS", repr(e)[:90])); return
                H(c, a, t)
        if tls: s.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); s.ctx.load_cert_chain(CD / "c.pem", CD / "k.pem"); s.ctx.maximum_version = ssl.TLSVersion.TLSv1_2 if only12 else ssl.TLSVersion.TLSv1_3
        s.h = T(("127.0.0.1", 0), H); s.port = s.h.server_port; s.url = f"{'https' if tls else 'http'}://10.0.2.2:{s.port}/latest"; threading.Thread(target=s.h.serve_forever, daemon=True).start()
def raw(f):
    k = socket.create_server(("127.0.0.1", 0))
    def g():
        while True:
            c, _ = k.accept()
            try: f(c)
            except OSError: pass
    threading.Thread(target=g, daemon=True).start(); return f"https://10.0.2.2:{k.getsockname()[1]}/latest"
def group(name):
    def deco(f):
        def g():
            b = Box(name); e = None
            try: f(b)
            except Exception as x: e = x
            return b.end(e)
        return g
    return deco
NIC = ("-netdev", "user,id=n", "-device", "e1000,netdev=n")
def start(b, url, key=PUB, usb=None):
    v = b.boot(usb, extra=NIC); conf(v, url, key)
    for _ in range(50):
        if "state ready" in v.run("cat /dev/net"): return v
        v.run("sleep 0.1")
    raise TimeoutError("DHCP")
def conf(v, url, key=PUB): v.run(f"echo url {url} > /etc/update.conf; echo key {key} >> /etc/update.conf")
@group("Normal")
def normal(b):
    s = Srv(signed(pack("9.1", 100))); v = start(b, s.url); r = v.run("time update --check", 30); b.ok("only looking takes 512 bytes", "9.1" in r and "signed" in r and all(x[1] == "bytes=0-511" for x in s.log), r.split("\n")[-1]); b.ok("nothing has changed yet", b.st() == (OLD, "-", "ok")); r = v.run("time update -y", 60); b.ok("install it", "Ready." in r, r.split("\n")[-1]); b.ok("no temporary files are left", "No such" in v.run("ls /tmp/.update 2>&1")); b.reboot(); v = b.boot(extra=NIC); b.ok("starts the new version", b.st() == ("9.1", OLD, "ok"), b.st())
    conf(v, s.url); v.run("sleep 2"); b.ok("does nothing when up to date", "already up to date" in v.run("update -y", 30)); s.data = signed(pack("8.0", -100)); b.ok("does not offer an older version (even if signed)", "already up to date" in v.run("update -y", 30)); s.data = signed(pack("9.4", 300)); s.mode = "norange"; r = v.run("update -y --net", 60); b.ok("a server that cannot send from the middle", "Ready." in r, "" if "Ready." in r else r[-300:])
@group("The line is cut")
def cut(b):
    s = Srv(signed(pack("9.2", 100))); s.mode = "cut700000"; v = start(b, s.url); r = v.run("time update -y", 100); b.ok("goes on from there after every cut", "Ready." in r and s.cuts >= 5, f"{s.cuts} times  " + r.split("\n")[-1]); s.data = signed(pack("9.3", 200)); s.mode = "cut0"; r = v.run("update -y", 100); b.ok("gives up if there is no progress", "connection was lost" in r and "not changed" in r); v.send("update -y\n"); s.mode = "ok"; v.until(r"Downloading [2-9]\d%", 30); b.ok("power loss -> as before", True); b.boot(extra=NIC); b.ok("starts the version installed before", b.st() == ("9.2", OLD, "ok"), b.st())
    v = start(b, s.url); v.send("update -y\n"); v.until(r"Downloading 1\d%", 30); v.s.sendall(b"\3"); r = v.until(r"#(\x1b\[0m)? (\x1b\[K)?", 10); b.ok("Ctrl+C stops it", v.run("echo alive") == "alive"); b.ok("can still update afterwards", "Ready." in v.run("update -y", 60))
@group("Suspicious files")
def evil(b):
    good = signed(pack("9.5", 100)); s = Srv(good); v = start(b, s.url)
    def no(name, want, t=60): r = v.run("update -y", t); b.ok(name, want in r and "Ready." not in r, "" if want in r else r[-300:])
    s.mode = "swap"; no("contents tampered with", "damaged"); s.mode = "ok"; s.data = pack("9.5", 100); no("no signature", "not signed with the right key"); s.data = signed(pack("9.5", 100), os.urandom(32)); no("signed with another key", "not signed with the right key"); d = bytearray(good); d[64:68] = b"99.9"; s.data = bytes(d); no("only the version number changed", "not signed with the right key"); d = bytearray(good); d[400] = 4; s.data = bytes(d); no("a change where it looks outside the signature", "not signed with the right key")
    s.data = good; conf(v, s.url, "00" * 32); no("bad public key", "not signed with the right key"); v.run(f"echo url {s.url} > /etc/update.conf"); no("no key set", "not set up"); conf(v, s.url); s.data = b"<html>" * 1000; no("not an update file", "is not an update"); s.data = good; s.mode = "404"; no("no such file", "not on the server"); s.mode = "loop"; no("redirects without end", "too many redirects"); s.mode = "down"; no("redirect to an unencrypted address", "bad address"); s.mode = "short"; no("too short", "too short"); s.mode = "ok"; b.ok("all refused, and this version is fine", b.st() == (OLD, "-", "ok"), b.st()); b.ok("the right one goes in", "Ready." in v.run("update -y", 60))
    P = usbimg.make(bytes(d)); f = b.d / "bad.img"; f.write_bytes(P); v = start(b, "http://10.0.2.2:1/", usb=f); r = v.run("update -y", 40); b.ok("a bad signature is refused from USB too", "wrong signature" in r, r[-200:] if "wrong" not in r else ""); f.write_bytes(usbimg.make(good)); v = start(b, "http://10.0.2.2:1/", usb=f); b.ok("the signature is checked and shown for USB too", ", signed" in v.run("update --check", 40)); f.write_bytes(usbimg.make(pack("9.6", 300))); v = start(b, "http://10.0.2.2:1/", usb=f); b.ok("tells when a USB file has no signature", "NOT signed" in v.run("update --check", 40))
@group("A strange server")
def broken(b):
    v = start(b, Srv(b"", only12=True).url); T = lambda: v.run("time update --check", 60); r = T(); b.ok("a server with only TLS 1.2", "TLS 1.3" in r or "connection" in r, r.split("\n")[2])
    conf(v, Srv(signed(pack("9.7", 100)), tls=False).url); b.ok("plain http is fine if signed", "9.7" in T()); conf(v, raw(lambda c: (c.recv(999), c.sendall(b"HTTP/1.0 200 OK\r\n\r\n"), c.close()))); r = T(); b.ok("not a TLS server", "no update file" in r, r.split("\n")[2])
    conf(v, raw(lambda c: (c.recv(999), c.sendall(b"\x16\3\3\x40\0" + os.urandom(0x4000)), c.close()))); r = T(); b.ok("a random answer", "no update file" in r, r.split("\n")[2]); conf(v, raw(lambda c: (c.recv(999), c.close()))); r = T(); b.ok("hangs up at once", "no update file" in r, r.split("\n")[2])
    s = Srv(signed(pack("9.7", 100))); k = socket.create_server(("127.0.0.1", 0)); n = [0]
    def flip():   # a relay that changes 1 bit in the middle of TLS
        while True:
            c, _ = k.accept(); u = socket.create_connection(("127.0.0.1", s.port)); n[0] += 1; m = n[0]; st = [0]
            def pipe(x, y, bad):
                try:
                    while d := x.recv(65536):
                        if bad and st[0] <= 150 * m < st[0] + len(d): d = bytearray(d); d[150 * m - st[0]] ^= 1
                        st[0] += len(d) if bad else 0; y.sendall(d)
                except OSError: pass
                for z in (x, y): z.close()
            threading.Thread(target=pipe, args=(c, u, False), daemon=True).start(); threading.Thread(target=pipe, args=(u, c, True), daemon=True).start()
    threading.Thread(target=flip, daemon=True).start(); conf(v, f"https://10.0.2.2:{k.getsockname()[1]}/latest"); r = [T() for _ in range(4)]; b.ok("notices 1 changed bit inside the encryption", all("no update file" in x for x in r) and n[0] >= 8, n[0]); conf(v, "https://nosuch.invalid/x"); b.ok("name not found", "name was not found" in T()); conf(v, s.url); b.ok("connects properly at the end", "9.7" in T()); b.ok("memory", True, v.run("free | tail -n 1"))
    v = b.boot(); conf(v, s.url); r = v.run("update"); b.ok("a machine without a card", "there is no network" in r); b.ok("net explains it", "card none" in v.run("net")); v = b.boot(extra=("-netdev", "user,id=n", "-device", "ne2k_pci,netdev=n")); b.ok("an unknown card", "no supported" in v.run("net dhcp 2>&1"))
@group("Update window")
def gui(b):
    from desktop import Desk
    s = Srv(signed(pack("9.8", 100))); d = Desk(extra=NIC); c, v = d.c, d.v; d.o = b.o
    try:
        d.start(); conf(v, s.url); n = d.stat()[2]; v.run("updater > /dev/null 2>&1 &"); d.ok("open", d.wait(lambda: d.stat()[2] == n + 1, 8)); time.sleep(.5); d.shot("net1"); x, y = 131, 78; c.click(x + 80, y + 250 - 46 + 15); d.ok("Check online", d.wait(lambda: len(s.log) >= 3, 10)); time.sleep(1); d.shot("net2"); d.same("window with the update found"); c.click(x + 80, y + 250 - 46 + 15); d.ok("Install", d.wait(lambda: "9.8" in v.run("cat /dev/boot"), 40)); time.sleep(1); d.shot("net3"); d.same("window when done"); d.ok("no errors in the log", v.run("cat /tmp/desk.log") == "")
    except Exception as e: b.o.append(d.why(e))
    finally: v.close()
T = dict(normal=normal, cut=cut, evil=evil, broken=broken, gui=gui)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(3) as ex:
        for f in [ex.submit(T[k]) for k in (sys.argv[1:] or T)]: print(f.result(), flush=True)
    shutil.rmtree(CD, ignore_errors=True)
