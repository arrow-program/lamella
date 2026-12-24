"""Signatures of update files (Ed25519). Keep the secret key outside this repository and never give it to anyone
  python tools/sign.py keygen KEYFILE               make a key and show the public key (goes into key in rootfs/etc/update.conf)
  python tools/sign.py sign   KEYFILE lamella.upd   write the signature into the file
  python tools/sign.py verify PUBLICKEY lamella.upd"""
import hashlib, os, pathlib, sys
P = 2**255 - 19; L = 2**252 + 27742317777372353535851937790883648493; D = -121665 * pow(121666, -1, P) % P; H = lambda b: int.from_bytes(hashlib.sha512(b).digest(), "little"); PRE = b"Lamella update\0"
def add(p, q): (a, b, c, d), (e, f, g, h) = p, q; A = (b - a) * (f - e); B = (b + a) * (f + e); C = 2 * d * h * D; Z = 2 * c * g; E, F, G, I = B - A, Z - C, Z + C, B + A; return E * F % P, G * I % P, F * G % P, E * I % P
def mul(k, p):
    r = (0, 1, 1, 0)
    while k:
        if k & 1: r = add(r, p)
        p = add(p, p); k >>= 1
    return r
def base(): y = 4 * pow(5, -1, P) % P; u = (y * y - 1) * pow(D * y * y + 1, -1, P) % P; x = pow(u, (P + 3) // 8, P); x = x if x * x % P == u else x * pow(2, (P - 1) // 4, P) % P; x = x if x % 2 == 0 else P - x; return x, y, 1, x * y % P
B = base()
def enc(p): z = pow(p[2], -1, P); return (p[1] * z % P | (p[0] * z % P & 1) << 255).to_bytes(32, "little")
def halves(seed): h = hashlib.sha512(seed).digest(); a = int.from_bytes(h[:32], "little") & ((1 << 254) - 8) | 1 << 254; return a, h[32:]
def public(seed): return enc(mul(halves(seed)[0], B))
def sign(seed, m): a, pre = halves(seed); pk = enc(mul(a, B)); r = H(pre + m) % L; R = enc(mul(r, B)); return R + ((r + H(R + pk + m) % L * a) % L).to_bytes(32, "little")
def digest(d):
    """Checks that the hash in the header matches the contents and returns the message to sign"""
    assert d[:8] == b"LAMUPD1\0", "not an update file"; h = bytearray(d[:512]); h[32:64] = bytes(32); h[336:400] = bytes(64); s = hashlib.sha256(bytes(h) + d[512:]).digest(); assert s == d[32:64], "the file is damaged"; h[32:64] = s; return PRE + hashlib.sha256(bytes(h)).digest()   # the version number and the description can be checked with just the first 512 bytes
def sign_file(seed, f): d = bytearray(f.read_bytes()); d[336:400] = sign(seed, digest(bytes(d))); f.write_bytes(d)
if __name__ == "__main__":
    A = sys.argv[1:]
    if A[:1] == ["keygen"] and len(A) == 2:
        f = pathlib.Path(A[1]); f.parent.mkdir(parents=True, exist_ok=True); seed = os.urandom(32)
        with open(f, "x") as o: o.write(seed.hex() + "\n")   # never overwrite an existing one
        print("public key:", public(seed).hex())
    elif A[:1] == ["sign"] and len(A) == 3: seed = bytes.fromhex(pathlib.Path(A[1]).read_text().strip()); sign_file(seed, pathlib.Path(A[2])); print("Signed. Public key:", public(seed).hex())
    elif A[:1] == ["verify"] and len(A) == 3:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey as K; d = pathlib.Path(A[2]).read_bytes(); K.from_public_bytes(bytes.fromhex(A[1])).verify(d[336:400], digest(d)); print("the signature is right")
    else: sys.exit(__doc__)
