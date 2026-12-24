"""Reads and writes a VDI of VirtualBox (the kind that grows as it is used) like a normal disk"""
import struct
class VDI:
    def __init__(s, path):
        s.f = open(path, "r+b"); h = s.f.read(512)
        if struct.unpack_from("<I", h, 0x40)[0] != 0xbeda107f or struct.unpack_from("<I", h, 0x4c)[0] not in (1, 2): raise ValueError("this is not the kind of VDI that grows as it is used")
        s.map, s.data = struct.unpack_from("<2I", h, 0x154); s.size, s.bs, s.extra, s.n, s.used = struct.unpack_from("<Q4I", h, 0x170); s.f.seek(s.map); s.t = list(struct.unpack(f"<{s.n}I", s.f.read(4 * s.n))); s.at = 0
    def seek(s, at): s.at = at
    def parts(s, n):
        while n: b, o = divmod(s.at, s.bs); k = min(n, s.bs - o); yield b, o, k; s.at += k; n -= k
    def pos(s, b, o): return s.data + s.t[b] * (s.bs + s.extra) + s.extra + o
    def read(s, n):
        r = b""
        for b, o, k in s.parts(min(n, s.size - s.at)):
            if s.t[b] >= 0xfffffffe: r += bytes(k)
            else: s.f.seek(s.pos(b, o)); r += s.f.read(k)
        return r
    def write(s, d):
        i = 0; assert s.at + len(d) <= s.size
        for b, o, k in s.parts(len(d)):
            c = d[i:i + k]; i += k
            if s.t[b] >= 0xfffffffe:
                if not any(c): continue
                s.t[b] = s.used; s.used += 1; s.f.seek(s.data + s.t[b] * (s.bs + s.extra)); s.f.write(bytes(s.bs + s.extra)); s.f.seek(s.map + 4 * b); s.f.write(struct.pack("<I", s.t[b])); s.f.seek(0x184); s.f.write(struct.pack("<I", s.used))
            s.f.seek(s.pos(b, o)); s.f.write(c)
    def __enter__(s): return s
    def __exit__(s, *a): s.f.close()
