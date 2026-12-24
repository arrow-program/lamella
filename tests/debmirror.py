"""Relay server for Debian. Files are kept in build/deb/cache, so tests do not download them again. Guests use http://10.0.2.2:PORT/debian"""
import hashlib, http.server, pathlib, re, threading, urllib.request
R = pathlib.Path(__file__).resolve().parent.parent; C = R / "build/deb/cache"; UP = "http://deb.debian.org"
class Mirror:
    def __init__(s, online=True, port=0):
        s.log, s.got, s.lock, s.hook = [], 0, threading.Lock(), None; o = s; C.mkdir(parents=True, exist_ok=True)
        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"
            def log_message(*a): pass
            def do_GET(h):
                o.log.append(h.path); d = o.data(h.path) if online or o.file(h.path).exists() else None
                if o.hook: d = o.hook(h, d)
                if d is False: return
                if d is None: h.send_response(404); h.send_header("Content-Length", "0"); h.end_headers(); return
                m = re.match(r"bytes=(\d+)-(\d+)", h.headers.get("Range", "")); a, b = (int(m[1]), min(int(m[2]), len(d) - 1)) if m else (0, len(d) - 1)
                if m and a >= len(d): h.send_response(416); h.send_header("Content-Length", "0"); h.end_headers(); return
                h.send_response(206 if m else 200); h.send_header("Content-Length", str(b - a + 1)); m and h.send_header("Content-Range", f"bytes {a}-{b}/{len(d)}"); h.send_header("Connection", "close"); h.end_headers()
                try: h.wfile.write(d[a:b + 1])
                except OSError: pass
        s.h = http.server.ThreadingHTTPServer(("127.0.0.1", port), H); s.port = s.h.server_port; s.h.handle_error = lambda *a: None; threading.Thread(target=s.h.serve_forever, daemon=True).start()
    def file(s, p): return C / re.sub(r"[^\w.+~%-]", "_", p.strip("/"))
    def data(s, p):
        f = s.file(p)
        with s.lock:
            if not f.exists():
                if s.got > 100 << 20: raise RuntimeError("more than 100MB was downloaded")
                try: d = urllib.request.urlopen(UP + p, timeout=60).read()
                except urllib.error.HTTPError: return None
                s.got += len(d); f.write_bytes(d); print(f"  downloaded {p}  {len(d) >> 10}KB", flush=True)
            return f.read_bytes()
    def list(s): u = f"http://10.0.2.2:{s.port}"; return f"deb {u}/debian trixie main\ndeb {u}/debian trixie-updates main\ndeb {u}/debian-security trixie-security main\n"
if __name__ == "__main__":   # for trying by hand: keep running on a given port
    import sys, time; Mirror(port=int(sys.argv[1]))
    while True: time.sleep(60)
