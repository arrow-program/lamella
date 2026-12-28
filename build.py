"""Builds Lamella. Needs Python 3 and MinGW-w64 gcc (C:/msys64/mingw64).
  python build.py          -> build/lamella.img   (keeps saved files, --clean starts fresh)
  python build.py --iso    -> also build/lamella-<version>.iso (start from a CD / USB stick to install)
  python build.py --disk=4096        make the disk 4096MB (only takes up what is really used, for installing things with apt)
  python build.py --test   -> build/test.img     (also puts in the test programs from extra/)
"""
import hashlib, io, os, struct, subprocess, sys, tarfile, pathlib, shutil, time
R = pathlib.Path(__file__).resolve().parent; B = R / "build"; B.mkdir(exist_ok=True)
BIN = pathlib.Path(os.environ.get("MINGW", "C:/msys64/mingw64/bin"))
os.environ["PATH"] = f"{BIN}{os.pathsep}{os.environ['PATH']}"
KF = "-std=gnu11 -O2 -g0 -ffreestanding -fno-builtin -mno-red-zone -mgeneral-regs-only -fno-stack-protector -mno-stack-arg-probe -fno-asynchronous-unwind-tables -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -Wno-format".split()
UF = "-std=gnu11 -O2 -g0 -ffreestanding -fno-builtin -mno-red-zone -fno-stack-protector -mno-stack-arg-probe -fno-asynchronous-unwind-tables -fno-strict-aliasing -Wall -Wno-misleading-indentation -Wno-format".split()
DATA_SECS = 32 * 2048          # area for saved files, 32MB (2 halves)
ESP, ESP_SECS = 1536, 512      # the small FAT partition with the boot loader for UEFI, in the free space before the first system (sectors 96 to 1535 are for a language, user/inst.c)
SLOT_SECS = 16 * 2048          # place for the system, 16MB x 2. One of them runs, updates go to the other
VERSION = os.environ.get("LAMELLA_VERSION") or (R / "VERSION").read_text().split()[0]; NUM = int(os.environ.get("LAMELLA_BUILD") or time.time())   # NUM: larger is newer
def package(kernel, initrd, note=""):
    """Update file and contents of a slot: 512-byte description + kernel + system files (same layout as struct uhdr in kernel/update.c)"""
    pad = lambda b: b + b"\0" * (-len(b) % 512); k, i = pad(kernel), pad(initrd); body = k + i; total = sum(struct.unpack(f"<{len(body) // 4}I", body)) & 0xffffffff
    h = bytearray(struct.pack("<8s6I32x16s256s", b"LAMUPD1", NUM, 1, len(k) // 512, len(i) // 512, len(initrd), total, VERSION.encode(), note.encode()[:255]).ljust(512, b"\0"))
    struct.pack_into("<2I", h, 404, 1, 1)   # save format it can read (kernel/disk.c), knows the start screen (stage2 looks at this)
    h[32:64] = hashlib.sha256(h + body).digest(); d = bytes(h) + body
    if k := os.environ.get("LAMELLA_KEY"): sys.path.insert(0, str(R / "tools")); import sign; h[336:400] = sign.sign(bytes.fromhex(pathlib.Path(k).read_text().strip()), sign.digest(d)); d = bytes(h) + body   # for releases: sign with a key file
    return d

def splash_cells():
    """The first picture of the start screen (80x25 cells) and the digits of the clock (4x3 cells each). The logo is drawn with half-height dots. Same shapes and layout as kernel/splash.c"""
    def layer(x, y):
        if x > 512: x, y = 1024 - x, 1024 - y
        if x > 492: return 0
        a = max(0, 507 - x)
        return next((k + 1 for k in range(3) if a + 2 * abs(y - 352 - 160 * k) <= 320 and (not k or 10000 * (y - 352 - 160 * k) >= 480000 - 5612 * a)), 0)
    def dot(i, j):
        c = [layer(512 + (i + (s % 4 + .5) / 4 - 6.5) * 685 / 13, 512 + (j + (s // 4 + .5) / 4 - 6) * 685 / 12) for s in range(16)]; return 0 if c.count(0) > 8 else (0, 3, 2, 1)[max(1, 2, 3, key=c.count)]
    half = lambda a, b, f=1: (0xdf | (a * f) << 8 | (b * f) << 12) if a and b else 0xdf | (a * f) << 8 if a else 0xdc | (b * f) << 8 if b else 0x720
    s = [0x720] * 2000
    def put(x, y, t, c):
        for k, ch in enumerate(t): s[y * 80 + x + k] = ord(ch) | c << 8
    for j in range(6):
        for i in range(13): s[j * 80 + i] = half(dot(i, 2 * j), dot(i, 2 * j + 1))
    for i in range(80): s[6 * 80 + i] = 0x8dc
    s[3 * 80 + 68] = 0x3dc; put(15, 1, "Lamella", 15); put(15, 3, "Starting...", 8); put(15, 4, "Esc  open the shell", 8); put(0, 8, "F0 Firmware (BIOS)", 6); put(0, 9, "B0 Boot loader", 3)
    D = "0110100110011001100101100010011000100010001001110110100100100100100011110110100100100001100101101001100111110001000100011111100011100001100101100111100011101001100101101111000100100010010001000110100101101001100101100110100101110001100101 10".replace(" ", "")
    d = [half(3 * int(D[g * 24 + 2 * r * 4 + x]), 3 * int(D[g * 24 + (2 * r + 1) * 4 + x])) for g in range(10) for r in range(3) for x in range(4)]
    return struct.pack("<2000H", *s), struct.pack("<120H", *d)

def run(*a): 
    r = subprocess.run([str(x) for x in a], cwd=R)
    if r.returncode: sys.exit(f"Failed: {' '.join(str(x) for x in a)}")

def flat(name, objs, script, base, entry):
    run("ld", "-T", script, "--image-base", hex(base), "-e", entry, *objs, "-o", B / f"{name}.pe")
    run("objcopy", "-O", "binary", "-R", ".reloc", B / f"{name}.pe", B / f"{name}.bin")
    return (B / f"{name}.bin").read_bytes()

def pe2elf(pe, out):
    """Repacks the PE made by MinGW into a static ELF for Linux"""
    d = pe.read_bytes(); o = struct.unpack_from("<I", d, 0x3c)[0]
    ns, = struct.unpack_from("<H", d, o + 6); oh, = struct.unpack_from("<H", d, o + 20)
    entry, = struct.unpack_from("<I", d, o + 24 + 16); base, = struct.unpack_from("<Q", d, o + 24 + 24)
    segs = []
    for i in range(ns):
        s = o + 24 + oh + i * 40; nm = d[s:s+8].rstrip(b"\0")
        vs, va, rs, rp = struct.unpack_from("<IIII", d, s + 8); ch, = struct.unpack_from("<I", d, s + 36)
        if nm == b".reloc" or not vs: continue
        fl = (4 if ch & 0x40000000 else 0) | (2 if ch & 0x80000000 else 0) | (1 if ch & 0x20000000 else 0)
        segs.append((base + va, vs, b"" if ch & 0x80 else d[rp:rp+min(rs, vs)], fl))
    e = bytearray(64 + 56 * len(segs)); body = bytearray()
    e[:64] = struct.pack("<16sHHIQQQIHHHHHH", b"\x7fELF\x02\x01\x01", 2, 62, 1, base + entry, 64, 0, 0, 64, 56, len(segs), 0, 0, 0)
    for i, (va, vs, data, fl) in enumerate(segs):
        off = len(e) + len(body); pad = (va - off) % 4096; body += b"\0" * pad; off += pad; body += data
        struct.pack_into("<IIQQQQQQ", e, 64 + 56 * i, 1, fl, off, va, va, len(data), vs, 4096)
    out.write_bytes(e + body)

def user(name, srcs, base=0x400000):
    objs = []
    for s in srcs:
        o = B / (f"u_{name}_" + pathlib.Path(s).stem + ".o"); run("gcc", *UF, "-Iuser", *(["-DVT_USER"] if s.endswith("vt.c") else []), "-c", s, "-o", o); objs.append(o)
    run("ld", "-nostdlib", "--disable-dynamicbase", "--disable-high-entropy-va", "--image-base", hex(base), "-e", "_ustart", *objs, "-o", B / f"{name}.pe")
    pe2elf(B / f"{name}.pe", B / name); return B / name

def esp(efi, lba, secs=ESP_SECS):
    """A FAT12 file system with only EFI/BOOT/BOOTX64.EFI. One cluster is one sector"""
    fat = bytearray(b"\xf8\xff\xff".ljust(1024, b"\0")); data = bytearray(); first = 1 + 2 * 2 + 4
    def put(b):   # returns the first cluster
        c = 2 + len(data) // 512; n = (len(b) + 511) // 512
        for i in range(c, c + n): v = 0xfff if i == c + n - 1 else i + 1; o = i * 3 // 2; w = fat[o] | fat[o + 1] << 8; w = w & 0xf | v << 4 if i & 1 else w & 0xf000 | v; fat[o:o + 2] = w.to_bytes(2, "little")
        data.extend(b.ljust(n * 512, b"\0")); return c
    ent = lambda name, attr, c, size=0: struct.pack("<11sB10xHHHI", name, attr, 0, 0x5c21, c, size)
    f = put(efi); d = lambda me, up, e: ent(b".".ljust(11), 16, me) + ent(b"..".ljust(11), 16, up) + e
    b = 2 + len(data) // 512; put(d(b, b + 1, ent(b"BOOTX64 EFI", 32, f, len(efi)))); put(d(b + 1, 0, ent(b"BOOT".ljust(11), 16, b)))
    bpb = struct.pack("<3s8sHBHBHHBHHHII", b"\xeb\xfe\x90", b"LAMELLA ", 512, 1, 1, 2, 64, secs, 0xf8, 2, 32, 64, lba, 0) + struct.pack("<BBBI11s8s", 0x80, 0, 0x29, 0x4c414d45, b"LAMELLA EFI", b"FAT12   ")
    r = bpb.ljust(510, b"\0") + b"\x55\xaa" + bytes(fat) * 2 + (ent(b"LAMELLA EFI", 8, 0) + ent(b"EFI".ljust(11), 16, b + 1)).ljust(2048, b"\0") + bytes(data); assert len(r) == (first + len(data) // 512) * 512 <= secs * 512; return r

def mbr(s1, parts):
    """Partition table: (type, first sector, sectors). They must not overlap, or UEFI ignores the whole table"""
    m = bytearray(s1)
    for i, (t, a, n) in enumerate(parts): m[446 + i * 16:462 + i * 16] = struct.pack("<B3sB3sII", 0 if i else 0x80, b"\0\2\0", t, b"\xfe\xff\xff", a, n)
    return m

def symbols(pe):
    """Table of kernel function names (for the diagnosis screen): count, list of (address, place of the name), names"""
    S = sorted({int(l[0], 16) & 0xffffffff: l[2] for l in (x.split() for x in subprocess.run(["nm", str(pe)], capture_output=True, text=True).stdout.splitlines()) if len(l) == 3 and l[1] in "tT" and l[2][0] not in ".0123456789"}.items()); names = b""; t = struct.pack("<I", len(S))
    for a, n in S: t += struct.pack("<II", a, 4 + 8 * len(S) + len(names)); names += n.split(".")[0][:30].encode() + b"\0"
    return t + names

def main():
    objs = []
    for s in ["entry.S", "trap.c", "lib.c", "mm.c", "swap.c", "vt.c", "dev.c", "gfx.c", "clip.c", "splash.c", "input.c", "fs.c", "disk.c", "sd.c", "acpi.c", "shm.c", "smp.c", "update.c", "usb.c", "usb2.c", "hid.c", "rand.c", "nic.c", "net.c", "unix.c", "event.c", "proc.c", "syscall.c"]:
        o = B / ("k_" + s[:-2] + ".o"); run("gcc", *KF, f'-DVERSION="{VERSION}"', *(["-DTRACE"] if os.environ.get("LAMELLA_TRACE") else []), *(["-DPROF"] if os.environ.get("LAMELLA_PROF") else []), "-c", R / "kernel" / s, "-o", o); objs.append(o)
    (B / "ksyms.bin").write_bytes(struct.pack("<I", 0)); (B / "ksyms.S").write_text('.section .rdata,"dr"\n.balign 8\n.globl ksyms\nksyms: .incbin "build/ksyms.bin"\n'); objs.append(B / "k_syms.o")
    for _ in range(2):   # The first pass finds the addresses, the second puts in the table (it comes after .text, so addresses do not change)
        run("gcc", "-c", B / "ksyms.S", "-o", B / "k_syms.o"); kernel = flat("kernel", objs, "kernel/link.ld", 0xffffffff80000000, "_kstart"); s = symbols(B / "kernel.pe"); same = s == (B / "ksyms.bin").read_bytes(); (B / "ksyms.bin").write_bytes(s)
    assert same or symbols(B / "kernel.pe") == s
    files = {}   # contents of the initrd: path -> (mode, bytes) / link target
    for f in sorted((R / "rootfs").rglob("*")):
        if f.is_file(): files[f.relative_to(R / "rootfs").as_posix()] = (0o755 if "bin" in f.parts else 0o644, f.read_bytes().replace(b"\r\n", b"\n") if f.suffix in (".sh", ".txt", "") else f.read_bytes())
    files["etc/os-release"] = (0o644, f'NAME="Lamella"\nID=lamella\nVERSION="{VERSION}"\nBUILD_ID={NUM}\n'.encode())
    files["etc/resolv.conf"] = "/dev/resolv"   # DHCP decides the name server
    files["bin/kbox"] = (0o755, user("kbox", ["user/ulib.c", "user/sha.c", "user/upd.c", "user/net.c", "user/tls.c", "user/crypto.c", "user/inst.c", "user/fetch.c", "user/acct.c", "user/users.c", "user/kbox.c"]).read_bytes())
    if "--no-apt" not in sys.argv:   # optional: the tool that installs Debian packages
        files["bin/apt"] = (0o755, user("apt", ["user/ulib.c", "user/sha.c", "user/crypto.c", "user/tls.c", "user/net.c", "user/upd.c", "user/unpack.c", "user/pgp.c", "user/index.c", "user/solve.c", "user/apt.c"]).read_bytes())
        for n in ("apt-get", "apt-cache", "dpkg", "dpkg-query"): files["bin/" + n] = "apt"
    else: files = {k: v for k, v in files.items() if not k.startswith("etc/apt/")}
    files["bin/sh"] = (0o755, user("sh", ["user/ulib.c", "user/sh.c"]).read_bytes())
    files["bin/init"] = (0o755, user("init", ["user/ulib.c", "user/sha.c", "user/crypto.c", "user/acct.c", "user/init.c"]).read_bytes())
    files["bin/sudo"] = (0o4755, user("sudo", ["user/ulib.c", "user/sha.c", "user/crypto.c", "user/acct.c", "user/sudo.c"]).read_bytes()); files["bin/su"] = files["bin/passwd"] = "sudo"
    files["etc/shadow"] = (0o600, files["etc/shadow"][1])
    if "--no-desktop" not in sys.argv:   # optional: the desktop
        files["bin/desktop"] = (0o755, user("desktop", ["user/ulib.c", "user/gui.c", "user/font.c", "user/desktop.c"]).read_bytes())
        files["bin/x11"] = (0o755, user("x11", ["user/ulib.c", "user/gui.c", "user/font.c", "user/x11.c"]).read_bytes())
        files["bin/term"] = (0o755, user("apps", ["user/ulib.c", "user/gui.c", "user/font.c", "kernel/vt.c", "user/sha.c", "user/upd.c", "user/net.c", "user/tls.c", "user/crypto.c", "user/traffic.c", "user/fps.c", "user/tasks.c", "user/settings.c", "user/acct.c", "user/inst.c", "user/card.c", "user/apps.c"]).read_bytes())
        for f in sorted((R / "assets/fonts").glob("*")) if "--no-fonts" not in sys.argv else []: files["lamella/fonts/" + f.name] = (0o644, f.read_bytes())
        pics = {p.stem.lower(): p for p in pathlib.Path(os.environ.get("LAMELLA_ICONS", R / "assets/icons")).glob("*.png")}; names = ["app", "terminal", "files", "settings", "console", "restart", "power", "document", "logo", "network", "tasks"]   # same order as I_* in gui.h
        for x in sorted(set(pics) - set(names)): print(f"Note: assets/icons/{x}.png is not used (names you can use: {', '.join(names)})")
        if set(pics) & set(names):
            from PIL import Image; o = b""
            for n in names:
                for z in (16, 24, 32):
                    im = Image.open(pics[n]).convert("RGBA") if n in pics else Image.new("RGBA", (z, z))
                    if im.width != im.height: w = max(im.size); sq = Image.new("RGBA", (w, w)); sq.paste(im, ((w - im.width) // 2, (w - im.height) // 2)); im = sq
                    r, g, b, al = im.resize((z, z), Image.LANCZOS).split(); o += Image.merge("RGBA", (b, g, r, al)).tobytes()
            files["lamella/icons.bin"] = (0o644, o)
        for a in ("files", "settings", "updater", "network", "tasks", "fps", "setup", "login", "ask", "newuser", "newpass", "region"): files["bin/" + a] = "term"
    for a in (R / "user/applets.txt").read_text().split(): files["bin/" + a] = "kbox"
    if (R / "win/winrun.c").exists(): files["bin/winrun"] = (0o755, user("winrun", ["user/ulib.c", "win/winrun.c"], 0x10000000).read_bytes())
    for c in sorted((R / "win/samples").glob("*.c*")):
        exe = B / (c.stem + ".exe")
        if not exe.exists() or exe.stat().st_mtime < c.stat().st_mtime: run("g++" if c.suffix == ".cpp" else "gcc", "-static", "-O2", "-s", c, "-o", exe)
        files[f"windows/{c.stem}.exe"] = (0o755, (B / (c.stem + ".exe")).read_bytes())
    bb = R / "tools/busybox/bin/busybox.static"
    if bb.exists():
        files["linux/busybox"] = (0o755, bb.read_bytes())
        for a in "awk ar bunzip2 bzcat bzip2 chgrp chown comm cpio dc diff dos2unix egrep expand expr fgrep fold ftpget getopt groups gunzip gzip id ipcalc less logger logname md5sum mkfifo mktemp nc nice nohup nslookup od paste patch pgrep pidof pkill readlink realpath renice setsid sha1sum sha512sum split stty tac tar timeout truncate tty unexpand unix2dos unxz unzip vi watch wget whoami xz xzcat zcat".split():
            if "bin/" + a not in files: files["linux/" + a] = "busybox"   # common commands that Lamella does not have
    if "--test" in sys.argv: files["bin/xtest"] = (0o755, user("xtest", ["user/ulib.c", "tests/xtest.c"]).read_bytes()); files["bin/iftest"] = (0o755, user("iftest", ["user/ulib.c", "tests/iftest.c"]).read_bytes()); files["bin/swaptest"] = (0o755, user("swaptest", ["user/ulib.c", "tests/swaptest.c"]).read_bytes()); files["bin/smptest"] = (0o755, user("smptest", ["user/ulib.c", "tests/smptest.c"]).read_bytes())
    for f in sorted((R / "extra").glob("*")) if "--test" in sys.argv else []: files[f"extra/{f.name}"] = (0o755, f.read_bytes())
    def tarball(files):
        t = io.BytesIO()
        with tarfile.open(fileobj=t, mode="w", format=tarfile.USTAR_FORMAT) as tf:
            for n, v in files.items():
                i = tarfile.TarInfo(n)
                if isinstance(v, str): i.type = tarfile.SYMTYPE; i.linkname = v; tf.addfile(i)
                else: i.mode, i.size = v[0], len(v[1]); tf.addfile(i, io.BytesIO(v[1]))
        return t.getvalue()
    initrd = tarball(files)
    a, b = splash_cells(); (B / "splash.cel").write_bytes(a); (B / "digits.cel").write_bytes(b)
    for n in ("stage1", "stage2", "cdboot"): run("gcc", "-c", f"boot/{n}.S", "-o", B / f"{n}.o")
    (B / "flat.ld").write_text("SECTIONS { . = ORG; .text : { *(.text*) } /DISCARD/ : { *(*) } }")
    s1 = None
    def boot(n, org):
        (B / f"{n}.ld").write_text("SECTIONS { . = %#x; .text : { *(.text*) } /DISCARD/ : { *(*) } }" % org)
        return bytearray(flat(n, [B / f"{n}.o"], B / f"{n}.ld", 0, "start"))
    s1, s2, cd = boot("stage1", 0x7c00), boot("stage2", 0x8000), boot("cdboot", 0x7c00)
    assert len(s1) == len(cd) == 512 and s1[510:] == b"\x55\xaa" and len(s2) <= 55 * 512, (len(s1), len(s2))
    sec = lambda b: (len(b) + 511) // 512
    pkg = package(kernel, initrd, (R / "NEWS").read_text(encoding="utf8").strip()); assert sec(pkg) <= SLOT_SECS, "the system is larger than 16MB"
    a = 2048; b = a + SLOT_SECS; dl = b + SLOT_SECS      # slot 0, slot 1, saved files
    struct.pack_into("<7I", s2, 4, a, b, SLOT_SECS, 0, 0, dl, DATA_SECS)
    c = struct.pack("<4s4I", b"LAMB", 1, 0, 0xffffffff, 0); c += struct.pack("<I", ~sum(struct.unpack("<5I", c)) & 0xffffffff)   # boot record
    run("gcc", *KF, "-Os", "-c", "boot/efi.c", "-o", B / "efi.o"); run("ld", "--subsystem", "10", "--dynamicbase", "-e", "efi_main", "--image-base", "0x180000000", "-s", B / "efi.o", "-o", B / "bootx64.efi"); efi = (B / "bootx64.efi").read_bytes(); ep = esp(efi, ESP)
    raw = s1; s1 = mbr(s1, [(0x83, a, dl + DATA_SECS - a), (0xef, ESP, ESP_SECS)])
    if "--iso" in sys.argv:
        sys.path.insert(0, str(R / "tools")); import mkiso
        head = bytes(s1) + bytes(s2).ljust(55 * 512, b"\0") + c.ljust(1024, b"\0")   # the first 57 sectors that the installer writes to the disk
        live = package(kernel, tarball({**files, "lamella/boot.bin": (0o644, head), "lamella/boot.esp": (0o644, ep)}), (R / "NEWS").read_text(encoding="utf8").strip()); o = B / f"lamella-{VERSION}.iso"
        o.write_bytes(mkiso.make(lambda n, e, k: mbr(raw, [(0x17, 1, e - 1), (0xef, e, k)]), s2, cd, lambda e: esp(efi, e).ljust(ESP_SECS * 512, b"\0"), live, (R / "tools/iso-readme.txt").read_bytes(), DATA_SECS)); print(f"OK {o}  {o.stat().st_size // 1024}KB")
    img = B / ("test.img" if "--test" in sys.argv else "lamella.img"); keep = False; sup = b""; size = (dl + DATA_SECS) * 512
    if img.exists() and "--clean" not in sys.argv:      # keep saved files when building again
        with open(img, "rb") as f: f.seek(64 * 512); sup = f.read(17 * 512); f.seek(512 + 4 + 20); keep = b"LAMFS1" in (sup[:6], sup[4096:4102]); sup, keep = (sup, True) if keep else (b"", struct.unpack("<II", f.read(8)) == (dl, DATA_SECS))
    head = bytearray(dl * 512)
    for at, d in ((0, bytes(s1) + bytes(s2)), (56, c), (64, sup), (ESP, ep), (a, pkg)): head[at * 512:at * 512 + len(d)] = d
    with open(img, "r+b" if keep else "wb") as f:   # never touches the area for saved files
        big = max([int(x[7:]) << 20 for x in sys.argv if x.startswith("--disk=")] + [img.stat().st_size, size])
        if big > size: subprocess.run(["fsutil", "sparse", "setflag", str(img)], stdout=subprocess.DEVNULL)   # only take up what is really used
        f.write(head); f.seek(0, 2)
        if f.tell() < big: f.seek(big - 1); f.write(b"\0")   # growing with truncate would write all the zeros in between
    img.with_suffix(".upd").write_bytes(pkg)   # update file for a USB stick
    print(f"OK {img}  version {VERSION} ({NUM})  kernel {len(kernel)//1024}KB  initrd {len(initrd)//1024}KB")
main()
