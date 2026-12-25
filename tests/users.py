"""Users and permissions: python tests/users.py [perm|login]   Runs both groups in parallel"""
import re, sys, time, concurrent.futures as cf
from vm import VM
BAD = []
def check(o, name, ok, got=""):
    o.append(f"{'ok  ' if ok else 'NG  '} {name}" + ("" if ok else f"\n     got: {str(got)[:500]!r}")); ok or BAD.append(name)
def table(v, o, rows):
    for cmd, want in rows:
        g = v.run(cmd, 20) if "\n" in cmd or cmd.rstrip().endswith("&") else v.run1(cmd, 20); f = (lambda x: bool(want.search(x))) if hasattr(want, "search") else (lambda x: x.replace("\n", "") == want.replace("\n", ""))
        check(o, cmd[:110], f(g) or f(re.sub(r"\n+", "\n", g)), g)   # the echo of the next line may end up inside the output and break a line of it
R = re.compile
def perm():
    v = VM(); o = []
    try:
        v.boot(); v.run("echo old > /home/letter; mkdir /home/dir; echo in > /home/dir/f")
        table(v, o, [
            ("id", "uid=0(root) gid=0(root) groups=0(root)"), ("users", R("only root")), ("sudo echo hi", "hi"),
            ("printf 'secret one\\n' | useradd --stdin alice", R("alice was added.*now belong", re.S)), ("printf 'two\\n' | useradd --stdin --name 'Bob B' bob", "bob was added."), ("useradd --no-password carl", "carl was added."),
            ("useradd --no-password bob; useradd --no-password Bad; useradd --no-password sudo", R("already used.*small letters.*used by the system", re.S)),
            ("grep -c '^alice:\\$6\\$' /etc/shadow; ls -l /etc/shadow", R(r"1\n-rw------- .*root +root")), ("ls -l /home/alice/letter; ls /home; cat /home/alice/dir/f", R(r"alice +alice.*alice  bob  carl\s+in", re.S)),
            ("su alice -c id", "uid=1000(alice) gid=1000(alice) groups=1000(alice),27(sudo)"), ("su bob -c id", "uid=1001(bob) gid=1001(bob) groups=1001(bob)"), ("id bob", "uid=1001(bob) gid=1001(bob) groups=1001(bob)")])
        B = lambda c: "su bob -c '" + c + "' 2>&1"; no = R("ermission denied|not permitted|annot")
        table(v, o, [
            (B("cat /etc/shadow"), no), (B("echo x > /etc/passwd"), no), (B("ls /home/alice"), no), (B("cat /home/alice/letter"), no), (B("rm /home/alice/letter"), no), (B("rm /etc/motd"), no), (B("mv /etc/motd /tmp/m"), no), (B("mkdir /x"), no), (B("ln -s a /etc/x"), no),
            (B("cd; pwd; echo mine > f; cat f; ls -l f"), R(r"^/home/bob\nmine\n-rw-r--r-- .*bob +bob")), (B("chmod 777 /etc/motd"), no), (B("chown bob /etc/motd"), no), (B("cd; chown root f"), no), (B("kill 1"), no), (B("kill -9 1; echo $?"), R("not permitted")),
            (B("cat /dev/hda | head -c 4"), no), (B("echo reset > /dev/disk"), no), (B("echo try > /dev/boot"), no), (B("date -s 2001-01-01; echo x > /dev/slot"), no), (B("poweroff; echo still"), R("still$")), (B("useradd x"), R("only root")), (B("apt install x"), R("sudo apt")), (B("startup desktop"), R("cannot write")),
            ("echo r > /tmp/root; chmod 600 /tmp/root; " + B("cat /tmp/root; rm /tmp/root; echo a > /tmp/bobs"), no), ("su carl -c 'rm -f /tmp/bobs' 2>&1; ls /tmp/bobs", R("not permitted.*/tmp/bobs", re.S)),
            (B("ln -s /etc/passwd /tmp/trap"), ""), ("cat /tmp/trap 2>&1", R("ermission denied")), (B("cat /tmp/trap | head -n 1"), "root:x:0:0:root:/root:/bin/sh"),
            ("cp /bin/sh /home/bob/rs; chmod 4755 /home/bob/rs; ls -l /home/bob/rs; chown bob /home/bob/rs; ls -l /home/bob/rs", R("^-rwsr-xr-x.*\n-rwxr-xr-x")),
            ("chmod u+s /home/bob/rs; chmod g+w /home/bob/rs; ls -l /home/bob/rs", R("^-rwsrwxr-x")), ("su carl -c '/home/bob/rs -c id' 2>&1", no), ("chmod 755 /home/bob; su carl -c '/linux/busybox id -u; cp /linux/busybox /tmp/bb; /home/bob/rs -c whoami'", "1002\nbob"),
            (B("mkdir -p /tmp/s; chmod 2775 /tmp/s; touch /tmp/s/q; ls -l /tmp/s/q"), R("bob +bob")), (B("sudo id"), R("bob is not an administrator")), ("su carl -c 'sudo id'", R("not an administrator")),
            (B("echo wrong | sudo -S id"), R("not an administrator")), ("su alice -c 'echo wrong | sudo -S id; echo secret one | sudo -S id; sudo -n id'", R(r"wrong password\nuid=0\(root\).*a password is needed", re.S)),
            ("su alice -c 'export LD_PRELOAD=/tmp/x FOO=1; echo secret one | sudo -S BAR=2 env' | grep -c 'LD_PRELOAD\\|FOO'", "0"), ("su alice -c 'echo secret one | sudo -S -u bob id -u'", "1001"), ("su alice -c 'cat /proc/self/status' | grep Uid", R("1000\\s+1000\\s+1000\\s+1000")),
            ("usermod --admin carl; su carl -c 'sudo whoami'", "root"), ("usermod --no-admin carl; su carl -c 'sudo whoami' 2>&1", R("not an")), ("usermod --no-admin alice 2>&1", R("only administrator")), ("userdel alice 2>&1", R("only administrator")), ("userdel --home carl; sleep 0.3; ls /home; id carl 2>&1", R("alice  bob  \n.*no such user", re.S)),
            ("cat /etc/group", R("sudo:x:27:alice\n"))])
        h = re.search(r"alice:(\$6\$([^$]+)\$[^:]+)", v.run("cat /etc/shadow")); import subprocess
        try: w = subprocess.run(["openssl", "passwd", "-6", "-salt", h[2], "secret one"], capture_output=True, text=True).stdout.strip(); check(o, "the hash is the same as in glibc", w == h[1], (w, h[1]))
        except FileNotFoundError: o.append("     (openssl is not here: hash not compared)")
        from datetime import datetime as D, timezone as Z; s = lambda *a: int(D(*a, tzinfo=Z.utc).timestamp())
        for rule, u, want in (("EST5EDT,M3.2.0,M11.1.0", s(2026, 3, 8, 6, 59), "2026-03-08 01:59"), ("EST5EDT,M3.2.0,M11.1.0", s(2026, 3, 8, 7), "2026-03-08 03:00"), ("EST5EDT,M3.2.0,M11.1.0", s(2026, 11, 1, 5, 59), "2026-11-01 01:59"), ("EST5EDT,M3.2.0,M11.1.0", s(2026, 11, 1, 6), "2026-11-01 01:00"), ("CET-1CEST,M3.5.0,M10.5.0/3", s(2026, 3, 29, 1), "2026-03-29 03:00"), ("CET-1CEST,M3.5.0,M10.5.0/3", s(2026, 10, 25, 1), "2026-10-25 02:00"),
                ("AEST-10AEDT,M10.1.0,M4.1.0/3", s(2026, 4, 4, 15, 59), "2026-04-05 02:59"), ("AEST-10AEDT,M10.1.0,M4.1.0/3", s(2026, 4, 4, 16), "2026-04-05 02:00"), ("AEST-10AEDT,M10.1.0,M4.1.0/3", s(2026, 12, 31, 13), "2027-01-01 00:00"), ("IST-5:30", s(2026, 1, 1), "2026-01-01 05:30"), ("<-03>3", s(2026, 1, 1), "2025-12-31 21:00"), ("HST10", s(2026, 1, 1), "2025-12-31 14:00"), ("JST-9", s(2026, 1, 1), "2026-01-01 09:00")):
            g = v.run(f"echo '{rule}' > /etc/TZ; /linux/busybox touch -d @{u} /tmp/tz; ls -l /tmp/tz"); check(o, f"time zone {rule} {want}", want in g, g)
        table(v, o, [("hostname box-1; hostname; cat /etc/hosts | head -n 1", R("box-1\n127.0.0.1\tlocalhost box-1")), ("hostname lamella; su bob -c 'hostname x' 2>&1", R("only root")), ("hostname Bad_Name 2>&1", R("use a-z"))])
    except Exception as e: check(o, "perm: " + str(e)[-700:], False)
    finally: v.close()
    return o
