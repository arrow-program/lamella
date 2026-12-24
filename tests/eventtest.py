"""Runs inside the guest (python3 of Debian): epoll / eventfd / timerfd / memfd / close_range / device numbers"""
import asyncio, ctypes, errno, mmap, os, select, socket, sys, threading, time
bad = 0
def ok(n, g, i=""):
    global bad; bad += not g; print("ok  " if g else "NG  ", n, i)
def err(f, *a):
    try: f(*a); return 0
    except OSError as e: return e.errno
IN, OUT, ET, HUP, ONE = select.EPOLLIN, select.EPOLLOUT, select.EPOLLET, select.EPOLLHUP, select.EPOLLONESHOT
a, b = socket.socketpair(); e = select.epoll(); e.register(a, IN); ok("nothing", e.poll(0) == []); b.send(b"x"); ok("arrived", e.poll(1) == [(a.fileno(), IN)] and e.poll(0) == [(a.fileno(), IN)]); ok("added twice", err(e.register, a, IN) == errno.EEXIST); e.modify(a, IN | OUT); ok("writable", e.poll(0) == [(a.fileno(), IN | OUT)]); a.recv(1); e.modify(a, OUT | ET); ok("ET only once", e.poll(0) == [(a.fileno(), OUT)] and e.poll(0.05) == [])
e.modify(a, IN | ET); b.send(b"1"); r1 = e.poll(1); r2 = e.poll(0.05); b.send(b"2"); r3 = e.poll(1); ok("new data with ET", (len(r1), len(r2), len(r3)) == (1, 0, 1), (r1, r2, r3)); a.recv(9); e.modify(a, IN | ONE); b.send(b"1"); ok("ONESHOT", len(e.poll(1)) == 1 and e.poll(0.05) == []); a.recv(9)
e.modify(a, IN); n = a.fileno(); b.close(); ok("other side closed", e.poll(1)[0][1] & HUP); a.close(); ok("no longer watched after closing", e.poll(0) == []); ok("not added", err(e.unregister, 0) == errno.ENOENT); f = open("/etc/passwd"); ok("normal files are refused", err(e.register, f, IN) == errno.EPERM)
ps = [os.pipe() for _ in range(20)]; [e.register(r, IN) for r, w in ps]; [os.write(w, b"q") for r, w in ps]; seen = set()
for _ in range(10): seen |= {f for f, _x in e.poll(0, 4)}
ok("everyone gets a turn, a few at a time", len(seen) == 20, len(seen)); e2 = select.epoll(); e2.register(e, IN); ok("nested", len(e2.poll(0)) == 1); [os.read(r, 1) for r, w in ps]; ok("nested (none)", e2.poll(0) == [])
t = threading.Timer(.1, lambda: os.write(ps[3][1], b"z")); t0 = time.time(); t.start(); ok("arrives while waiting", e.poll(5) == [(ps[3][0], IN)] and .05 < time.time() - t0 < 1); os.read(ps[3][0], 1); t0 = time.time(); e.poll(0.05); ok("time is up", .04 < time.time() - t0 < .3)
v = os.eventfd(0, os.EFD_NONBLOCK); ok("eventfd is empty", err(os.eventfd_read, v) == errno.EAGAIN); os.eventfd_write(v, 3); os.eventfd_write(v, 4); e.register(v, IN); ok("eventfd", len(e.poll(0)) == 1 and os.eventfd_read(v) == 7 and e.poll(0) == []); v = os.eventfd(2, os.EFD_SEMAPHORE | os.EFD_NONBLOCK); ok("eventfd (one by one)", [os.eventfd_read(v), os.eventfd_read(v), err(os.eventfd_read, v)] == [1, 1, errno.EAGAIN])
T = os.timerfd_create(time.CLOCK_MONOTONIC, flags=os.TFD_NONBLOCK); e.register(T, IN); t0 = time.time(); os.timerfd_settime(T, initial=.05, interval=.02); r = e.poll(2); d = time.time() - t0; ok("timerfd", len(r) == 1 and .045 < d < .2, f"{d * 1000:.0f}ms"); time.sleep(.1); n = int.from_bytes(os.read(T, 8), "little"); ok("timerfd repeats", 4 <= n <= 9, n); os.timerfd_settime(T, initial=0); ok("stop a timerfd", e.poll(.06) == [])
t0 = time.time(); os.timerfd_settime(T, initial=.05); ok("works with poll / select too", select.select([T], [], [], 2)[0] == [T] and .04 < time.time() - t0 < .3)
m = os.memfd_create("x"); os.write(m, b"abc" * 5000); mm = mmap.mmap(m, 15000); ok("memfd", mm[:6] == b"abcabc" and os.fstat(m).st_size == 15000); c = ctypes.CDLL(None); x = os.dup(m); y = os.dup(m); ok("close_range", c.close_range(x, y, 0) == 0 and err(os.fstat, y) == errno.EBADF and os.fstat(m)); r = os.stat("/dev/null").st_rdev; ok("device numbers", (os.major(r), os.minor(r)) == (1, 3)); ok("ttyname", os.ttyname(1) == "/dev/console" if os.isatty(1) else True)
async def main():
    async def echo(r, w): w.write(await r.readline()); await w.drain(); w.close()
    s = await asyncio.start_unix_server(echo, "/tmp/as.sock"); o = []
    async def one(i): r, w = await asyncio.open_unix_connection("/tmp/as.sock"); w.write(b"%d\n" % i); o.append(await r.read())
    await asyncio.gather(*(one(i) for i in range(20))); p = await asyncio.create_subprocess_exec("cat", stdin=-1, stdout=-1); return len(o) == 20 and (await p.communicate(b"hey"))[0] == b"hey"
t0 = time.time(); ok("asyncio", asyncio.run(asyncio.wait_for(main(), 10)), f"{time.time() - t0:.2f} s"); print("failed", bad)
