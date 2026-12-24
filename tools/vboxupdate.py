"""Replaces the system of a VirtualBox VM with the current build/lamella.img. Saved files are kept, and the old disk is not deleted.  python tools/vboxupdate.py [VM name]"""
import os, pathlib, re, struct, subprocess, sys, time
import vdi
R = pathlib.Path(__file__).resolve().parent.parent
VB = pathlib.Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Oracle/VirtualBox/VBoxManage.exe"
BIG = 8192   # size of the disk (MB)
NEW, OLD = "Lamella", "KasaneOS"   # OLD: a VM made before the new name
def vb(*a):
    r = subprocess.run([str(VB), *map(str, a)], capture_output=True, text=True, errors="replace")
    if r.returncode: sys.exit(f"failed ({a[0]}): {r.stderr.strip()}")
    return r.stdout
def area(f):   # (start, size) of the area for saved files. Written at the start of stage2
    f.seek(512 + 4 + 20); lba, n = struct.unpack("<II", f.read(8)); return lba * 512, n * 512
def update(name):
    info = vb("showvminfo", name, "--machinereadable")
    if re.search(r'VMState="(\w+)"', info)[1] not in ("poweroff", "aborted"): sys.exit(f"{name} is running. Type poweroff in Lamella and run this again.")
    m = re.search(r'^"(.+)-(\d+)-(\d+)"="(.+\.vdi)"', info, re.M | re.I)
    if not m: sys.exit("No VDI disk was found")
    ctl, port, dev, old = m[1], m[2], m[3], pathlib.Path(m[4].replace("\\\\", "\\")); new = old.with_name(time.strftime("lamella-%Y%m%d-%H%M%S.vdi"))
    vb("clonemedium", "disk", old, new, "--format", "VDI"); new_ = (R / "build/lamella.img").read_bytes(); why = None
    if int(re.search(r"Capacity:\s+(\d+) MBytes", vb("showmediuminfo", "disk", new))[1]) < BIG: vb("modifymedium", "disk", new, "--resize", BIG); print(f"The disk can now grow to {BIG // 1024}GB (it only takes up what is really used).")   # room for what apt installs
    with vdi.VDI(new) as f, open(R / "build/lamella.img", "rb") as g:
        (a, n), (b, k), size = area(f), area(g), f.size; f.seek(64 * 512); sup = f.read(8192); saved = b"LAMFS1" in (sup[:6], sup[4096:4102])   # saved: the current format (kernel/disk.c)
        if not saved and n == k and a != b and a + n <= size and b + n <= size: f.seek(a); d = f.read(n); f.seek(b); f.write(d)   # layout before there were slots: only /home moves to its new place
        elif not saved and (a, n) != (b, k): why = "The area for saved files has another layout, so it cannot be kept. Nothing was changed."
        if not why:
            if not saved: f.seek(64 * 512); f.write(bytes(17 * 512))
            f.seek(0); f.write(new_[:58 * 512]); f.seek(2048 * 512); f.write(new_[2048 * 512:b])   # replace only the boot part and the system
    if why: vb("closemedium", "disk", new, "--delete"); sys.exit(why)
    vb("modifyvm", name, "--usb-xhci", "on")   # used for updates from a USB stick
    if 'graphicscontroller="vboxvga"' in info: vb("modifyvm", name, "--graphicscontroller", "vmsvga", "--vram", "32"); print("Changed the graphics card from VBoxVGA to VMSVGA. A VBoxVGA window shows at most 50 pictures a second (to change it back: settings of the VM → Display → Graphics Controller).")
    if 'nic1="none"' in vb("showvminfo", name, "--machinereadable"): vb("modifyvm", name, "--nic1", "nat", "--nictype1", "82540EM", "--cableconnected1", "on"); print("The network (NAT) is now on.")   # used for updates from the internet
    vb("storageattach", name, "--storagectl", ctl, "--port", port, "--device", dev, "--type", "hdd", "--medium", new)
    print(f"{name} has the new version now (saved files were kept).\nThe old disk {old.name} is still in the folder of the VM.")
    if name == OLD: vb("modifyvm", name, "--name", NEW); print(f"Renamed the VM from {OLD} to {NEW}.")
if __name__ == "__main__":
    have = vb("list", "vms"); update(sys.argv[1] if len(sys.argv) > 1 else OLD if f'"{NEW}"' not in have and f'"{OLD}"' in have else NEW)
