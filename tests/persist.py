"""保存・キーボード・画面・大きさの試験"""
import time, sys, pathlib, shutil, tempfile
from vm import VM, R
def ck(n, c, x=""): print("ok  " if c else "NG  ", n, x); return not c
bad = 0; d = pathlib.Path(tempfile.mkdtemp()); img = d / "p.img"; shutil.copy(R / "build/lamella.img", img)
v = VM(img, 64, copy=False)
try:
    v.boot(); print("起動時間 %.2f 秒 (64MB)" % v.boot_time); print(v.run("free")); print(v.run("ps"))
    v.run("mkdir -p /home/a/b; echo keep > /home/a/b/c; ln -s a/b/c /home/l; seq 1 100000 > /home/big; chmod 755 /home/a/b/c; sha256sum /home/big > /home/sum")
    for k in "e c h o spc k e y shift-2 minus ctrl-c".split(): v.mon("sendkey " + k)
    v.shot(R / "build/shot.png"); bad += ck("キーボード (JIS 配列)", 'key"-' in v.run("true") + v.out[-600:])
    v.send("edit /home/note\n"); time.sleep(.6); v.send("hello\rworld\x13"); time.sleep(.5); v.send("\x11"); time.sleep(.5); v.pos = len(v.out); bad += ck("エディタ", (r := v.run("cat /home/note")).endswith("hello\nworld"), repr(r[-20:]))
    v.send("poweroff\n"); v.p.wait(15); bad += ck("電源オフ", True); v.close()
    v = VM(img, 64, copy=False); v.boot(); r = v.run("cd /home; cat l note; sha256sum /home/big | cmp - sum && echo same; ls -l a/b/c; cd"); bad += ck("/home の復元", r.startswith("keep\nhello\nworld\nsame\n-rwxr-xr-x"), r)
    v.run("echo second > /home/a/b/c; sync"); v.close()
    b = bytearray(img.read_bytes()); import struct; o, n = struct.unpack_from("<II", b, 512 + 24)
    s = [struct.unpack_from("<Q", b, (o + i * (n // 2)) * 512 + 8)[0] for i in (0, 1)]; new = s.index(max(s)); b[(o + new * (n // 2) + 1) * 512 + 5] ^= 255; img.write_bytes(b)
    v = VM(img, 64, copy=False); v.boot(); bad += ck("壊れた保存データから 1 つ前へ復帰", (r := v.run("cat /home/a/b/c")) == "keep", repr(r))
except Exception as e: print("NG", e); bad += 1
finally: v.close(); shutil.rmtree(d, ignore_errors=True)
sys.exit(bool(bad))
