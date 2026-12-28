"""The clipboard shared with VirtualBox, both ways. It uses the real clipboard of this PC for about a minute and opens a window, so it only runs with --use-my-clipboard. A text in it is put back at the end. With anything else in it (a picture, files) it refuses, unless --lose-what-is-in-it is given too"""
import subprocess, sys, time
import win32clipboard as c
from vbox import Box, VB, vb
def op(f):
    for _ in range(60):
        try: c.OpenClipboard(); break
        except Exception: time.sleep(.05)
    else: raise RuntimeError("the clipboard stays closed")
    try: return f()
    finally: c.CloseClipboard()
get = lambda: op(lambda: c.GetClipboardData(13) if c.IsClipboardFormatAvailable(13) else None)
put = lambda s: op(lambda: (c.EmptyClipboard(), c.SetClipboardText(s, 13)))
class CBox(Box):   # with a window: without one, VirtualBox shares nothing
    def start(s):
        import socket; s.t0 = time.time(); s.pos = len(s.out); s.h = subprocess.Popen([str(VB.with_name("VirtualBoxVM.exe")), "--startvm", s.name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        for _ in range(60):
            try: s.s = socket.create_connection(("127.0.0.1", s.port), 1); return
            except OSError: time.sleep(.25)
        raise RuntimeError("VirtualBox does not start")
bad = 0
def ok(n, g, i=""): global bad; bad += not g; print("ok  " if g else "NG  ", n, i if not g else "", flush=True)
def main():
    if "--use-my-clipboard" not in sys.argv: print(__doc__); return 1
    def kinds():
        o = []; k = 0
        while k := c.EnumClipboardFormats(k): o.append(k)
        return o
    old = get(); v = None
    if old is None and op(kinds) and "--lose-what-is-in-it" not in sys.argv: print("there is something else than text in the clipboard. Not started"); return 1
    try:
        v = CBox("vmsvga", extra=("--clipboard-mode", "bidirectional")); v.boot(40); print(f"start {v.boot_time:.1f} s"); time.sleep(1)
        put("テストABC\r\n二行目😀"); time.sleep(.7); r = v.run("clip -o; echo; echo rc=$?", 10); ok("from the host", "テストABC" in r and "二行目😀" in r and "rc=0" in r, repr(r))
        v.run("printf 'こんにちは\\nfrom Lamella 😀' | clip"); time.sleep(.7); g = get(); ok("to the host", g == "こんにちは\r\nfrom Lamella 😀", len(g or ""))
        s = "あいう\r\n" * 40000; put(s); time.sleep(.7); r = v.run("clip -o | sha256sum", 20); import hashlib; ok("a long text from the host", hashlib.sha256(s.replace("\r", "").encode()).hexdigest() in r, r)
        v.run("seq 1 100000 | clip"); time.sleep(.7); g = get() or ""; ok("a long text to the host", g.split() == [str(i) for i in range(1, 100001)], len(g))
        put("again"); time.sleep(.7); r = v.run("clip -o; echo; clip here; clip -o; echo", 10); ok("the newest one wins", r.split() == ["again", "here"], repr(r))
        op(c.EmptyClipboard); time.sleep(.5); r = v.run("clip -o | wc -c; free | tail -n 1", 10); ok("nothing to paste", r.split()[0] in ("0", "4"), r)
    except Exception as e: ok("stopped halfway", False, repr(e)[-600:])
    finally:
        try:
            if v: v.close()
        finally: put(old) if old is not None else op(c.EmptyClipboard)
    print("NG:", bad); return bad
if __name__ == "__main__": sys.exit(bool(main()))
