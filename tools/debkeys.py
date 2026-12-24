"""Makes rootfs/etc/apt/debian.keys, the table of keys in the system, from the keys of Debian (the .deb of debian-archive-keyring).
  python tools/debkeys.py keyring.deb keys.html
Checks that the fingerprint of each main key is on the official page (a saved copy of https://ftp-master.debian.org/keys.html), that the main key has signed the subkey,
that the subkey has signed back, and that nothing was revoked. Writes only the keys that can sign lists"""
import base64, hashlib, io, lzma, pathlib, re, struct, sys, tarfile, time
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ed25519, padding, rsa, utils
H = {8: (hashlib.sha256, hashes.SHA256()), 10: (hashlib.sha512, hashes.SHA512())}
def dearmor(t): return base64.b64decode(t.split("\n\n", 1)[1].split("-----END")[0].split("\n=")[0])
def packets(b):
    i = 0
    while i < len(b):
        h = b[i]; i += 1
        if h & 64:
            t = h & 63; l = b[i]; i += 1
            if 192 <= l < 224: l = ((l - 192) << 8) + b[i] + 192; i += 1
            elif l == 255: l = struct.unpack(">I", b[i:i + 4])[0]; i += 4
        else: t = h >> 2 & 15; n = 1 << (h & 3); l = int.from_bytes(b[i:i + n], "big"); i += n
        yield t, b[i:i + l]; i += l
def ar(d):
    i = 8; o = {}
    while i < len(d): h = d[i:i + 60]; n = int(h[48:58]); o[h[:16].decode().strip().rstrip("/")] = d[i + 60:i + 60 + n]; i += 60 + n + (n & 1)
    return o
def mpi(b, i): n = (struct.unpack(">H", b[i:i + 2])[0] + 7) // 8; return b[i + 2:i + 2 + n], i + 2 + n
class Key:
    def __init__(s, body):
        assert body[0] == 4; s.body, s.made, s.algo = body, struct.unpack(">I", body[1:5])[0], body[5]; s.fp = hashlib.sha1(b"\x99" + struct.pack(">H", len(body)) + body).hexdigest().upper()
        if s.algo == 1: n, i = mpi(body, 6); e, _ = mpi(body, i); s.pub = n; s.k = rsa.RSAPublicNumbers(int.from_bytes(e, "big"), int.from_bytes(n, "big")).public_key(); assert e == b"\1\0\1"
        elif s.algo == 22: l = body[6]; assert body[7:7 + l].hex() == "2b06010401da470f01"; p, _ = mpi(body, 7 + l); assert p[0] == 0x40 and len(p) == 33; s.pub = p[1:]; s.k = ed25519.Ed25519PublicKey.from_public_bytes(s.pub)
        else: raise ValueError(f"unknown kind {s.algo}")
    def framed(s): return b"\x99" + struct.pack(">H", len(s.body)) + s.body
class Sig:
    def __init__(s, p):
        s.p, s.type, s.algo, s.hash = p, p[1], p[2], p[3]; hl = struct.unpack(">H", p[4:6])[0]; s.head = p[:6 + hl]; ul = struct.unpack(">H", p[6 + hl:8 + hl])[0]; s.h, s.u = s.subs(p[6:6 + hl]), s.subs(p[8 + hl:8 + hl + ul]); s.m = p[10 + hl + ul:]
    @staticmethod
    def subs(b):
        o = {}; i = 0
        while i < len(b):
            l = b[i]; i += 1
            if l >= 192: l = ((l - 192) << 8) + b[i] + 192; i += 1
            o[b[i] & 127] = b[i + 1:i + l]; i += l
        return o
    def good(s, key, data):
        if s.hash not in H or s.algo != key.algo: return False
        d = H[s.hash][0](data + s.head + b"\4\xff" + struct.pack(">I", len(s.head))).digest(); a, i = mpi(s.m, 0)
        try:
            if key.algo == 1: key.k.verify(a.rjust(len(key.pub), b"\0"), d, padding.PKCS1v15(), utils.Prehashed(H[s.hash][1]))
            else: b, _ = mpi(s.m, i); key.k.verify(a.rjust(32, b"\0") + b.rjust(32, b"\0"), d)
            return True
        except InvalidSignature: return False
