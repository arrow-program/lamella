"""Checks the parts of apt (user/unpack.c, user/pgp.c) against other implementations in Python. Damaged or changed input must always be refused"""
import base64, ctypes, gzip, hashlib, io, lzma, os, pathlib, random, struct, subprocess, sys, tarfile, time, zlib
R = pathlib.Path(__file__).resolve().parent.parent; B = R / "build"; sys.path.insert(0, str(R / "tools"))
BIN = pathlib.Path(os.environ.get("MINGW", "C:/msys64/mingw64/bin")); os.environ["PATH"] = f"{BIN}{os.pathsep}{os.environ['PATH']}"
subprocess.run(["gcc", "-std=gnu11", "-O2", "-fno-builtin", "-fno-strict-aliasing", "-Wall", "-Wno-misleading-indentation", "-shared", "-Wl,--export-all-symbols", "-o", B / "aptparts.dll", R / "user/unpack.c", R / "user/pgp.c", R / "user/crypto.c", R / "user/sha.c"], check=True)
C = ctypes.CDLL(str(B / "aptparts.dll")); Z = ctypes.c_ulonglong; V = ctypes.c_void_p; bad = 0; r = random.Random(5)
def ok(n, g, i=""):
    global bad; bad += not g; print("ok   " if g else "NG   ", n, i, flush=True)
GET = ctypes.CFUNCTYPE(ctypes.c_longlong, V, V, Z, Z); SINK = ctypes.CFUNCTYPE(ctypes.c_int, V, V, Z); C.unpack.restype = ctypes.c_char_p
class Src(ctypes.Structure): _fields_ = [("get", GET), ("ctx", V), ("at", Z), ("end", Z), ("p", ctypes.c_uint), ("n", ctypes.c_uint), ("b", ctypes.c_ubyte * 65536)]
def src(d, step=65536):
    def get(c, b, n, at): k = d[at:at + min(n, step)]; ctypes.memmove(b, k, len(k)); return len(k)
    s = Src(GET(get), None, 0, len(d), 0, 0); s.keep = d; return s
def un(d, step=65536):
    o = []; s = src(d, step); f = SINK(lambda c, p, n: o.append(ctypes.string_at(p, n)) or 0); e = C.unpack(ctypes.byref(s), f, None); return b"".join(o), e
