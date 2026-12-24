"""Tests of the network app: opening, the other side and the amounts, redrawing while busy, lightness while quiet, disconnecting and resizing"""
import http.server, sys, threading, time
from desktop import Desk
from vm import R
BIN = R / "build"
class Slow(http.server.BaseHTTPRequestHandler):
    """Sends while slowly getting faster and slower"""
    def do_GET(s):
        import math; s.send_response(200); s.end_headers(); t = time.time()
        try:
            while time.time() - t < 14: s.wfile.write(b"x" * int(6000 + 5000 * math.sin(time.time() * 2.2))); time.sleep(.05)
        except OSError: pass
    def log_message(s, *a): pass
h = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Slow); threading.Thread(target=h.serve_forever, daemon=True).start()
d = Desk(extra=("-netdev", "user,id=n", "-device", "e1000,netdev=n")); c, v = d.c, d.v
try:
    d.start(); n = d.stat()[2]; v.run("network > /tmp/nw.log 2>&1 &"); d.ok("open", d.wait(lambda: d.stat()[2] == n + 1, 8)); time.sleep(.6); d.same("quiet"); d.shot("tr1")
    v.run(f"busybox wget -q -O /dev/null http://10.0.2.2:{h.server_port}/ & (busybox ping -c 12 -i 0.5 10.0.2.3; busybox nslookup example.com) > /dev/null 2>&1 &"); time.sleep(1); v.run("busybox wget -q -O /dev/null http://example.com/", 20); time.sleep(5); d.shot("tr2"); r = v.run("cat /dev/netcon"); d.ok("name of the other side and program", "example.com" in r and "busybox" in r, r.replace("\n", " | "))
    if "--gif" in sys.argv:   # moving picture for the introduction
        from PIL import Image; f = []
        for i in range(36): d.shot("gif"); f.append(Image.open(BIN / "desk-virtio-gpu-pci-gif.png").convert("RGB").crop((130, 46, 772, 519))); time.sleep(.02)
        f[0].save(BIN / "traffic.gif", save_all=True, append_images=f[1:], duration=90, loop=0, optimize=True)
    time.sleep(1.5); d.shot("tr3"); v.run("busybox killall busybox"); time.sleep(4); v.run("kill -STOP $(busybox pidof network)"); d.same("after it stopped"); v.run("kill -CONT $(busybox pidof network)"); d.shot("tr4"); a = v.run("cat /proc/$(busybox pidof network)/stat").split(); time.sleep(4); b = v.run("cat /proc/$(busybox pidof network)/stat").split(); d.ok("CPU while quiet", "network" in a[1] and int(b[13]) + int(b[14]) - int(a[13]) - int(a[14]) <= 8, f"in 4 seconds {int(b[13]) + int(b[14]) - int(a[13]) - int(a[14])}/400")
    v.run("net off"); time.sleep(1); v.run("kill -STOP $(busybox pidof network)"); d.same("disconnected from the network"); d.shot("tr5"); v.run("kill -CONT $(busybox pidof network)"); d.ok("no errors in the log", v.run("cat /tmp/desk.log /tmp/nw.log") == "")
except Exception as e: d.o.append(d.why(e))
finally: v.close()
print("== network app\n   " + "\n   ".join(d.o)); sys.exit(any(x.startswith("NG") for x in d.o))
