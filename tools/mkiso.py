"""Makes an ISO that starts (used by build.py). It starts as a CD, and also when written directly to a USB stick.
  Layout: 0 = boot part for disks (32KB), 16- = directory of ISO9660, boot table, README.TXT, LAMELLA.UPD (the system), cdboot, the FAT image for UEFI"""
import struct, time
def make(mbr, s2, cdboot, esp, pkg, readme, data_secs):
    S = 2048; pad = lambda b: b + bytes(-len(b) % S); both = lambda f, v: struct.pack("<" + f, v) + struct.pack(">" + f, v); t = time.gmtime()
    files = [("README.TXT;1", readme), ("LAMELLA.UPD;1", pkg)]; first = 23; at = []; n = first
    for _, d in files: at.append(n); n += (len(d) + S - 1) // S
    ep = n + 1; ei = esp(ep * 4); total = ep + len(ei) // S + 150        # margin at the end (for drives that read too far)
    def rec(name, lba, size, d=False): nm = name if isinstance(name, bytes) else name.encode(); l = 33 + len(nm) + (len(nm) + 1) % 2; return struct.pack("<BB", l, 0) + both("I", lba) + both("I", size) + bytes((t.tm_year - 1900, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, 0)) + bytes((2 if d else 0, 0, 0)) + both("H", 1) + bytes([len(nm)]) + nm + bytes((len(nm) + 1) % 2)
    root = 19; pt = struct.pack("<BBIHBB", 1, 0, root, 1, 0, 0); stamp = time.strftime("%Y%m%d%H%M%S00", t).encode() + b"\0"; none = b"0" * 16 + b"\0"
    pvd = b"\1CD001\1\0" + b" " * 32 + b"LAMELLA".ljust(32) + bytes(8) + both("I", total) + bytes(32) + both("H", 1) + both("H", 1) + both("H", S) + both("I", len(pt)) + struct.pack("<II", 20, 0) + struct.pack(">II", 21, 0) + rec(b"\0", root, S, True) + b" " * 128 * 4 + b" " * 37 * 3 + stamp + stamp + none + stamp + b"\1\0"
    brv = b"\0CD001\1" + b"EL TORITO SPECIFICATION".ljust(32, b"\0") + bytes(32) + struct.pack("<I", 22)
    v = bytearray(struct.pack("<BBH24sHBB", 1, 0, 0, b"LAMELLA", 0, 0x55, 0xaa)); struct.pack_into("<H", v, 28, -sum(struct.unpack("<16H", v)) & 0xffff)
    cd = n; cat = v + struct.pack("<BBHBBHI20x", 0x88, 0, 0, 0, 0, 4, cd) + struct.pack("<BBH28x", 0x91, 0xef, 1) + struct.pack("<BBHBBHI", 0x88, 0, 0, 0, 0, len(ei) // 512, ep)   # for BIOS, and for UEFI
    out = bytearray(total * S); put = lambda l, d: out.__setitem__(slice(l * S, l * S + len(d)), d)
    a = at[1] * 4; b = bytearray(s2); struct.pack_into("<7I", b, 4, a, a, 0, 0, 0, 0, 0); m = mbr(total * 4, ep * 4, len(ei) // 512)
    put(0, m + b); put(16, pvd); put(17, brv); put(18, b"\xffCD001\1"); put(root, rec(b"\0", root, S, True) + rec(b"\1", root, S, True) + b"".join(rec(k, l, len(d)) for (k, d), l in sorted(zip(files, at))))
    put(20, pt); put(21, struct.pack(">BBIHBB", 1, 0, root, 1, 0, 0)); put(22, cat); put(cd, cdboot); put(ep, ei)
    for (_, d), l in zip(files, at): put(l, d)
    return bytes(out)
