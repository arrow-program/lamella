"""Makes the contents of a USB stick (a disk image) with the update file on it. Connect it to QEMU / UTM / VirtualBox as a USB disk
  python tools/usbimg.py [build/lamella.upd] [build/usb-update.img] [fat16|fat32|exfat]"""
import pathlib, struct, sys
def make(data, kind="fat16", name="LAMELLA UPD", part=True, frag=False, gpt=False):
    """frag=True: scatter the file over the disk (for tests)"""
    P = 2048 if part else 0; lfn = "lamella.upd"
    if kind == "exfat":
        cs = 4096; n = (len(data) + cs - 1) // cs; ncl = max(n * 2 + 64, 2048); fl = ((ncl + 2) * 4 + 511) // 512; heap = (24 + fl + 7) // 8 * 8; tot = heap + ncl * 8
        v = bytearray(tot * 512); struct.pack_into("<3s8s53xQQIIIIIIHHBBBBB", v, 0, b"\xeb\x76\x90", b"EXFAT   ", P, tot, 24, fl, heap, ncl, 4, 0x12345678, 0x100, 0, 9, 3, 1, 0x80, 50); v[510:512] = b"\x55\xaa"
        first = 10; cl = [first + i * (2 if frag else 1) for i in range(n)]; put = lambda c, x: struct.pack_into("<I", v, 24 * 512 + c * 4, x); put(4, 0xffffffff)
        if frag:
            for a, b in zip(cl, cl[1:] + [0xffffffff]): put(a, b)
        e = bytearray(96); e[0] = 0x85; e[1] = 2; struct.pack_into("<H", e, 4, 0x20); e[32] = 0xc0; e[33] = 1 if frag else 3; e[35] = len(lfn); struct.pack_into("<Q", e, 40, len(data)); struct.pack_into("<IQ", e, 52, first, len(data)); e[64] = 0xc1; e[66:66 + len(lfn) * 2] = lfn.encode("utf-16-le")
        o = heap * 512 + 2 * cs; v[o:o + 96] = e; at = lambda c: heap * 512 + (c - 2) * cs
    else:
        f32 = kind == "fat32"; spc = 1 if f32 else 4; cs = spc * 512; n = (len(data) + cs - 1) // cs; ncl = max(n * 2 + 64, 66000 if f32 else 4200); w = 4 if f32 else 2
        assert f32 or ncl < 65000; fs = ((ncl + 2) * w + 511) // 512; rs = 32 if f32 else 4; rd = 0 if f32 else 32; ds = rs + 2 * fs + rd; tot = ds + ncl * spc; v = bytearray(tot * 512)
        struct.pack_into("<3s8sHBHBHHBHHHII", v, 0, b"\xeb\x58\x90", b"LAMELLA ", 512, spc, rs, 2, 0 if f32 else 512, tot if tot < 65536 else 0, 0xf8, 0 if f32 else fs, 63, 255, P, tot if tot >= 65536 else 0); v[510:512] = b"\x55\xaa"
        if f32: struct.pack_into("<IHHIHH", v, 36, fs, 0, 0, 2, 1, 0); v[66] = 0x29; v[71:90] = b"LAMELLA UPDFAT32   "
        else: v[38] = 0x29; v[43:62] = b"LAMELLA UPDFAT16   "
        first = 5; cl = [first + i * (2 if frag else 1) for i in range(n)]; end = 0x0fffffff if f32 else 0xffff
        for k in range(2):
            put = lambda c, x: struct.pack_into("<I" if f32 else "<H", v, (rs + k * fs) * 512 + c * w, x); put(0, end & ~7); put(1, end); put(2, end)
            for a, b in zip(cl, cl[1:] + [end]): put(a, b)
        e = bytearray(64); e[:11] = b"USB STICK  "; e[11] = 8; e[32:43] = name.replace(" ", " ").ljust(11).encode()[:11]; e[43] = 0x20; struct.pack_into("<H", e, 52, first >> 16); struct.pack_into("<HI", e, 58, first & 0xffff, len(data))
        o = ((rs + 2 * fs) if not f32 else ds) * 512; v[o:o + 64] = e; at = lambda c: ds * 512 + (c - 2) * cs
    for i, c in enumerate(cl): d = data[i * cs:(i + 1) * cs]; v[at(c):at(c) + len(d)] = d
    if not part: return bytes(v)
    m = bytearray(P * 512); m[446:462] = struct.pack("<B3sB3sII", 0, b"\xfe\xff\xff", 0xee if gpt else {"fat16": 6, "fat32": 12, "exfat": 7}[kind], b"\xfe\xff\xff", 1 if gpt else P, tot); m[510:512] = b"\x55\xaa"
    if gpt: struct.pack_into("<8s", m, 512, b"EFI PART"); struct.pack_into("<QII", m, 512 + 72, 2, 128, 128); struct.pack_into("<16s16sQQ", m, 1024, b"\xa2" * 16, b"\x01" * 16, P, P + tot - 1)
    return bytes(m + v)
if __name__ == "__main__":
    A = sys.argv[1:]; R = pathlib.Path(__file__).resolve().parent.parent; src = pathlib.Path(A[0]) if A else R / "build/lamella.upd"; out = pathlib.Path(A[1]) if len(A) > 1 else R / "build/usb-update.img"
    out.write_bytes(make(src.read_bytes(), A[2] if len(A) > 2 else "fat16")); print(out, out.stat().st_size // 1024, "KB")
