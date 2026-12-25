"""A small tool that starts QEMU, sends commands over serial and collects the results"""
import codecs, socket, subprocess, time, re, pathlib, tempfile, shutil, os
R = pathlib.Path(__file__).resolve().parent.parent
def sparse(a, b, size=0):
    """Copies only the parts with contents. Even when grown to size (bytes), it only takes up what was written"""
    with open(b, "wb") as g:
        subprocess.run(["fsutil", "sparse", "setflag", str(b)], stdout=subprocess.DEVNULL, check=True); n = 0; z = bytes(1 << 20)
        with open(a, "rb") as f:
            while d := f.read(1 << 20):
                if d != z[:len(d)]: g.seek(n); g.write(d)
                n += len(d)
        if g.tell() < max(n, size): g.seek(max(n, size) - 1); g.write(b"\0")   # truncate would write all the zeros in between
P1 = r"lamella.{0,20}:.{0,30}# (\x1b\[K)?"
class VM:
    dec = property(lambda s: s.__dict__.setdefault("_dec", codecs.getincrementaldecoder("utf8")("replace")))   # so that multibyte text is not broken where the received data is split
    def __init__(s, img=None, mem=128, copy=True, extra=(), drive=None, grow=0):
        s.dir = pathlib.Path(tempfile.mkdtemp(prefix="lamella-")); s.img = pathlib.Path(img or R / "build/test.img")
        if copy: (sparse(s.img, s.dir / "t.img", grow << 20) if grow else shutil.copy(s.img, s.dir / "t.img")); s.img = s.dir / "t.img"   # grow: a large disk (MB)
        for again in (1, 1, 1, 0):   # another VM may take the port in between: then try with new ones
            ps = []
            for _ in range(2):
                k = socket.socket(); k.bind(("127.0.0.1", 0)); ps.append(k)
            a, b = [k.getsockname()[1] for k in ps]; [k.close() for k in ps]
            s.t0 = time.time()
            s.p = subprocess.Popen([R / "tools/qemu/qemu-system-x86_64.exe", "-m", str(mem), *(drive or ("-drive", f"file={s.img},format=raw,if=ide")), *(("-smp", os.environ["LAMELLA_SMP"]) if os.environ.get("LAMELLA_SMP") else ()), "-display", "none", "-no-reboot", "-net", "none", "-d", "cpu_reset", "-D", s.dir / "cpu.log", *extra,
                "-serial", f"tcp:127.0.0.1:{a},server=on,wait=on", "-monitor", f"tcp:127.0.0.1:{b},server=on,wait=off"], stderr=subprocess.PIPE)
            try: s.s, s.m = s.conn(a), s.conn(b); break
            except RuntimeError as e:
                if not again or "in use" not in str(e): raise
        s.out = ""
    def conn(s, port):
        for _ in range(100):
            try: return socket.create_connection(("127.0.0.1", port), 1)
            except OSError: time.sleep(.05)
        raise RuntimeError("cannot connect to QEMU: " + s.p.stderr.read().decode())
    def until(s, pat, t=20):
        end = time.time() + t; s.s.settimeout(.2); start = len(s.out)
        while time.time() < end:
            m = re.search(pat, s.out[s.pos:], re.S)
            if m: r = s.out[s.pos:s.pos + m.start()]; s.pos += m.end(); return r
            if "KERNEL PANIC" in s.out: time.sleep(.3)
            try:
                d = s.s.recv(65536)
                if not d: break
                s.out += s.dec.decode(d)
            except socket.timeout:
                if "KERNEL PANIC" in s.out: break
        raise TimeoutError(f"{pat!r} did not arrive. Last output:\n{s.out[-1800:]}")
    pos = 0
    def esc(s): s.m.sendall(b"sendkey esc\n")
    def boot(s, t=25):
        """Waits for the shell. From the CD the installer would open: Esc asks for the shell instead"""
        if getattr(s, "uefi", None): s.until("Loading version", t)   # Esc before this would open the settings of the firmware
        if getattr(s, "cd", None) or any(".iso" in str(a) for a in getattr(getattr(s, "p", None), "args", [])):
            end = time.time() + t
            while True:
                s.esc()
                try: s.until(P1, .8); break
                except TimeoutError:
                    if time.time() > end or "KERNEL PANIC" in s.out: raise
            time.sleep(.3); s.send("\x15\n"); r = s.until(P1, 5); s.boot_time = time.time() - s.t0; return r
        r = s.until(r"lamella.{0,20}:.{0,30}# (\x1b\[K)?", t); s.boot_time = time.time() - s.t0; return r
    def send(s, x): s.s.sendall(x.encode() if isinstance(x, str) else x)
    def run(s, cmd, t=15):
        s.n = getattr(s, "n", 0) + 1; s.send(f"{cmd}\necho @@{s.n}''=$?@@\n"); r = s.until(rf"@@{s.n}=(\d+)@@", t); s.until(r"# (\x1b\[K)?", 5)
        r = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", r).replace("\r\n", "\n").replace(" \r", ""); L = r.split("\n")   # " \r" marks where the shell wraps a line
        # the echo of the next line, sent early, may be mixed into the output of a running command
        L = [re.sub(rf"(echo |cho |ho |o | )?@@{s.n}''=\$\?(@@)?", "", x) if x not in cmd.split("\n") and "lamella:" not in x else x for x in L]; echo = cmd.split("\n")
        while L and echo and L[0].removeprefix("> ") == echo[0]: L.pop(0); echo.pop(0)
        return "\n".join(x for x in L if "lamella:" not in x and not (x and f"echo @@{s.n}''=$?@@".endswith(x))).strip()
    def run1(s, cmd, t=15):
        """Like run, for commands on one line: nothing is typed while the command runs, so its output stays clean"""
        s.n = getattr(s, "n", 0) + 1; s.send(f"{cmd}; echo @@{s.n}''=$?@@\n"); r = s.until(rf"@@{s.n}=(\d+)@@", t); s.until(r"# (\x1b\[K)?", 5)
        r = re.sub(r"\x1b\[[0-9;?]*[A-Za-z]", "", r).replace("\r\n", "\n").replace(" \r", ""); return r.rsplit("''=$?@@", 1)[-1].strip()
    def mon(s, c): s.m.sendall((c + "\n").encode()); time.sleep(.3)
    def shot(s, path): s.mon(f"screendump {str(path)} -f png".replace("\\", "/")); time.sleep(.5)
    def close(s):
        if s.p.poll() is None: s.p.kill()
        s.p.wait(); s.s.close(); s.m.close(); shutil.rmtree(s.dir, ignore_errors=True)
