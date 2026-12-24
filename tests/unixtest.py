"""Runs inside the guest (python3 of Debian): checks connections inside the machine and passing open files"""
import array, errno, os, select, socket, struct, sys, threading, time
bad = 0
def ok(n, g, i=""):
    global bad; bad += not g; print("ok  " if g else "NG  ", n, i)
def err(f, *a):
    try: f(*a); return 0
    except OSError as e: return e.errno
S, D, Q = socket.SOCK_STREAM, socket.SOCK_DGRAM, socket.SOCK_SEQPACKET; U = socket.AF_UNIX; P = "/tmp/u.sock"
import ctypes; ok("socketpair returns 0", ctypes.CDLL(None).socketpair(1, 1, 0, (ctypes.c_int * 2)()) == 0); a, b = socket.socketpair(); a.sendall(b"hello"); ok("two connected ends", b.recv(3) == b"hel" and b.recv(10, socket.MSG_PEEK) == b"lo" and b.recv(10) == b"lo"); b.setblocking(False); ok("reading without waiting", err(b.recv, 1) == errno.EAGAIN)
ok("poll", select.select([b], [b], [], 0)[:2] == ([], [b])); a.send(b"x"); ok("poll (arrived)", select.select([b], [], [], 1)[0] == [b]); b.recv(1); a.shutdown(socket.SHUT_WR); ok("close only one direction", b.recv(1) == b"" and b.send(b"y") == 1 and a.recv(5) == b"y" and err(a.send, b"z") == errno.EPIPE); b.close(); ok("other side closed", a.recv(1) == b"" and err(a.send, b"z") == errno.EPIPE); a.close()
a, b = socket.socketpair(); a.setblocking(False); n = 0
try:
    while 1: n += a.send(b"q" * 5000)
except BlockingIOError: pass
ok("refused when full", 16000 < n < 1 << 20 and len(b.recv(1 << 20)) == n, n); a.close(); b.close()
s = socket.socket(U, S); ok("no such name", err(s.connect, P) == errno.ENOENT); s.bind(P); c = socket.socket(U, S); ok("nobody is waiting", err(c.connect, P) == errno.ECONNREFUSED); s.listen(2); ok("same name", err(socket.socket(U, S).bind, P) == errno.EADDRINUSE); ok("looks like a file", os.stat(P).st_mode >> 12 == 12 and err(open, P) == errno.ENXIO)
big = os.urandom(3_000_000)
def srv():
    for _ in range(3):
        k, _a = s.accept()
        with k: k.sendall(big)
t = threading.Thread(target=srv); t.start()
def get():
    c = socket.socket(U, S); c.connect(P); o = b""
    while d := c.recv(65536): o += d
    return o == big
t0 = time.time(); ok("3MB three times", all(get() for _ in range(3)), f"{time.time() - t0:.1f} s"); t.join(); c = socket.socket(U, S); c.connect(P); k, _ = s.accept(); ok("pid of the other side", struct.unpack("3i", c.getsockopt(socket.SOL_SOCKET, 17, 12)) == (os.getpid(), 0, 0)); ok("name", c.getpeername() == P and s.getsockname() == P)
r, w = os.pipe(); c.sendmsg([b"a"], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [w, r]))]); c.send(b"bcd"); m, cm, fl, _ = k.recvmsg(100, 100); f = array.array("i", cm[0][2]); ok("pass a file", m == b"abcd"[:len(m)] and len(f) == 2 and os.write(f[0], b"hi") == 2 and os.read(r, 5) == b"hi", (m, list(f))); k.setblocking(False); rest = m + (k.recv(9) if len(m) < 4 else b""); ok("reading goes on", rest == b"abcd")
c.sendmsg([b"z"], [(socket.SOL_SOCKET, socket.SCM_RIGHTS, array.array("i", [w]))]); before = len(os.listdir("/proc/self/fd")) if os.path.isdir("/proc/self/fd") else 0; m, cm, fl, _ = k.recvmsg(10); ok("no room to receive it", m == b"z" and not cm and fl & socket.MSG_CTRUNC); s.close(); os.unlink(P); ok("name was deleted", err(socket.socket(U, S).connect, P) == errno.ENOENT)
for t, n in ((D, "dgram"), (Q, "seqpacket")):
    a, b = socket.socketpair(U, t); a.send(b"one"); a.send(b"two22"); ok(f"{n} boundaries", b.recv(2) == b"on" and b.recv(99) == b"two22"); ok(f"{n} too large", err(a.send, b"x" * 40000) == errno.EMSGSIZE); a.close(); b.close()
d = socket.socket(U, D); d.bind(P); e = socket.socket(U, D); e.sendto(b"log", P); ok("dgram to a name", d.recv(9) == b"log"); d.close(); ok("dgram with nobody there", err(e.sendto, b"x", P) == errno.ECONNREFUSED); os.unlink(P)
s = socket.socket(U, S); s.bind(b"\0abs"); s.listen(); c = socket.socket(U, S); c.connect(b"\0abs"); ok("invisible name", s.accept()[0].send(b"1") == 1 and c.recv(2) == b"1"); s.close(); ok("the name goes away on close", err(socket.socket(U, S).connect, b"\0abs") == errno.ECONNREFUSED)
s = socket.socket(U, S); s.bind(b"\0q"); s.listen(1); cs = [socket.socket(U, S) for _ in range(3)]; [x.setblocking(False) for x in cs]; r = [err(x.connect, b"\0q") for x in cs]; ok("the queue is full", r[0] == 0 and r[-1] == errno.EAGAIN, r); s.close(); ok("closed without accepting", cs[0].recv(1) == b"")
with open("/dev/fd/1", "w") as f: f.write("")
import multiprocessing as mp
if __name__ == "__main__":
    ctx = mp.get_context("fork"); q = ctx.Pipe(); p = ctx.Process(target=lambda c: c.send([1, 2, 3]), args=(q[1],)); p.start(); ok("multiprocessing", q[0].recv() == [1, 2, 3]); p.join()
    print("failed", bad)