def keys(blob):
    """Examines one bundle of keys and returns (main key, keys that can sign, expiry)"""
    prim = cur = None; subs = {}; dead = set(); exp = {}; uid = None; self_ok = None; signs = set()
    for t, p in packets(blob):
        if t == 6: prim = cur = Key(p)
        elif t == 14: cur = Key(p); subs[cur.fp] = cur; uid = None
        elif t == 13: uid = p
        elif t == 2:
            s = Sig(p); end = lambda k: k.made + struct.unpack(">I", s.h[9])[0] if 9 in s.h else 0
            if s.type in (0x10, 0x11, 0x12, 0x13) and uid is not None and s.good(prim, prim.framed() + b"\xb4" + struct.pack(">I", len(uid)) + uid):
                self_ok = uid.decode(); exp[prim.fp] = end(prim)
                if s.h.get(27, b"\0")[0] & 2: signs.add(prim.fp)
            elif s.type == 0x1f and s.good(prim, prim.framed()):
                exp.setdefault(prim.fp, end(prim))
            elif s.type == 0x20 and s.good(prim, prim.framed()): dead.add(prim.fp)
            elif s.type == 0x28 and s.good(prim, prim.framed() + cur.framed()): dead.add(cur.fp)
            elif s.type == 0x18 and s.good(prim, prim.framed() + cur.framed()) and s.h.get(27, b"\0")[0] & 2:
                back = s.h.get(32) or s.u.get(32); b = Sig(back) if back else None
                if b and b.type == 0x19 and b.good(cur, prim.framed() + cur.framed()): signs.add(cur.fp); exp[cur.fp] = end(cur)
    if not self_ok or prim.fp in dead: return prim, self_ok, []
    return prim, self_ok, [(k, min([x for x in (exp.get(k.fp, 0), exp.get(prim.fp, 0)) if x] or [0])) for k in [prim, *subs.values()] if k.fp in signs and k.fp not in dead]
if __name__ == "__main__":
    a = ar(pathlib.Path(sys.argv[1]).read_bytes()); page = re.sub(r"\s", "", re.sub(r"<[^>]+>", "", pathlib.Path(sys.argv[2]).read_text(encoding="utf8"))); L = []; seen = set()
    tf = tarfile.open(fileobj=io.BytesIO(lzma.decompress(a["data.tar.xz"])))
    for m in sorted(tf.getmembers(), key=lambda m: m.name):
        if not m.isfile() or "trusted.gpg.d" not in m.name and not m.name.endswith((".pgp", ".gpg", ".asc")) or "removed" in m.name: continue
        b = tf.extractfile(m).read(); b = dearmor(b.decode()) if b[:5] == b"-----" else b
        cut = [i for i, (t, p) in enumerate(packets(b)) if t == 6]
        if len(cut) != 1: continue   # look only at the single files
        prim, who, ks = keys(b)
        if prim.fp in seen: continue
        seen.add(prim.fp)
        if prim.fp not in page: print("left out, not on the official page:", m.name, prim.fp); continue
        for k, e in ks:
            if e and e < time.time(): print("left out, expired:", k.fp); continue
            L.append(f"# {who}\n{'rsa' if k.algo == 1 else 'ed25519'} {k.fp[-16:]} {e} {k.pub.hex()}"); print("install it", k.fp, "algo", k.algo, "expires", time.strftime("%Y-%m-%d", time.gmtime(e)) if e else "none", who)
    o = pathlib.Path(__file__).resolve().parent.parent / "rootfs/etc/apt/debian.keys"; o.parent.mkdir(exist_ok=True); o.write_text("# Debian archive keys. Made by tools/debkeys.py from debian-archive-keyring\n# type name expires(0=never) public-value\n" + "\n".join(L) + "\n", newline="\n"); print(len(L), "keys ->", o)
