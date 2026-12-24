"""起動画面と診断の試験: シェル / デスクトップ、Esc、段階の記録、固まる・落ちる・遅い段階、壊れたディスク、起動画面を知らない版との組み合わせ。引数で組を選べる"""
import concurrent.futures as cf, re, struct, sys, time
import update as U
from PIL import Image
BLUE = (0x8f, 0xd0, 0xff); near = lambda p, q: max(abs(a - b) for a, b in zip(p, q)) < 8
def read(b, sec=.3):
    """画面を出している間にシリアルへ来た文字をためる"""
    b.v.s.settimeout(sec)
    try:
        while d := b.v.s.recv(65536): b.v.out += d.decode("utf8", "replace")
    except OSError: pass
def grab(b):
    f = b.d / "s.ppm"; b.v.m.sendall(f"screendump {f.as_posix()}\n".encode()); time.sleep(.1)
    try: return Image.open(f).convert("RGB")
    except Exception: return None
def splash(im):
    """起動画面の左上 (640x400 の中) のロゴと、右上の時計の水色の点の数"""
    w, h = im.size; x0, y0 = (((w - 640) // 2 & ~7), (h - 400) // 2) if h > 400 else (0, 0); k = 1 if h > 400 else 1.125
    n = lambda a, c: sum(near(im.getpixel((int(x0 + x * k), y0 + y)), BLUE) for x in range(a, c, 2) for y in range(4, 84, 2)); return min(n(0, 100), n(500, 636))
def start(b, esc=0, sec=30, extra=(), end=None):
    """起動しながら画面を撮り続ける。起動画面が消えて (end があれば、その文字が来て) 少ししたら終わる。戻り値: (大きさ, ロゴと時計の点の数) の並び"""
    b.off(); b.v = U.VM(b.img, 64, copy=False, extra=extra); L = []; e = time.time() + sec; seen = 0
    while time.time() < e:
        if esc and "# " not in b.v.out: b.v.m.sendall(b"sendkey esc\n"); read(b, .02)
        if im := grab(b): L.append((im.size, splash(im))); seen |= L[-1][1] > 60
        if end: read(b, .02)
        if seen and (end in b.v.out if end else L[-1][1] < 30): e = min(e, time.time() + 1.2); seen = 0; end = None
    read(b); b.v.pos = len(b.v.out); return L
def qr(png, x0, y0, zx, zy, url):
    """写しの中の QR を、別の実装 (qrcode) が作る模様と 1 マスずつ比べる。違うマスの数"""
    import qrcode; from qrcode.util import QRData, MODE_8BIT_BYTE
    q = qrcode.QRCode(version=5, error_correction=qrcode.constants.ERROR_CORRECT_L, mask_pattern=0, border=4); q.add_data(QRData(url.encode(), mode=MODE_8BIT_BYTE)); q.make(fit=False); im = Image.open(png).convert("L")
    return sum((im.getpixel((int(x0 + (x + .5) * zx), max(int(y0 + (y + .5) * zy), 0))) < 128) != bool(c) for y, r in enumerate(q.get_matrix()) for x, c in enumerate(r))
VG = ("-vga", "none", "-device", "virtio-gpu-pci")
@U.group("起動先")
def pick(b):
    v = b.boot(); b.ok("最初はシェル", "shell" in v.run("startup")); b.ok("知らない言葉は断る", "usage" in v.run("startup foo")); b.ok("デスクトップに変える", "desktop" in v.run("startup desktop")); v.run("sync")
    for name, ex in (("VGA", ()), ("virtio-gpu", VG)):
        L = start(b, extra=ex); b.ok(f"{name}: 起動画面が出る", any(n > 60 for _, n in L), max(n for _, n in L)); b.ok(f"{name}: デスクトップで終わる", L[-1][0] == (800, 600) and L[-1][1] < 30, L[-1]); b.ok("   シェルは出ない", "# " not in b.v.out)
    L = start(b, esc=1); b.ok("Esc でシェル", "# " in b.v.out); v = b.v; v.send("\n"); time.sleep(.5); b.ok("   設定は変わらない", "with the desktop" in v.run("startup")); b.ok("   文字の色とカーソルが戻る", max(n for _, n in L[-3:]) == 0)
    v.run("rm /bin/desktop; sync"); v = b.boot(); b.ok("デスクトップがなければシェル", "stopped" in v.out); v.run("startup shell; sync"); v = b.boot(); b.ok("シェルに戻す", "stopped" not in v.out)
@U.group("起動の記録")
def log(b):
    v = b.boot(); t = v.run("sleep 1; startup log"); C = re.findall(r"\b([FBKP]\d) ", t); b.ok("番号が順に並ぶ", C[:2] == ["F0", "B0"] and all(c in C for c in ("B1", "B2", "K0", "K1", "K6", "P0", "P3")), " ".join(C)); b.ok("合計の時間", "Ready in" in t)
    b.ok("前の起動に問題がなければ何も言わない", "last start" not in v.out); v.run("startup hold on; echo 'sleep 60' >> /etc/rc; sync"); b.ok("3 秒残す設定は残る", "3 seconds" in v.run("startup desktop; startup shell"))
    b.v.run("sync"); L = start(b, sec=45, extra=VG, end="Esc open"); b.ok("プログラムが進まないと知らせる", "SLOW at P1" in b.v.out and "sleep" in b.v.out, b.v.out[-260:]); b.ok("   画面は起動画面のまま", L[-1][1] > 60, L[-1]); b.v.mon("sendkey esc"); b.v.pos = 0; b.v.boot(8); b.ok("   Esc でシェルが開く", b.v.run("echo yes") == "yes")
def broken(b, code):
    """いま使っている版の見出しに、決めた段階で止まる印を付ける"""
    d = bytearray(b.img.read_bytes()); a, = struct.unpack_from("<I", d, 512 + 4); struct.pack_into("<I", d, a * 512 + 412, code); b.img.write_bytes(d)
def diag(b, code, ex=VG):
    """診断の文が最後 (QR の中身) まで出るのを待つ"""
    b.off(); broken(b, code); b.v = U.VM(b.img, 64, copy=False, extra=ex); e = time.time() + 45
    while not re.search(r"https://\S+#\w\w", b.v.out) and time.time() < e: read(b)
    time.sleep(1); read(b); return b.v.out
@U.group("固まる段階")
def freeze(b):
    t = diag(b, 6); b.ok("10 秒で診断が出る", "NO PROGRESS at K6  Your files" in t); b.ok("   止まった関数の名前", re.search(r"Where   step  \(ffffffff801", t)); b.ok("   呼び出し元", "kmain" in t); m = re.search(r"https://\S+", t); b.ok("   QR の中身", m and len(m[0]) <= 106 and "?K6-" in m[0] and m[0].endswith("#k6"), m and m[0])
    f = b.d / "q.png"; b.v.shot(f); b.ok("   小さい QR", qr(f, 585, 340, 3, 3, m[0]) == 0); b.v.mon("sendkey q"); time.sleep(1); b.v.shot(f); b.ok("   大きい QR", qr(f, 360, 120, 8, 8, m[0]) == 0); b.v.mon("sendkey spc"); time.sleep(1); b.v.shot(f); b.ok("   戻る", qr(f, 585, 340, 3, 3, m[0]) == 0)
    b.v.mon("sendkey r"); time.sleep(1); b.ok("   R で起動し直す", b.v.p.poll() is not None); b.off(); broken(b, 0); v = b.boot(); b.ok("次の起動で、止まった所を知らせる", "last start stopped at K6 Your files" in v.out and "in step" in v.out); v.run("sync"); v = b.boot(); b.ok("   一度だけ", "last start" not in v.out)
@U.group("落ちる段階")
def crash(b):
    t = diag(b, 14, ("-vga", "std")); b.ok("すぐ止まる", "STOPPED at K4  Disk" in t and "Bad pointer" in t); f = b.d / "q.png"; m = re.search(r"https://\S+", t)[0]; b.v.mon("sendkey q"); time.sleep(1); b.v.shot(f); b.ok("   文字画面の QR", qr(f, 270, -8, 9, 8, m) == 0)
    t = diag(b, 27); b.ok("panic も止まる", "STOPPED at K7  Network card" in t and "Why     test" in t); b.v.s.sendall(b"r"); time.sleep(1); b.ok("   シリアルからも R が効く", b.v.p.poll() is not None)
    t = diag(b, 16); b.ok("安全な起動を選ぶ", "S safe start" in t); b.v.mon("sendkey s"); time.sleep(1.5); b.ok("   起動し直す", b.v.p.poll() is not None); b.off(); broken(b, 0); v = b.boot(); b.ok("   保存した変更を使わない起動になる", "safe" in v.run("disk").lower(), v.run("disk")[:90])
@U.group("遅いだけの段階")
def slow(b):
    t = diag(b, 35); b.ok("診断が出る", "NO PROGRESS at K5" in t); b.v.boot(20); read(b); b.ok("そのまま起動しきる", b.v.run("echo yes") == "yes"); b.ok("   診断は画面に残らない", splash(grab(b)) == 0); b.off(); broken(b, 0); v = b.boot(); b.ok("   次の起動で何も言わない", "last start" not in v.out)
@U.group("壊れたディスク")
def disk(b):
    d = bytearray(b.img.read_bytes()); a, c = struct.unpack_from("<II", d, 512 + 4)
    for n, x in (("両方の版が壊れている", None), ("途中で切れている", d[:(a + 400) * 512])):
        if x is None: x = bytearray(d); x[a * 512] = x[c * 512] = 0
        b.off(); b.img.write_bytes(x); b.v = U.VM(b.img, 64, copy=False, extra=("-vga", "std")); time.sleep(4); e = time.time() + 15
        while not (im := grab(b)) or im.size != (720, 400) or splash(im) and time.time() < e: time.sleep(.3)
        b.ok(n + ": 診断の文が出る", im and im.size == (720, 400) and sum(im.getpixel((x, y))[0] > 100 for x in range(0, 300, 2) for y in range(0, 16)) > 60 and splash(im) == 0)
@U.group("起動画面を知らない版")
def old(b):
    h = bytearray(U.pack("8.1", 100)); h[408:412] = bytes(4); h[32:64] = bytes(32); h[32:64] = U.hashlib.sha256(h).digest(); v = b.boot(b.usb(bytes(h))); b.ok("入れる", "Ready." in v.run("update -y", 40)); b.off()
    start(b); b.v.pos = 0; b.v.boot(20); b.ok("新しい版として起動", b.st()[0] == "8.1", b.st())
    k = bytearray(U.UPD[512:]); k[:3] = b"\xfa\xeb\xfe"; v = b.boot(b.usb(U.pack("8.2", 200, bytes(k)))); b.ok("固まる版を入れる", "Ready." in v.run("update -y", 40)); b.off(); L = start(b, sec=6); b.ok("起動画面のまま固まる", L[-1][1] > 60, L[-1])
T = dict(pick=pick, log=log, freeze=freeze, crash=crash, slow=slow, disk=disk, old=old)
if __name__ == "__main__":
    with cf.ThreadPoolExecutor(3) as ex:
        for f in [ex.submit(T[k]) for k in (sys.argv[1:] or T)]: print(f.result(), flush=True)
