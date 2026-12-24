"""VirtualBox の VM を今の build/lamella.img に入れ替える。/home は引き継ぎ、古いディスクは消さずに残す。  python tools/vboxupdate.py [VM 名]"""
import os, pathlib, re, struct, subprocess, sys, tempfile, time
R = pathlib.Path(__file__).resolve().parent.parent
VB = pathlib.Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Oracle/VirtualBox/VBoxManage.exe"
NEW, OLD = "Lamella", "KasaneOS"   # OLD: 改名前に作った VM
def vb(*a):
    r = subprocess.run([str(VB), *map(str, a)], capture_output=True, text=True, errors="replace")
    if r.returncode: sys.exit(f"失敗 ({a[0]}): {r.stderr.strip()}")
    return r.stdout
def area(f):   # 保存領域の (開始, 大きさ)。stage2 の先頭に書いてある
    f.seek(512 + 4 + 20); lba, n = struct.unpack("<II", f.read(8)); return lba * 512, n * 512
def update(name):
    info = vb("showvminfo", name, "--machinereadable")
    if re.search(r'VMState="(\w+)"', info)[1] not in ("poweroff", "aborted"): sys.exit(f"{name} が動いています。Lamella で poweroff と打ってから、もう一度実行してください。")
    m = re.search(r'^"(.+)-(\d+)-(\d+)"="(.+\.vdi)"', info, re.M | re.I)
    if not m: sys.exit("VDI ディスクが見つかりません")
    ctl, port, dev, old = m[1], m[2], m[3], pathlib.Path(m[4].replace("\\\\", "\\")); new = old.with_name(time.strftime("lamella-%Y%m%d-%H%M%S.vdi"))
    with tempfile.TemporaryDirectory(dir=R / "build") as t:
        t = pathlib.Path(t); vb("internalcommands", "converttoraw", old, t / "old.img"); img = bytearray((R / "build/lamella.img").read_bytes())
        with open(t / "old.img", "rb") as f, open(R / "build/lamella.img", "rb") as g:
            (a, n), (b, k) = area(f), area(g)
            if n != k or a + n > (t / "old.img").stat().st_size: sys.exit("保存領域の形が違うので引き継げません。何も変更していません。")
            f.seek(a); d = f.read(n)
        img[b:b + n] = d; (t / "new.img").write_bytes(img); vb("convertfromraw", t / "new.img", new, "--format", "VDI")
    vb("modifyvm", name, "--usb-xhci", "on")   # USB メモリからの更新に使う
    if 'nic1="none"' in vb("showvminfo", name, "--machinereadable"): vb("modifyvm", name, "--nic1", "nat", "--nictype1", "82540EM", "--cableconnected1", "on"); print("ネットワーク (NAT) を使えるようにしました。")   # ネットからの更新に使う
    vb("storageattach", name, "--storagectl", ctl, "--port", port, "--device", dev, "--type", "hdd", "--medium", new)
    print(f"{name} を新しい版にしました (/home は引き継ぎ)。\n古いディスク {old.name} は、VM のフォルダーに残してあります。")
    if name == OLD: vb("modifyvm", name, "--name", NEW); print(f"VM の名前を {OLD} から {NEW} に変えました。")
if __name__ == "__main__":
    have = vb("list", "vms"); update(sys.argv[1] if len(sys.argv) > 1 else OLD if f'"{NEW}"' not in have and f'"{OLD}"' in have else NEW)
