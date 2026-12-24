"""Lamella のディスクの中身を PC で読む・調べる (形は kernel/disk.c)。
  python tools/lamfs.py ディスク.img              一覧
  python tools/lamfs.py ディスク.img get 保存先    ファイルを取り出す"""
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
    """rd(lba, 数) で読む。戻り値: パス -> (種類, 許可, 中身)。GONE は ('gone',)。おかしければ Bad"""
    B = lambda b, n: rd(s["start"] + b * 8, n * 8); used = {}
    def take(b, n, who):
        if not b or b + n > s["total"]: raise Bad(f"範囲外 {b}+{n} {who}")
        for x in range(b, b + n):
            if x in used: raise Bad(f"ブロック {x} を {used[x]} と {who} が使っている")
            if s["ra"] <= x < s["ra"] + s["rn"]: raise Bad(f"取っておいた所を使っている {x}")
            used[x] = who
    for b, n in s["mx"]: take(b, n, "目次")
    m = b"".join(B(b, n) for b, n in s["mx"])[:s["mlen"]]; c = 1 and 0
    for o in range(0, len(m), 65536): c = sum64(m[o:o + 65536], c)
    if len(m) != s["mlen"] or c != s["msum"]: raise Bad("目次の検査値が違う")
    out, path, o, ids = {}, [], 0, {}
    while o < len(m):
        t, nl, mode, nx, size, mt, i, _ = struct.unpack_from("<BBHIQQII", m, o); o += 32; nm = m[o:o + nl].decode("utf8", "surrogateescape"); o += nl; p = "/" + "/".join(path + [nm])
        if t == 0: path.pop(); continue
        if t in (1, 2): out[p] = ("dir" if t == 1 else "in", mode, None); path.append(nm)
        elif t == 3:
            d = bytearray(size) if data else None; last = 0
            for k in range(nx):
                at, b, n = struct.unpack_from("<III", m, o); o += 12; take(b, n, p)
                if at < last or at + n > (size + 4095) // 4096: raise Bad(f"並びがおかしい {p}")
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
        else: raise Bad(f"知らない記録 {t}")
    if path: raise Bad("フォルダーが閉じていない")
    return out, used
def newest(rd):
    """カーネルと同じ決め方で、使う世代を選ぶ"""
    c = [x for x in (sup(rd(SUP, 8)), sup(rd(SUP + 8, 8))) if x]; c.sort(key=lambda x: -x["gen"]); err = None
    for s in c:
        try: tree(rd, s, False); return s
        except Bad as e: err = e
    raise Bad(f"使える世代がない: {err}")
if __name__ == "__main__":
    f = open(sys.argv[1], "rb"); rd = lambda a, n: (f.seek(a * 512), f.read(n * 512))[1]; s = newest(rd); t, u = tree(rd, s); print({k: v for k, v in s.items() if k != "mx"}, f"使用中 {len(u)} ブロック")
    for p, v in t.items():
        print(f"{v[0]:5} {v[1]:06o} {len(v[2]) if v[0] == 'file' else 0:9} {p}" if len(v) > 1 else f"gone  {p}")
        if sys.argv[2:3] == ["get"]:
            q = pathlib.Path(sys.argv[3]) / p[1:].replace(":", "_")
            if v[0] in ("dir", "in"): q.mkdir(parents=True, exist_ok=True)
            elif v[0] == "file": q.parent.mkdir(parents=True, exist_ok=True); q.write_bytes(v[2])
