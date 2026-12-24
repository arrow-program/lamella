"""命令数の計測: -icount shift=0 では 1 命令 = 仮想時間 1ns。PC の速さに左右されない"""
import re
from vm import VM
v = VM(mem=64, extra=("-icount", "shift=0,sleep=off"))
def up(): return float(v.run("cat /proc/uptime", 40).split()[0])
try:
    v.boot(50); t = v.run("cat /dev/bootlog"); g = lambda n: int(re.search(rf"^0 (\d+) \d+ . {n} ", t, re.M)[1]); r = int(t.split()[1]); print("起動 (ブートローダーの後、プロンプトまで): %.1f 百万命令、うちカーネル %.1f (時計を測る 50ms の待ち = 50 を含む)" % ((r - g("K0")) / 1000, (g("P0") - g("K0")) / 1000))   # 記録は 1us = 千命令の細かさ
    for c in ["true", "ls /bin", "/linux/busybox true", "/linux/busybox ls /bin", "/windows/hello.exe", "sha256sum /bin/kbox", "seq 1 2000"]:
        r = re.findall(r"real ([\d.]+)s", v.run(f"time {c} > /dev/null", 40)); print(f"{c:28} {float(r[-1])*1000:8.0f} 百万命令" if r else (c, r))
finally: v.close()
