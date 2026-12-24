"""Speed of copying memory (real time)"""
import re
from vm import VM
v = VM()
try:
    v.boot()
    for c in ["/linux/busybox dd if=/dev/zero of=/dev/null bs=1M count=100", "/linux/busybox dd if=/dev/zero of=/tmp/z bs=1M count=40", "sh -c 'for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do /linux/busybox true; done'"]:
        print(re.findall(r"real [\d.]+s", v.run(f"time {c} 2>&1", 50)), c[:60])
finally: v.close()
