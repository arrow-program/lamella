"""Counts instructions: with -icount shift=0, 1 instruction = 1ns of virtual time. Does not depend on the speed of the PC"""
import re
from vm import VM
v = VM(mem=64, extra=("-icount", "shift=0,sleep=off"))
def up(): return float(v.run("cat /proc/uptime", 40).split()[0])
try:
    v.boot(50); t = v.run("cat /dev/bootlog"); g = lambda n: int(re.search(rf"^0 (\d+) \d+ . {n} ", t, re.M)[1]); r = int(t.split()[1]); print("start (after the boot loader, up to the prompt): %.1f million instructions, %.1f of them in the kernel (including 50 for the 50ms wait that measures the clock)" % ((r - g("K0")) / 1000, (g("P0") - g("K0")) / 1000))   # the record is in steps of 1us = a thousand instructions
    for c in ["true", "ls /bin", "/linux/busybox true", "/linux/busybox ls /bin", "/windows/hello.exe", "sha256sum /bin/kbox", "seq 1 2000"]:
        r = re.findall(r"real ([\d.]+)s", v.run(f"time {c} > /dev/null", 40)); print(f"{c:28} {float(r[-1])*1000:8.0f} million instructions" if r else (c, r))
finally: v.close()