def login():
    v = VM(); o = []; P = r"lamella.{0,20}:.{0,30}[#$] (\x1b\[K)?"
    def sign(n, p, t=20): v.until("Name: ", t); v.send(n + "\n"); p and (v.until("Password: "), v.send(p + "\n"))
    def user(cmd): v.send(cmd + "\necho @@''E\n"); r = v.until("@@E", 15); v.until(r"[#$] (\x1b\[K)?", 5); return r
    try:
        v.boot(); v.run("printf 'pw1\\n' | useradd --stdin ann; printf 'pw2\\n' | useradd --stdin ben; sync")
        v.send("exit\n"); sign("ann", "nope"); v.until("wrong"); sign("nobody2", "x"); v.until("wrong"); sign("ann", "pw1"); v.until(P); g = user("id; pwd; echo $HOME $USER"); check(o, "sign in as ann", "uid=1000(ann)" in g and "/home/ann ann" in g, g)
        v.send("sudo id\n"); v.until("Password for ann: "); v.send("bad\n"); v.until("wrong password.*Password for ann: "); v.send("pw1\n"); g = v.until(r"[#$] (\x1b\[K)?"); check(o, "sudo asks, and the password does not show", "uid=0(root)" in g and "pw1" not in g, g)
        g = user("sudo whoami"); check(o, "sudo remembers for a while", "root" in g and "Password" not in g, g); g = user("sudo -k; sudo -n whoami"); check(o, "sudo -k forgets", "needed" in g, g)
        v.send("passwd\n"); v.until("Password for ann: "); v.send("pw1\n"); v.until("New password: "); v.send("neu\n"); v.until("Again: "); v.send("neu\n"); g = v.until(r"[#$] (\x1b\[K)?"); check(o, "passwd", "was changed" in g, g)
        user("sleep 500 &"); v.send("exit\n"); sign("ann", "pw1"); v.until("wrong"); sign("ann", "neu"); v.until(P); g = user("ps | grep -c 'sleep 50[0]'"); check(o, "the new password works, nothing was left running", "\n0" in g.replace("\r", ""), g)
        v.send("sudo usermod --auto ben\n"); v.until("Password for ann: "); v.send("neu\n"); v.until(r"[#$] (\x1b\[K)?"); g = user("cat /etc/login; sync"); check(o, "auto is set", "auto ben" in g, g)
        img = v.img; v.send("exit\n"); v.until("Name: ")
        w = VM(img); old, v = v, w; old.close(); v.until(P, 30); g = user("id -u; ls -l /home"); check(o, "after a restart ben is signed in, owners are kept", re.search(r"1001.*ann +ann.*ben +ben", g, re.S), g)
        v.send("exit\n"); sign("ann", "neu"); v.until(P); g = user("whoami"); check(o, "after signing out, someone else can come in", "ann" in g, g)
    except Exception as e: check(o, "login: " + str(e)[-700:], False)
    finally: v.close()
    return o
if __name__ == "__main__":
    T = {"perm": perm, "login": login}; n = sys.argv[1:] or list(T)
    with cf.ThreadPoolExecutor(2) as ex:
        for k, r in zip(n, ex.map(lambda k: T[k](), n)): print(f"== {k}: {sum(x.startswith('ok') for x in r)} passed"); print("\n".join(x for x in r if not x.startswith("ok") or "-v" in sys.argv))
    print("NG:", len(BAD)); sys.exit(bool(BAD))
