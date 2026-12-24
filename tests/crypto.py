"""Checks the cryptography (user/crypto.c) against official examples and another implementation (cryptography for Python)"""
import ctypes, hashlib, hmac, os, pathlib, random, subprocess, sys
R = pathlib.Path(__file__).resolve().parent.parent; sys.path.insert(0, str(R / "tools")); import sign
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
BIN = pathlib.Path(os.environ.get("MINGW", "C:/msys64/mingw64/bin")); os.environ["PATH"] = f"{BIN}{os.pathsep}{os.environ['PATH']}"
subprocess.run(["gcc", "-std=gnu11", "-O2", "-fno-builtin", "-fno-strict-aliasing", "-shared", "-o", R / "build/crypto.dll", R / "user/crypto.c", R / "user/sha.c"], check=True); C = ctypes.CDLL(str(R / "build/crypto.dll")); Z = ctypes.c_ulonglong; r = random.Random(7); n = lambda b: Z(len(b)); bad = 0
def ok(name, g):
    global bad; bad += not g; print("ok   " if g else "NG   ", name)
def buf(k): return ctypes.create_string_buffer(k)
def x(k, u): o = buf(32); C.x25519(o, k, u); return o.raw
def s512(a, b, c): o = buf(64); C.sha512(a, n(a), b, n(b), c, n(c), o); return o.raw
def ver(sig, m, pk): return C.ed25519_ok(sig, m, n(m), pk)
h = bytes.fromhex
ok("SHA-512 (lengths 0-400)", all(s512(d[:i // 3], d[i // 3:i // 2], d[i // 2:]) == hashlib.sha512(d).digest() for i in range(400) for d in [r.randbytes(i)]))
def hm(k, a, b): o = buf(32); C.hmac(k, n(k), a, n(a), b, n(b), o); return o.raw
ok("HMAC-SHA256", all(hm(k, a, b) == hmac.new(k, a + b, "sha256").digest() for _ in range(200) for k, a, b in [[r.randbytes(r.randrange(100)) for _ in "abc"]]))
ok("X25519 official examples", x(h("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4"), h("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c")) == h("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"))
k = u = bytes([9]) + bytes(31)
for _ in range(1000): k, u = x(k, u), k
ok("X25519 official example of 1000 rounds", k == h("684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51"))
def xref(a, b):
    try: return X25519PrivateKey.from_private_bytes(a).exchange(X25519PublicKey.from_public_bytes(b))
    except ValueError: return bytes(32)
edge = [i.to_bytes(32, "little") for i in (0, 1, 2, sign.P - 1, sign.P, sign.P + 1, 2**255 - 1, 2**256 - 1)]; ok("X25519 300 random and edge values", all(x(a, b) == xref(a, b) for b in edge + [r.randbytes(32) for _ in range(300)] for a in [r.randbytes(32)]))
def seal(k, v, a, p): b = ctypes.create_string_buffer(p + bytes(16), len(p) + 16); C.aead_seal(k, v, a, n(a), b, n(p)); return b.raw
def opn(k, v, a, c): b = ctypes.create_string_buffer(c, len(c)); return None if C.aead_open(k, v, a, n(a), b, n(c)) else b.raw[:-16]
g = t = True
for i in range(600):
    k, v, a, p = r.randbytes(32), r.randbytes(12), r.randbytes(r.randrange(40)), (r.randbytes if i % 3 else lambda z: b"\xff" * z)(r.randrange(700)); c = ChaCha20Poly1305(k).encrypt(v, p, a); g &= seal(k, v, a, p) == c and opn(k, v, a, c) == p; e = bytearray(c); e[r.randrange(len(e))] ^= 1 << r.randrange(8); t &= opn(k, v, a, bytes(e)) is None
ok("ChaCha20-Poly1305 600 random cases", g); ok("refused if a single bit changes", t)
pk, sg = h("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a"), h("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"); ok("Ed25519 official examples", ver(sg, b"", pk))
a = b = c = d = e = True
for i in range(150):
    s, m = r.randbytes(32), r.randbytes(r.randrange(100)); K = Ed25519PrivateKey.from_private_bytes(s); pk = K.public_key().public_bytes_raw(); q = K.sign(m); a &= bool(ver(q, m, pk)); b &= sign.public(s) == pk and sign.sign(s, m) == q
    w = bytearray(q); w[r.randrange(64)] ^= 1 << r.randrange(8); c &= not ver(bytes(w), m, pk); d &= not ver(q, m + b"x", pk) and not ver(q, m, sign.public(r.randbytes(32))); e &= not ver(q[:32] + (int.from_bytes(q[32:], "little") + sign.L).to_bytes(32, "little"), m, pk)
ok("Ed25519 accepts signatures made by another implementation", a); ok("signatures of tools/sign.py equal another implementation", b); ok("refuses signatures with one bit changed", c); ok("refuses another message or key", d); ok("refuses the same signature written in another way", e); ok("refuses empty signatures and bad public keys", not ver(bytes(64), b"a", pk) and all(not ver(q, m, i.to_bytes(32, "little")) for i in (2, sign.P, sign.P + 1, 2**256 - 1)))
sys.exit(bool(bad))
