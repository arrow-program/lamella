"""Several processor cores, AVX and shared memory: python tests/smp.py [cores[:machine] ...]   Needs build.py --test"""
import re, sys, time, concurrent.futures as cf
from vm import VM, R
UEFI = ("-drive", f"if=pflash,unit=0,format=raw,readonly=on,file={R / 'tools/qemu/share/edk2-x86_64-code.fd'}")
def machine(n, cpu):
    if cpu.startswith("vbox"):
        from vbox import Box; return Box("vmsvga", R / "build/test.img", 1024, ("--cpus", str(n), "--chipset", "ich9" if "efi" in cpu else "piix3", "--firmware", "efi64" if "efi" in cpu else "bios"), "sata" if "efi" in cpu else "ide")
    if cpu.startswith("uefi"): return VM(None, 256, extra=(*UEFI, "-M", "q35,pit=off" if "nopit" in cpu else "q35", "-accel", "tcg,thread=multi", "-smp", str(n), "-cpu", "max"))   # nopit: only the timers inside the cores
    return VM(None, 256, extra=("-accel", "tcg,thread=multi", "-smp", str(n), "-cpu", cpu))
def one(k):
    n, cpu = k; o = []; t = time.time(); v = machine(n, cpu)
    def ok(m, g, i=""): o.append(("   ok   " if g else "   NG   ") + m + (f"  {i}" if i != "" else ""))
    try:
        v.boot(60); r = v.run("grep -c ^processor /proc/cpuinfo", 20).strip(); m = n - ("is kept free" in v.out); ok("cores", r == str(m) and (m == n or cpu.startswith("vbox")), r + (", one is kept free because of Hyper-V" if m < n else "")); r = v.run(f"smptest {m}", 100); ok("smptest", r.strip().endswith("0 failures") and "NG" not in r, r if "NG" in r or "0 failures" not in r else f"{r.count('ok  ')} checks")
        ok("AVX is there only if the CPU has it", ("no AVX" in r) == (cpu == "qemu64"), "no AVX" if "no AVX" in r else "AVX")
        r = v.run("for k in 1 2 3 4; do (j=0; while [ $j -lt 40 ]; do echo $j | cat > /tmp/f$k; j=$((j+1)); done) & done; wait; cat /tmp/f1 /tmp/f2 /tmp/f3 /tmp/f4", 60).split(); ok("many programs at the same time", r[-4:] == ["39"] * 4, r[-4:])
        r = v.run("sleep 100 & kill $!; wait; (while :; do :; done) & P=$!; sleep 0.3; kill -STOP $P; sleep 0.3; grep State /proc/$P/status; kill -CONT $P; kill -9 $P; wait; echo gone", 20); ok("stop and end a program on another core", "gone" in r and "T" in r, "" if "gone" in r else r)
        for k in range(n + 1): v.run("while :; do :; done & H=\"$H $!\"", 10)   # more programs that never stop than there are cores
        for k in range(3):
            t0 = time.time(); r = [float(x.split()[0]) for x in v.run("cat /proc/uptime; sleep 1; cat /proc/uptime", 15).split("\n") if re.match(r"\d+\.\d+ ", x)]; ok("the time goes on while every core is busy", time.time() - t0 < 4 and .9 < r[1] - r[0] < 1.5, f"{time.time() - t0:.1f} s, inside {r[1] - r[0]:.2f} s")
        r = v.run("kill -9 1 $H; wait; ps > /tmp/ps; grep -c ' R .*sh' /tmp/ps", 20); ok("they end, and init stays", r.strip().endswith("0"), r)
        for k in range(3) if cpu.startswith("vbox") else ():   # after a restart, VirtualBox puts only the counter of the first core back to 0
            v.send("reboot\n"); v.pos = len(v.out); v.until("memory:", 60); v.until(r"lamella.{0,20}:.{0,30}# (\x1b\[K)?", 40); time.sleep(.5)
            u = [float(x) for x in re.findall(r"^(\d+\.\d\d) 0", v.run("for i in $(seq 1 16); do cat /proc/uptime & done; wait; sleep 1", 15), re.M)]; ok(f"restart {k + 1}: the cores agree on the time", len(u) == 16 and max(u) - min(u) < .5, f"{min(u)} to {max(u)}")
        v.send("sync; poweroff\n")
        if hasattr(v, "p"): v.p.wait(30)
        else:
            e = time.time() + 20
            while v.state() != "poweroff" and time.time() < e: time.sleep(.5)
        ok("turns off", hasattr(v, "p") or v.state() == "poweroff")
    except Exception as e: o.append("   NG exception " + str(e)[-900:])
    finally: v.close()
    return f"== {n} cores, {cpu}  {time.time() - t:.0f} s\n" + "\n".join(o)
if __name__ == "__main__":
    jobs = [(int(a.split(":")[0]), a.split(":")[1] if ":" in a else "max") for a in sys.argv[1:]] or [(1, "qemu64"), (2, "max"), (4, "max"), (8, "qemu64"), (4, "uefi"), (4, "uefi-nopit"), (8, "vbox"), (8, "vbox-efi")]; bad = 0
    with cf.ThreadPoolExecutor(2) as ex:
        for r in ex.map(one, jobs): print(r, flush=True); bad |= "NG" in r
    sys.exit(bad)
