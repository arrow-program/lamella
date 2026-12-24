"""デスクトップの試験: マウスとキーボードで操作し、画面・プロセス・描いた量を確かめる。 引数 --fuzz=N ででたらめな操作の回数"""
import concurrent.futures as cf, pathlib, random, re, sys, time
from PIL import Image, ImageChops
from vm import VM, R
from resize import Vnc, port
import os
BIN = pathlib.Path(os.environ.get("LAMELLA_IMG", R / "build/lamella.img"))
class Desk:
    def __init__(s, dev="virtio-gpu-pci", mem=64, extra=()):
        p = port(); s.v = VM(BIN, mem, extra=("-nodefaults", "-vga", "none", "-device", dev, *extra, "-vnc", f"127.0.0.1:{p - 5900}")); s.o = []; s.n = 0; s.v.boot(40); s.c = Vnc(p); s.dev = dev
    def why(s, e):
        """途中で止まったとき: QEMU の終わり方、CPU の強制リセット (カーネルの致命的な誤り) の記録、最後の出力"""
        time.sleep(.5); f = s.v.dir / "cpu.log"; log = f.read_text(errors="replace") if f.exists() else ""; i = log.find("Triple fault"); return f"NG 例外 {repr(e)[-500:]}\n   QEMU の終了コード: {s.v.p.poll()}  リセット: {log[i:i + 1200] if i >= 0 else 'なし'}\n   最後の出力: {s.v.out[-500:]!r}"
    def start(s): s.v.run("desktop >/tmp/desk.log 2>&1 &"); s.wait(lambda: s.stat()[2] == 0, 8); s.v.run("term &"); s.wait(lambda: s.stat()[2] == 1, 8); time.sleep(.4)
    def wait(s, f, t=5):
        e = time.time() + t
        while time.time() < e:
            if f(): return True
            time.sleep(.1)
        return False
    def stat(s):
        r = re.findall(r"^(\d+) (\d+) (-?\d+)$", s.v.run("desktop --stat 2>&1"), re.M); return [int(x) for x in r[-1]] if r else [0, 0, -1]
    def shot(s, name):   # VM ごとの一時フォルダーに撮り、書き終わったら読む。a と b 以外は build/ にも残す
        s.n += 1; f = s.v.dir / f"{s.n}.png"; s.v.shot(f)
        for _ in range(30):
            try: im = Image.open(f).convert("RGB"); break
            except (OSError, SyntaxError): time.sleep(.1)
        f.unlink(missing_ok=True)
        if name not in ("a", "b"):
            try: im.save(R / f"build/desk-{s.dev}-{name}.png")
            except OSError: pass
        return im
    def ok(s, name, good, info=""): s.o.append(("ok   " if good else "NG   ") + name + (f"  {info}" if info != "" else "")); return good
    def same(s, name):
        """全体を描き直しても 1 画素も変わらない = 描き残しがない"""
        time.sleep(.3); a = s.shot("a"); s.v.run("desktop --redraw"); time.sleep(.4); b = s.shot("b"); d = ImageChops.difference(a.crop((0, 0, a.width, a.height - 40)), b.crop((0, 0, b.width, b.height - 40))).getbbox() if a.size == b.size else "大きさが違う"; return s.ok(name, d is None, d or "")
    def keys(s, t):
        for k in t.split(): s.v.mon("sendkey " + k)
    def ps(s): return s.v.run("ps")
