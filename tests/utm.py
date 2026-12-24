"""Checks start, screen, resolution changes and keyboard with every graphics card"""
import concurrent.futures as cf, sys, struct
from vm import VM, R
N = ("-nodefaults", "-vga", "none")
C = {"A-VGA": ("-device", "VGA"), "B-virtio-gpu-pci": ("-device", "virtio-gpu-pci"), "C-bochs-display": ("-device", "bochs-display"), "D-virtio-vga": ("-device", "virtio-vga"),
     "E-cirrus": ("-device", "cirrus-vga"), "H-qxl": ("-device", "qxl-vga"), "F-virtio-gpu-q35": ("-machine", "q35", "-device", "virtio-gpu-pci"), "G-none": ()}
def go(k):
    v = VM(R / "build/lamella.img", 64 if "q35" not in k else 256, extra=N + C[k]); o = []
    try:
        v.boot(40); o.append(v.run("cat /dev/display")); v.run("clear; help; ls -l /"); v.shot(R / f"build/s-{k}.png")
        r = v.run("display 1024x768; echo $?; seq 1 60 | tail -n 3; cat /dev/display; display 5x5 2>/dev/null; echo $?"); o.append(r.replace("\n", " | ")); v.shot(R / f"build/m-{k}.png")
        for x in "e c h o spc o k ret".split(): v.mon("sendkey " + x)
        try: v.until(r"\nok\r", 4); o.append("key OK")
        except TimeoutError: o.append("key NG")
        t = v.run("time /linux/busybox seq 1 20000 2>&1", 40).split("\n")[-2:]; o.append(" ".join(t))
    except Exception as e: o.append("NG " + str(e)[-400:])
    finally: v.close()
    return k + "\n   " + "\n   ".join(o)
with cf.ThreadPoolExecutor(4) as ex: print("\n".join(ex.map(go, sys.argv[1:] or C)))
