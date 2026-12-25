"""Makes a temporary VM in VirtualBox, checks start, screen, keys, saving and power off, and cleans up. Argument: name of the graphics card (3 kinds if left out)"""
import concurrent.futures as cf, os, pathlib, re, shutil, socket, subprocess, sys, tempfile, time, uuid
from vm import VM, R
VB = pathlib.Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Oracle/VirtualBox/VBoxManage.exe"
def vb(*a, ok=True):
    r = subprocess.run([str(VB), *map(str, a)], capture_output=True, text=True, errors="replace", timeout=60)
    if ok and r.returncode: raise RuntimeError(f"VBoxManage {a[0]}: {r.stderr.strip()[-500:]}")
    return r.stdout
class Box(VM):
    def __init__(s, gpu, img=None, mem=64, extra=(), bus="ide"):
        s.name = "lamella-test-" + uuid.uuid4().hex[:8]; s.dir = pathlib.Path(tempfile.mkdtemp(prefix="vbtmp-", dir=R / "build")); s.out = ""; s.s = None; s.made = False
        try:
            vb("convertfromraw", img or R / "build/lamella.img", s.dir / "k.vdi", "--format", "VDI")
            vb("createvm", "--name", s.name, "--basefolder", s.dir, "--ostype", "Other_64", "--register"); s.made = True
            k = socket.socket(); k.bind(("127.0.0.1", 0)); s.port = k.getsockname()[1]; k.close()
            vb("modifyvm", s.name, "--memory", mem, "--vram", 16, "--graphicscontroller", gpu, "--chipset", "piix3", "--firmware", "bios", "--ioapic", "on", "--nic1", "none", "--audio-enabled", "off",
               "--uart1", "0x3f8", 4, "--uart-mode1", "tcpserver", s.port, "--rtc-use-utc", "on", *extra)
            vb("storagectl", s.name, "--name", "D", "--add", bus); vb("storageattach", s.name, "--storagectl", "D", "--port", 0, "--device", 0, "--type", "hdd", "--medium", s.dir / "k.vdi")
            s.start()
        except BaseException: s.close(); raise
    def start(s): s.t0 = time.time(); s.pos = len(s.out); vb("startvm", s.name, "--type", "headless"); s.s = socket.create_connection(("127.0.0.1", s.port), 10)
    # if we send while the guest is printing, the TCP serial of VirtualBox may hold it until the next send, so wait a little
    def send(s, x): time.sleep(.1); super().send(x)
    def state(s):   # asking may fail while the power is going off
        m = re.search(r'VMState="(\w+)"', vb("showvminfo", s.name, "--machinereadable", ok=False)); return m[1] if m else "changing"
    def shot(s, path): vb("controlvm", s.name, "screenshotpng", path)
    def esc(s): vb("controlvm", s.name, "keyboardputscancode", "01", "81", ok=False)
    def keys(s, codes): vb("controlvm", s.name, "keyboardputscancode", *codes)
    def close(s):
        if s.s: s.s.close()
        if s.made:
            vb("controlvm", s.name, "poweroff", ok=False)
            for _ in range(20):
                if s.state() in ("poweroff", "aborted"): break
                time.sleep(.3)
            for _ in range(20):   # when opened with a window, it cannot be unregistered until the window has closed
                time.sleep(.5); vb("unregistervm", s.name, "--delete", ok=False)
                if s.name not in vb("list", "vms"): break
        vb("closemedium", "disk", s.dir / "k.vdi", ok=False)
        shutil.rmtree(s.dir, ignore_errors=True)
# e c h o space o k Enter (press and release)
ECHO = [f"{c + d:02x}" for c in (0x12, 0x2e, 0x23, 0x18, 0x39, 0x18, 0x25, 0x1c) for d in (0, 0x80)]
def go(gpu):
    o = []; v = None
    try:
        v = Box(gpu); v.boot(40); o.append(f"start {v.boot_time:.1f} s")
        o.append(v.run("cat /dev/display; free | tail -n 1")); o.append(v.run("sleep 1; date; time sleep 2 2>&1; time sha256sum /bin/kbox 2>&1").replace("\n", " | "))
        o.append(v.run("busybox uname -a; /windows/hello.exe", 30)[-200:]); v.shot(R / f"build/vb-{gpu}.png")
        v.keys(ECHO)
        try: v.until(r"\nok\r", 5); o.append("keys OK")
        except TimeoutError: o.append("keys NG")
        o.append("resolution: " + v.run("display 1024x768; cat /dev/display").replace("\n", " | ")); v.shot(R / f"build/vb2-{gpu}.png")
        v.run("clear; echo TOP; seq 1 5; ls -l /"); L = []
        for w, h in ((1000, 700), (640, 400), (1920, 1080), (4000, 3000), (1283, 777)):   # the same notice as when the window is resized
            vb("controlvm", v.name, "setvideomodehint", w, h, 32); time.sleep(1); L.append(v.run("cat /dev/display").split(" ", 1)[1].replace(" chars", "") + "/stty " + v.run("busybox stty size"))
        o.append("follows: " + " | ".join(L)); v.shot(R / f"build/vb3-{gpu}.png"); o.append(v.run("free | tail -n 1; cat /tmp/w 2>/dev/null"))
        v.run("echo keep > /home/vb; sync"); v.send("poweroff\n"); t = time.time()
        while time.time() - t < 10 and v.state() not in ("poweroff", "aborted"): time.sleep(.5)
        o.append("after power off: " + v.state())
        if v.state() != "poweroff": vb("controlvm", v.name, "poweroff"); time.sleep(2)
        v.s.close(); time.sleep(1); v.start(); v.boot(40); o.append("saved: " + v.run("cat /home/vb"))
    except Exception as e:
        o.append("NG " + str(e)[-900:])
        try: v and v.shot(R / f"build/vb-{gpu}.png")
        except Exception: pass
    finally:
        if v: v.close()
    return f"== {gpu}\n   " + "\n   ".join(o)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(3) as ex: print("\n".join(ex.map(go, sys.argv[1:] or ["vboxvga", "vmsvga", "vboxsvga"])))