def basic():
    d = Desk(); c = d.c; v = d.v
    try:
        m0 = int(v.run("free | tail -n 1").split()[2][:-1]); d.start(); d.ok("起動と端末", d.stat()[2] == 1, f"メモリ +{int(v.run('free | tail -n 1').split()[2][:-1]) - m0}KB"); d.same("起動直後")
        d.keys("e c h o spc h i shift-dot slash t m p slash q ret"); d.ok("窓の中のシェルにキーが届く", d.wait(lambda: v.run("cat /tmp/q 2>/dev/null") == "hi"))
        q = []
        for _ in range(2): a = d.stat(); d.keys("a b c"); time.sleep(.3); q.append((d.stat()[0] - a[0]) // 3)   # 時計の分が変わると描き直しが混ざるので、少ない方を見る
        d.ok("1 文字打つごとに描く量", min(q) < 600, f"{min(q)} 画素"); d.keys("ctrl-c")
        a = d.stat(); c.drag(300, 32, 340, 72, 8); b = d.stat(); d.ok("窓の移動", True, f"1 回の移動あたり {(b[0] - a[0]) // 8} 画素 (窓は {650 * 425})"); d.same("移動の後")
        c.drag(787, 479, 640, 380); d.same("端を引いて縮める");
        d.keys("b u s y b o x spc s t t y spc s i z e shift-dot slash t m p slash s ret"); d.ok("端末の桁数が追従", d.wait(lambda: re.match(r"^\d+ \d+$", v.run("cat /tmp/s 2>/dev/null")) and v.run("cat /tmp/s") != "24 80"), v.run("cat /tmp/s"))
        c.click(300, 72, 2); d.same("二度押しで最大化"); c.click(300, 12, 2); d.same("もう一度で元の大きさ")
        c.click(20, 580); d.same("メニュー"); c.click(68, 351); d.ok("メニューから Files", d.wait(lambda: d.stat()[2] == 2)); d.same("窓 2 つ")
        d.keys("meta_l"); time.sleep(.3); c.click(68, 353); d.ok("メニューから Settings", d.wait(lambda: d.stat()[2] == 3)); d.same("窓 3 つ"); d.shot("three")
        d.keys("alt-tab"); d.same("Alt+Tab"); d.keys("alt-f4"); d.ok("Alt+F4 で閉じる", d.wait(lambda: d.stat()[2] == 2)); d.same("閉じた跡")
        d.keys("meta_l-left"); d.same("Win+← で左半分"); im = d.shot("snap"); d.keys("meta_l-down"); d.same("Win+↓ で戻す"); d.keys("meta_l-d"); time.sleep(.3); d.same("Win+D で全部隠す"); d.keys("alt-tab alt-tab"); d.same("隠した窓を戻す")
        c.drag(400, 40, 799, 300); d.same("右端に寄せる"); c.click(700, 560, 1); c.ptr(790, 560, 4); c.ptr(790, 560); d.same("右ボタン")
        d.keys("meta_l-d"); time.sleep(.3); c.ptr(500, 300, 4); c.ptr(500, 300); time.sleep(.2); d.shot("ctx"); d.same("何もない所で右クリック"); c.ptr(520, 320); d.same("項目に乗せる"); d.keys("esc"); c.click(50, 50, 1); d.same("アイコンを選ぶ"); d.keys("alt-tab alt-tab")
        c.click(120, 580); d.same("下の帯で切り替え"); c.click(120, 580); d.same("下の帯で隠す・戻す")
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== 操作\n   " + "\n   ".join(d.o)
def robust():
    d = Desk(); c = d.c; v = d.v
    try:
        d.start(); v.run("files &"); d.wait(lambda: d.stat()[2] == 2)
        # アプリが落ちても画面は残る
        pid = re.findall(r"^\s*(\d+).* term$", d.ps(), re.M); v.run("term & sleep 1"); d.ok("シリアル側から term を起動", d.wait(lambda: d.stat()[2] == 3)); new = [p for p in re.findall(r"^\s*(\d+).* term$", d.ps(), re.M) if p not in pid]; v.run(f"kill -9 {new[0]}"); d.ok("落ちたアプリの窓が消える", d.wait(lambda: d.stat()[2] == 2)); d.same("落ちた跡")
        d.ok("中のシェルも残らない", d.wait(lambda: len(re.findall(r"-sh$", d.ps(), re.M)) <= 3), len(re.findall(r"-sh$", d.ps(), re.M)))
        c.size(1024, 700); time.sleep(.5); d.ok("画面の大きさを変える", d.shot("big").size == (1024, 700)); d.same("大きさを変えた後"); c.size(800, 600); time.sleep(.5); d.same("元の大きさ")
        # 開け閉めを繰り返してもメモリが増えない
        mem = lambda: int(v.run("sleep 0.5; free | tail -n 1").split()[2][:-1]); v.run("files & sleep 1"); 
        def cyc():
            v.run("for i in 1 2 3 4 5; do files /bin & p=$!; sleep 0.4; kill $p; done", 20); time.sleep(.5)
        cyc(); m1 = mem(); cyc(); cyc(); m2 = mem(); d.ok("窓を 10 回開け閉め", m2 - m1 < 100, f"{m1} -> {m2} KB")
        i0 = re.search(r"\S+ /?\S*desktop", d.ps()); a = d.stat(); time.sleep(3); b = d.stat(); d.ok("何もしない間は描かない", b[0] - a[0] < 3000, b[0] - a[0])
        # 端末の中で全画面のプログラムを動かし、閉じると中身にも終わりが伝わる
        v.run("term edit /etc/motd & sleep 1"); d.shot("edit"); k = "edit /etc/motd"; d.ok("端末の中で edit", len(re.findall(k, d.ps())) == 2); d.keys("alt-f4"); d.ok("閉じると中の edit も終わる", d.wait(lambda: k not in d.ps())); v.run("term /windows/hello.exe & sleep 1.5"); d.shot("win"); d.ok("Windows のプログラムを窓で", "hello.exe" in d.ps()); d.keys("spc")
        # サーバーが落ちても文字画面に戻る
        p = re.search(r"^\s*(\d+).* desktop", d.ps(), re.M)[1]; v.run(f"kill -9 {p}"); time.sleep(1); left = [x for x in d.ps().split("\n") if re.search(r" (term|files|settings)\b", x) and x.split()[2] != "Z"]; d.ok("サーバーを落とすとアプリも終わる", not left, left); im = d.shot("console"); d.ok("文字画面に戻る", im.getpixel((790, 590)) == (0, 0, 0) and im.getbbox() is not None)
        d.start(); d.ok("もう一度起動できる", d.stat()[2] == 1); c.click(20, 580); c.click(68, 453); d.ok("Back to console", d.wait(lambda: "desktop" not in d.ps())); 
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== 丈夫さ\n   " + "\n   ".join(d.o)
def fuzz(seed, n):
    d = Desk(); g = random.Random(seed); c = d.c; W, H = 800, 600
    try:
        d.start(); d.v.run("files /bin & settings & term & sleep 2"); bad = 0
        for i in range(n):
            k = g.randrange(12); x, y = g.randrange(W), g.randrange(H)
            if k < 6: c.drag(x, y, g.randrange(W), g.randrange(H), 4)
            elif k < 8: c.click(x, min(y, H - 44), g.choice((1, 1, 2)))
            elif k == 11 and g.random() < .5: d.keys(g.choice(("meta_l-left", "meta_l-right", "meta_l-up", "meta_l-down", "meta_l esc")))
            elif k == 8: d.keys("alt-tab")
            elif k == 9: c.click(60 + g.randrange(4) * 160, H - 12)
            elif k == 10: c.ptr(x, y, 8); c.ptr(x, y)
            else: d.v.run(["files /linux &", "settings &", "term &"][g.randrange(3)])
            if i % 5 == 4 and not d.same(f"でたらめな操作 {i + 1} 回"): bad += 1
            if d.stat()[2] < 0: d.ok(f"{i} 回目でサーバーが止まった", False, d.v.run("cat /tmp/desk.log")); break
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    ng = [x for x in d.o if x.startswith("NG")]; return f"== でたらめな操作 seed={seed}: {len(d.o)} 回比べて不一致 {len(ng)}" + "".join("\n   " + x for x in ng)
def win(im):
    """手前の窓の中身の左上 (題名の帯の色で探す)"""
    p = im.load(); T = {(0x5a, 0xa9, 0xe6), (0x20, 0xa0, 0x96)}
    for y in range(12, 540):
        r = [x for x in range(im.width) if p[x, y] in T]
        if len(r) > 250: return next(x for x in range(im.width) if p[x, y + 12] in T) + 1, y + 32
    raise RuntimeError("窓が見つからない")
def text():
    """文字の描き方 3 種類と日本語。色の付いた画素の割合で、どの方式で描いたかを見分ける"""
    d = Desk(); c = d.c; v = d.v
    def look(name):   # About のページの値だけを切り出し、使われた色の数を返す
        at(60, 350); im = d.shot(name); at(60, 70); return len(im.crop((X + 348, Y + 168, X + 640, Y + 214)).getcolors(1 << 20))
    try:
        v.run("mkdir /tmp/j; echo x > '/tmp/j/日本語のメモ.txt'; echo x > '/tmp/j/カタカナ ABC.txt'; echo x > /tmp/j/bad$(busybox printf '\\377\\376').txt; desktop >/tmp/desk.log 2>&1 &"); d.wait(lambda: d.stat()[2] == 0, 8)
        v.run("files /tmp/j & sleep 1; settings &"); d.wait(lambda: d.stat()[2] == 2); time.sleep(.8); X, Y = win(d.shot("w")); at = lambda x, y: (c.click(X + x, Y + y), time.sleep(.3)); px = lambda im, x, y: im.getpixel((X + x, Y + y)); conf = lambda: v.run("cat /home/.desktop"); show = lambda: v.run("grep -c . /home/.desktop")
        for i, n in enumerate("Display Appearance Accessibility Keyboard Startup Network Storage Update About".split()): at(60, 30 + i * 40); d.same(n)
        at(140, 435); d.same("Advanced"); at(60, 70); sm = look("t-smooth"); at(492, 192); d.same("ClearType"); ct = look("t-clear"); at(268, 192); d.same("ドット文字"); dt = look("t-dots")
        d.ok("ドット文字: 2 色だけ", dt == 2, dt); d.ok("なめらか: 1 本の濃淡", 20 < sm <= 256, sm); d.ok("ClearType: 色ごとの濃さ", ct > sm * 2, ct)
        at(492, 192); d.ok("設定が残る", conf() == "text 2\ncolor 0\nsettings advanced"); at(140, 435)
        im = d.shot("blue"); at(576, 83); d.same("青緑に切り替え"); jm = d.shot("teal"); d.ok("帯と題名の色が変わる", im.getpixel((X + 200, Y - 18)) == (0x5a, 0xa9, 0xe6) and jm.getpixel((X + 200, Y - 18)) == (0x20, 0xa0, 0x96)); d.ok("設定が残る (色)", conf() == "text 2\ncolor 1\nwas 1")
        d.keys("alt-f4"); time.sleep(.5); d.shot("t-jp"); d.same("日本語のファイル名"); d.ok("サーバーは動いている", d.stat()[2] == 1)
    except Exception as e: d.o.append(d.why(e))
    finally: v.close()
    return "== 文字\n   " + "\n   ".join(d.o)
def settings():
    """設定画面: 高コントラスト、大きいポインター、キーボードだけの操作、確かめてから行う操作"""
    d = Desk(); c = d.c; v = d.v
    try:
        d.start(); v.run("printf 'text 2\\ncolor 1\\nwas 1\\n' > /home/.desktop; settings &"); d.wait(lambda: d.stat()[2] == 2); time.sleep(.8); X, Y = win(d.shot("w")); at = lambda x, y: (c.click(X + x, Y + y), time.sleep(.3)); px = lambda im, x, y: im.getpixel((X + x, Y + y)); conf = lambda: v.run("cat /home/.desktop")
        at(60, 110); at(590, 83); d.same("高コントラスト"); d.shot("hc"); d.ok("   残る", conf() == "text 2\ncolor 2\nwas 1"); at(590, 149); d.same("大きいポインター"); d.shot("hc-big"); d.ok("   残る", "pointer 1" in conf()); c.ptr(X + 300, Y + 380); d.same("   動かした跡"); at(590, 149); at(590, 83); d.ok("   切ると前の色に戻る", conf() == "text 2\ncolor 1\nwas 1")
        at(60, 150); at(578, 83); d.ok("配列を US に", v.run("cat /dev/keymap") == "us"); d.keys("alt-f4"); time.sleep(.4); v.run("keymap us; settings keyboard & sleep 1"); k = d.shot("k"); X, Y = win(k); q = (px(k, 420, 83), px(k, 534, 83)); d.ok("開き直しても US が選択中", q == ((0x3a, 0x44, 0x59), (0x6e, 0xdc, 0xcd)), q); v.run("keymap jp"); at(60, 70); at(472, 83); d.same("青に戻す"); d.ok("   残る", conf() == "text 2\ncolor 0")
        # マウスを使わずに: Tab で Accessibility まで進んで開き、High contrast を入れて、切る
        at(60, 70); d.keys("tab"); d.keys("shift-tab"); d.keys("down"); d.keys("up"); d.keys("down"); time.sleep(.2); d.shot("kb"); d.same("キーで移る枠"); d.keys("ret"); time.sleep(.3); d.keys("right"); time.sleep(.2); d.shot("kb2"); d.same("   ページの中へ"); d.keys("spc"); time.sleep(.4); d.ok("キーだけで高コントラスト", "color 2" in conf(), conf()); d.keys("spc"); time.sleep(.3); d.ok("   もう一度で戻る", "color 0" in conf(), conf()); d.keys("left"); d.keys("up"); d.keys("ret"); time.sleep(.3); d.same("   左矢印でジャンルへ戻る"); d.keys("shift-tab"); d.same("   Shift+Tab")
        at(60, 190); at(480, 83); d.ok("Startup: デスクトップ", v.run("cat /etc/start") == "desktop"); d.shot("set-start"); at(576, 83); d.ok("   シェル", v.run("cat /etc/start") == "shell"); d.same("   表示"); v.run("rm /etc/start"); at(60, 310); at(276, 130); d.wait(lambda: 0, 2); d.shot("set-online"); d.same("Check online (回線なし)")
        at(140, 435); v.run("echo x > /etc/zz"); at(60, 270); at(304, 232); d.shot("set-sure"); d.ok("元に戻す前に聞く", "zz" in v.run("cat /dev/changes") and d.stat()[2] == 2); d.same("確かめの表示"); at(460, 232); d.same("やめる")
        d.ok("記録に誤りなし", v.run("cat /tmp/desk.log") == "")
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    return "== 設定画面\n   " + "\n   ".join(d.o)

def card(dev, extra, name):
    """画面カードとマウスの種類を変えて、起動・移動・終了だけ確かめる"""
    d = Desk(dev, extra=extra); c = d.c
    try:
        d.start(); d.ok("起動", d.stat()[2] == 1); d.same("起動直後"); c.ptr(400, 300); a = d.shot("m1"); c.ptr(430, 320); c.ptr(460, 340); b = d.shot("m2"); d.ok("マウスで画面が動く", ImageChops.difference(a, b).getbbox() is not None); c.drag(300, 32, 200, 120); d.same("移動の後"); d.keys("alt-f4"); d.ok("閉じる", d.wait(lambda: d.stat()[2] == 0)); d.shot(name)
    except Exception as e: d.o.append(d.why(e))
    finally: d.v.close()
    return f"== {name}\n   " + "\n   ".join(d.o)
if __name__ == "__main__":
    n = next((int(a[7:]) for a in sys.argv if a.startswith("--fuzz=")), 15); pick = [a for a in sys.argv[1:] if a[0] != "-"]
    T = {"basic": (basic,), "robust": (robust,), "text": (text,), "settings": (settings,), "vga": (card, "VGA", (), "vga"), "ps2": (card, "bochs-display", ("-machine", "pc,vmport=off"), "ps2"), "fuzz1": (fuzz, 1, n), "fuzz2": (fuzz, 2, n)}
    with cf.ThreadPoolExecutor(2) as ex:
        for f in [ex.submit(*T[k]) for k in (pick or T)]: print(f.result(), flush=True)