def text(n): w = [bytes(r.choices(b"abcdefghij \n", k=r.randrange(2, 12))) for _ in range(200)]; return b"".join(r.choices(w, k=n // 6))[:n]
data = [b"", b"a", bytes(300000), r.randbytes(200000), text(400000), text(70000) + r.randbytes(70000) + text(300000), bytes(range(256)) * 900]
ok("gzip", all(un(gzip.compress(d, l)) == (d, None) for d in data for l in (0, 1, 6, 9))); z = zlib.compressobj(9, zlib.DEFLATED, 31, 9, zlib.Z_FIXED); d = z.compress(data[4]) + z.flush(); ok("gzip (fixed codes)", un(d) == (data[4], None))
xz = lambda d, **k: lzma.compress(d, filters=[dict(id=lzma.FILTER_LZMA2, **k)], check=r.choice([lzma.CHECK_NONE, lzma.CHECK_CRC32, lzma.CHECK_CRC64, lzma.CHECK_SHA256]))
ok("xz", all(un(xz(d, preset=p)) == (d, None) for d in data for p in (0, 6, 9 | lzma.PRESET_EXTREME))); ok("xz (small dictionaries and various settings)", all(un(xz(d, dict_size=s, lc=a, lp=b, pb=c), 777) == (d, None) for d in data[2:] for s, a, b, c in ((4096, 3, 0, 2), (65536, 0, 4, 0), (100000, 4, 0, 4), (1 << 20, 1, 2, 3))))
class Tent(ctypes.Structure): _fields_ = [("name", ctypes.c_char_p), ("link", ctypes.c_char_p), ("type", ctypes.c_int), ("mode", ctypes.c_uint), ("size", Z), ("mtime", ctypes.c_longlong)]
E = ctypes.CFUNCTYPE(V, V, ctypes.POINTER(Tent)); D = ctypes.CFUNCTYPE(V, V, V, Z); N = ctypes.CFUNCTYPE(V, V)
class Tar(ctypes.Structure): _fields_ = [("ctx", V), ("ent", E), ("data", D), ("end", N), ("err", ctypes.c_char_p), ("rest", ctypes.c_ubyte * 1024)]
def untar(d, step):
    o = []; ent = E(lambda c, e: o.append([e[0].name.decode("utf8", "replace"), e[0].link.decode("utf8", "replace"), chr(e[0].type), e[0].mode, e[0].size, e[0].mtime, b""]) and None); dat = D(lambda c, p, n: o[-1].__setitem__(6, o[-1][6] + ctypes.string_at(p, n))); t = Tar(None, ent, dat, N(lambda c: None))
    for i in range(0, len(d), step):
        if C.tar_sink(ctypes.byref(t), d[i:i + step], Z(len(d[i:i + step]))): break
    return o, t.err
for fmt, nm in ((tarfile.GNU_FORMAT, "GNU"), (tarfile.PAX_FORMAT, "pax"), (tarfile.USTAR_FORMAT, "ustar")):
    b = io.BytesIO(); t = tarfile.open(fileobj=b, mode="w", format=fmt); want = []
    for i in range(60):
        n = "./" + "/".join("d" * r.randrange(1, 60) for _ in range(r.randrange(1, 4 if fmt == tarfile.USTAR_FORMAT else 9)))[:98 if fmt == tarfile.USTAR_FORMAT else 400] + str(i); x = tarfile.TarInfo(n); c = b""; x.mode = r.choice([0o644, 0o755, 0o4755]); x.mtime = r.randrange(1 << 31); k = i % 4
        if k < 2: c = r.randbytes(r.choice([0, 1, 511, 512, 513, 5000])); x.size = len(c)
        else: x.type = tarfile.SYMTYPE if k == 2 else tarfile.LNKTYPE; x.linkname = "x" * (99 if fmt == tarfile.USTAR_FORMAT else r.randrange(1, 300))
        t.addfile(x, io.BytesIO(c)); want.append([n, x.linkname, "0021"[k], x.mode, len(c), x.mtime, c])
    t.close(); ok(f"tar ({nm})", all(untar(b.getvalue(), s) == (want, None) for s in (512, 1, 777, 1 << 20)) if len(b.getvalue()) < 400000 else untar(b.getvalue(), 777) == (want, None))
# damaged input: must not hang, nor read or write out of bounds (a crash ends the whole test)
t0 = time.time(); n = 0; pool = [gzip.compress(data[4][:60000]), xz(data[4][:60000], preset=6), xz(data[5][60000:160000], preset=0), b.getvalue()]
while time.time() - t0 < 8:
    d = bytearray(r.choice(pool)); n += 1
    for _ in range(r.randrange(1, 6)): d[r.randrange(len(d)) if r.random() < .5 else r.randrange(min(80, len(d)))] = r.randrange(256)
    if r.random() < .3: del d[r.randrange(len(d)):]
    un(bytes(d)); untar(bytes(d), 4096)
ok("no crash on damaged data", True, f"{n} times")
# signatures
C.pgp_text.restype = ctypes.c_char_p; keys = (R / "rootfs/etc/apt/debian.keys").read_bytes(); now = int(time.time())
def pgp(t, k=keys, at=now): b = ctypes.create_string_buffer(t, len(t) + 1); w = ctypes.create_string_buffer(40); e = C.pgp_text(b, Z(len(t)), k, Z(at), w); return e, b.value, w.value.decode()
def clear(t): import re; s = t.split(b"\n\n", 1)[1].split(b"\n-----BEGIN PGP SIGNATURE")[0]; return s + b"\n"
from cryptography.hazmat.primitives.asymmetric import ed25519, rsa, padding; from cryptography.hazmat.primitives import hashes; import debkeys
for f in ("InRelease", "SecRelease"):
    if not (B / "deb" / f).exists(): print("--   ", f, "is missing, skipped"); continue
    t = (B / "deb" / f).read_bytes(); e, o, w = pgp(t); ok(f"real signature ({f})", e is None and o == clear(t), w); L = keys.decode().splitlines(); good = [x.split()[1] for x in L if x[0] != "#" and pgp(t, (x + "\n").encode())[0] is None]; sigs = [s for k, s in debkeys.packets(debkeys.dearmor(t[t.index(b"-----BEGIN PGP SIGNATURE"):].decode())) if k == 2]; ids = sorted({debkeys.Sig(s).h[33][1:].hex()[-16:].upper() for s in sigs}); ok("   only the key that signed is accepted", sorted(good) == [i for i in ids if i in keys.decode()] and good, good)
    i = t.index(b"SHA256:") + 40; ok("   refused if one character changes", all(pgp(t[:j] + bytes([t[j] ^ 1]) + t[j + 1:])[0] for j in (i, i + 5000, t.index(b"Suite") + 1))); ok("   refused without the key", pgp(t, b"")[0] is not None); ok("   refused if signed in the future", pgp(t, at=1600000000)[0] is not None); ok("   only the checked part is used if something is added around it", all(e or o == clear(t) for e, o, w in [pgp(t + b"extra\n"), pgp(t[:40] + b"Evil: 1\n" + t[40:]), pgp(b"evil\n" + t)]))
def make(txt, kind, made=now - 100, h=8, ty=1):   # text signed with a key made here
    if kind == "rsa": k = rsa.generate_private_key(65537, 4096); pub = k.public_key().public_numbers().n.to_bytes(512, "big"); a = 1
    else: k = ed25519.Ed25519PrivateKey.generate(); pub = k.public_key().public_bytes_raw(); a = 22
    head = bytes([4, ty, a, h, 0, 6, 5, 2]) + struct.pack(">I", made); body = b"\r\n".join(l.rstrip(b" \t") for l in txt.split(b"\n")) + head + b"\4\xff" + struct.pack(">I", len(head)); dg = hashlib.sha256(body).digest(); m = lambda v: struct.pack(">H", int.from_bytes(v, "big").bit_length()) + v.lstrip(b"\0")
    if a == 1: s = m(k.sign(dg, padding.PKCS1v15(), __import__("cryptography.hazmat.primitives.asymmetric.utils", fromlist=["x"]).Prehashed(hashes.SHA256())))
    else: s = k.sign(dg); s = m(s[:32]) + m(s[32:])
    p = head + b"\0\0" + dg[:2] + s; arm = base64.encodebytes(b"\xc2\xff" + struct.pack(">I", len(p)) + p); esc = b"\n".join(b"- " + l if l[:1] == b"-" else l for l in txt.split(b"\n"))
    return b"-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA256\n\n" + esc + b"\n-----BEGIN PGP SIGNATURE-----\n\n" + arm + b"-----END PGP SIGNATURE-----\n", f"{'rsa' if a == 1 else 'ed25519'} TEST 0 {pub.hex()}\n".encode()
if __name__ == "__main__":
    T = b"a line\n- dash\n-----BEGIN X\ntrail  \t\n\nend"; want = b"a line\n- dash\n-----BEGIN X\ntrail\n\nend\n"
    for k in ("rsa", "ed25519", "ed25519", "ed25519"): t, ky = make(T, k); e, o, w = pgp(t, ky); ok(f"own signature ({k})", e is None and o == want, w)
    t, ky = make(T, "ed25519"); t2, k2 = make(T, "ed25519"); ok("refuses the signature of another key", pgp(t, k2)[0] is not None); ok("refuses an expired key", pgp(t, ky.replace(b"TEST 0", b"TEST 1000"))[0] is not None)
    if (B / "deb/Packages.gz").exists(): d = (B / "deb/Packages.gz").read_bytes(); t0 = time.time(); ok("unpack a real list", un(d) == (gzip.decompress(d), None), f"{time.time() - t0:.2f} s")
    if (B / "deb/keyring.deb").exists():
        d = (B / "deb/keyring.deb").read_bytes(); s = src(d); full = ctypes.create_string_buffer(20); C.ar_find(ctypes.byref(s), b"data.tar", full); x = d[s.at:s.end]; ok("data.tar inside a .deb", x == debkeys.ar(d)["data.tar.xz"] and full.value == b"data.tar.xz"); want = [(m.name, m.size) for m in tarfile.open(fileobj=io.BytesIO(lzma.decompress(x)))]; o, e = untar(un(x)[0], 4096); ok("   names and sizes inside", [(a[0].rstrip("/"), a[4]) for a in o] == want and e is None, len(o))
    print("failed", bad); sys.exit(bool(bad))
