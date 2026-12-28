"""Do programs hear that the network is there? Chromium stays "offline" and pages wait forever if they do not. Needs build.py --test"""
import sys, time
from vm import VM, R
v = VM(R / "build/test.img", 256, extra=("-netdev", "user,id=n", "-device", "e1000,netdev=n"))
try:
    v.boot(60)
    for _ in range(20):
        if "state ready" in v.run("cat /dev/net"): break
        time.sleep(.5)
    r = v.run("iftest", 20); print(r)
finally: v.close()
sys.exit(not r.strip().endswith("0 failures") or "NG" in r)
