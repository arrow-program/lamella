"""Reads and checks the contents of a Lamella disk on a PC (the format is in kernel/disk.c).
  python tools/lamfs.py DISK.img              list
  python tools/lamfs.py DISK.img get FOLDER   take the files out"""
import struct, sys, pathlib
SUP, M = 64, (1 << 64) - 1
class Bad(Exception): pass
def sum64(b, s):
    b += b"\0" * (-len(b) % 8)
    for w in struct.unpack(f"<{len(b) // 8}Q", b): s = (s ^ w) * 0x9e3779b97f4a7c15 & M; s ^= s >> 29
    return s
def sup(b):
    if b[:7] != b"LAMFS1\0" or struct.unpack_from("<Q", b, 4088)[0] != sum64(b[:4088], 1): return None
    k = dict(zip("ver start total osecs gen ogen mlen msum ra rn nmx sys".split(), struct.unpack_from("<4I4Q4I", b, 8))); k["mx"] = [struct.unpack_from("<II", b, 72 + i * 8) for i in range(k["nmx"])]; return k
def tree(rd, s, data=True):
    """Reads with rd(lba, count). Returns path -> (kind, mode, contents). GONE is ('gone',). Raises Bad if something is wrong"""
    B = lambda b, n: rd(s["start"] + b * 8, n * 8); used = {}
    def take(b, n, who):
        if not b or b + n > s["total"]: raise Bad(f"out of range {b}+{n} {who}")
        for x in range(b, b + n):
            if x in used: raise Bad(f"block {x} is used by {used[x]} and {who} at once")
            if s["ra"] <= x < s["ra"] + s["rn"]: raise Bad(f"uses the place that was kept back {x}")
            used[x] = who
    for b, n in s["mx"]: take(b, n, "index")
    m = b"".join(B(b, n) for b, n in s["mx"])[:s["mlen"]]; c = 1 and 0
    for o in range(0, len(m), 65536): c = sum64(m[o:o + 65536], c)
    if len(m) != s["mlen"] or c != s["msum"]: raise Bad("the checksum of the index is wrong")
    out, path, o, ids = {}, [], 0, {}
    while o < len(m):
        t, nl, mode, nx, size, mt, i, _ = struct.unpack_from("<BBHIQQII", m, o); o += 32; nm = m[o:o + nl].decode("utf8", "surrogateescape"); o += nl; p = "/" + "/".join(path + [nm])
        if t == 0: path.pop(); continue
        if t in (1, 2): out[p] = ("dir" if t == 1 else "in", mode, None); path.append(nm)
        elif t == 3:
            d = bytearray(size) if data else None; last = 0
            for k in range(nx):
                at, b, n = struct.unpack_from("<III", m, o); o += 12; take(b, n, p)
                if at < last or at + n > (size + 4095) // 4096: raise Bad(f"wrong order {p}")
                last = at + n
                if data: x = B(b, n); d[at * 4096:at * 4096 + len(x)] = x
            if data: d = bytes(d[:size])
            out[p] = ("file", mode, d)
            if i: ids[i] = p
        elif t == 4: out[p] = ("link", mode, m[o:o + size].decode("utf8", "surrogateescape")); o += size
        elif t == 5: out[p] = ("fifo", mode, None)
        elif t == 6: out[p] = out[ids[i]]
        elif t == 7: out.setdefault(p, ("gone",)) if p not in out else None
        elif t == 8: out[p] = ("attr", mode, None)
        else: raise Bad(f"unknown record {t}")
    if path: raise Bad("a folder is not closed")
    return out, used
def newest(rd):
    """Chooses the generation to use in the same way as the kernel"""
    c = [x for x in (sup(rd(SUP, 8)), sup(rd(SUP + 8, 8))) if x]; c.sort(key=lambda x: -x["gen"]); err = None
    for s in c:
        try: tree(rd, s, False); return s
        except Bad as e: err = e
    raise Bad(f"no usable generation: {err}")
if __name__ == "__main__":
    f = open(sys.argv[1], "rb"); rd = lambda a, n: (f.seek(a * 512), f.read(n * 512))[1]; s = newest(rd); t, u = tree(rd, s); print({k: v for k, v in s.items() if k != "mx"}, f"in use: {len(u)} blocks")
    for p, v in t.items():
        print(f"{v[0]:5} {v[1]:06o} {len(v[2]) if v[0] == 'file' else 0:9} {p}" if len(v) > 1 else f"gone  {p}")
        if sys.argv[2:3] == ["get"]:
            q = pathlib.Path(sys.argv[3]) / p[1:].replace(":", "_")
            if v[0] in ("dir", "in"): q.mkdir(parents=True, exist_ok=True)
            elif v[0] == "file": q.parent.mkdir(parents=True, exist_ok=True); q.write_bytes(v[2])
