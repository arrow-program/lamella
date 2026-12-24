"""命令数の計測: -icount shift=0 では 1 命令 = 仮想時間 1ns。PC の速さに左右されない"""
import re
from vm import VM
v = VM(mem=64, extra=("-icount", "shift=0,sleep=off"))
def up(): return float(v.run("cat /proc/uptime", 40).split()[0])
try:
    v.boot(50); print("起動 (カーネル開始からプロンプト後の最初のコマンドまで): %d 百万命令以下" % (up() * 1000))
    for c in ["true", "ls /bin", "/linux/busybox true", "/linux/busybox ls /bin", "/windows/hello.exe", "sha256sum /bin/kbox", "seq 1 2000"]:
        r = re.findall(r"real ([\d.]+)s", v.run(f"time {c} > /dev/null", 40)); print(f"{c:28} {float(r[-1])*1000:8.0f} 百万命令" if r else (c, r))
finally: v.close()
