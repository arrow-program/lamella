"""Automatic tests: python tests/run.py   Starts one VM for each group, in parallel"""
import sys, re, time, concurrent.futures as cf
from vm import VM
B = "/linux/busybox"
G = {
"shell": [
 ("echo a b  'c  d' \"e$((1+2*3))\"", "a b c  d e7"), ("X=5; echo $X ${Y:-none} ${#X}", "5 none 1"), ("for i in 1 2 3; do echo -n $i; done; echo", "123"),
 ("i=0; while [ $i -lt 5 ]; do i=$((i+1)); if [ $i = 3 ]; then continue; fi; echo -n $i; done; echo", "1245"),
 ("f() { echo \"arg=$1 n=$#\"; return 3; }; f x y; echo $?", "arg=x n=2\n3"), ("case abc in x*) echo no;; a*) echo yes;; esac", "yes"),
 ("echo $(echo in; echo ner) | tr a-z A-Z", "IN NER"), ("false || echo or; true && echo and", "or\nand"), ("(cd /tmp; pwd); pwd", "/tmp\n/home"),
 ("echo hello > /tmp/a; cat < /tmp/a; echo more >> /tmp/a; wc -l /tmp/a", re.compile(r"hello\n\s+2 /tmp/a")), ("nosuchcmd", re.compile("not found")),
 ("ls /nonexist 2>/dev/null; echo $?", "1"), ("cd /tmp; touch g1 g2; echo g*; cd", "g1 g2"), ("F=a.tar.gz; echo ${F%.*} ${F%%.*} ${F#*.} ${F##*.}", "a.tar a tar.gz gz"),
 ("if ! false; then echo T; else echo F; fi", "T"), ("sleep 5 & kill $!; wait; echo ok", re.compile("ok"))],
"files": [
 ("mkdir -p /tmp/d/e/f; echo x > /tmp/d/e/f/g; find /tmp/d -type f", "/tmp/d/e/f/g"), ("cp -r /tmp/d /tmp/d2; cat /tmp/d2/e/f/g", "x"), ("mv /tmp/d2 /tmp/d3; ls /tmp/d3", "e"),
 ("rm -r /tmp/d3; ls /tmp", "d"), ("ln -s /tmp/d/e/f/g /tmp/l; cat /tmp/l; readlink /tmp/l 2>/dev/null; ls -l /tmp/l", re.compile("x\n.*-> /tmp/d/e/f/g", re.S)),
 ("seq 1 10 | sort -nr | head -n 3", "10\n9\n8"), ("seq 1 100 | tail -n 2", "99\n100"), ("printf 'a:b:c\\nd:e:f\\n' | cut -d: -f2,3", "b:c\ne:f"), ("printf 'b\\na\\nb\\n' | sort | uniq -c", "1 a\n      2 b"),
 ("printf 'foo1\\nbar\\nfoo22\\n' | grep -nE 'o[0-9]+$'", "1:foo1\n3:foo22"), ("echo hello world | sed 's/o/0/g'", "hell0 w0rld"), ("printf 'sse2\\npni\\na+b\\n(x)\\n' | grep 'sse3\\|pni\\|a+\\|(x)'", "pni\na+b\n(x)"), ("printf 'abab\\nabc\\nfoofoo\\n' | grep -E '^(ab|foo){2}$'", "abab\nfoofoo"), ("echo 2024-12-25 | sed 's/\\([0-9]*\\)-\\(..\\)/\\2.\\1/'; echo aXbX | sed -E 's/(a|b)X/<\\1>/g'", "12.2024-25\n<a><b>"), ("echo abcabd | grep -c '\\(ab\\).*\\1d'; echo x | grep -E '(a|b*)y?x'; echo hi | grep -q '^\\(ha\\|ho\\)'; echo $?", "1\nx\n1"),
 ("printf abc | sha256sum", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  -"),
 ("calc '(1+2)*3/4 + 2^10'", "1026.25"), ("calc 'sqrt 2'", "1.41421356237"), ("echo ABC | hexdump", re.compile("41 42 43 0a")), ("rm -r /tmp/d; ls /proc/self/", re.compile("cmdline")), ("cat /proc/uptime", re.compile(r"\d+\.\d\d"))],
"linux": [
 (f"{B} echo hi", "hi"), (f"{B} uname -a", re.compile("Linux lamella")), (f"{B} sh -c 'for i in 1 2 3; do echo $i; done | wc -l'", "3"), (f"seq 1 5 | {B} awk '{{s+=$1}} END {{print s*1.5}}'", "22.5"),
 (f"echo hello | {B} sed -E 's/(l+)/<\\1>/'", "he<ll>o"), (f"{B} seq 1 2000 | {B} gzip | {B} gunzip | {B} md5sum", re.compile("[0-9a-f]{32}")), (f"cd /tmp; mkdir t; echo z > t/z; {B} tar cf t.tar t; rm -r t; {B} tar xf t.tar; cat t/z; cd", "z"),
 (f"{B} find /etc -name 'pass*'", "/etc/passwd"), (f"{B} ps", re.compile("init")), (f"{B} free", re.compile("Mem:")), (f"{B} df /", re.compile("lamfs")), (f"{B} ls -la /", re.compile("linux")), (f"echo '2^64' | {B} bc", "18446744073709551616"),
 (f"{B} dd if=/dev/zero of=/tmp/z bs=1M count=8 2>/dev/null; {B} stat -c %s /tmp/z; rm /tmp/z", "8388608"), (f"{B} sh -c 'trap \"echo got\" USR1; kill -USR1 $$; echo end'", "got\nend"), (f"{B} timeout 1 sleep 9; echo $?", "143"),
 (f"{B} mkfifo /tmp/ff; echo $?", None), (f"{B} date -u +%Y", re.compile("20[2-9][0-9]")), (f"{B} vi --help 2>&1 | head -n 1", re.compile("BusyBox"))],
"stress": [
 ("cat > /tmp/s.sh <<'EOF'\ni=0\nwhile [ $i -lt 60 ]; do (echo $i | cat | wc -c >/dev/null); i=$((i+1)); done\necho done\nEOF\nfree | tail -n 1 >/dev/null; sh /tmp/s.sh", re.compile("done$")),
 (f"M() {{ free > /tmp/m; {B} awk '/Mem/{{print int($3)}}' /tmp/m; }}; a=$(M); sh /tmp/s.sh >/dev/null; sh /tmp/s.sh >/dev/null; b=$(M); [ $((b-a)) -lt 64 ] && echo noleak || echo leak $a $b", "noleak"),
 (f"{B} dd if=/dev/zero of=/tmp/big bs=1M count=500 2>&1 | grep -c -i 'space'; rm /tmp/big; echo alive", re.compile("alive")),
 (f"{B} sh -c 'kill -SEGV $$'; echo $?", re.compile("139$")), ("/linux/busybox awk 'BEGIN{x=\"a\"; while(1) x=x x}' >/dev/null 2>&1; echo alive", re.compile("alive$")),
 ("yes | head -n 1", "y"), ("cat /dev/zero | head -c 3 | wc -c", "3"), ("sleep 1 & sleep 1 & wait; echo both", re.compile("both$")), ("sh -c \"sleep 77 & sleep 0.2; kill \\$!; sleep 0.2; ps | grep -v ' Z ' | grep -c 'sleep 7[7]'\"", "0"), ("ps > /tmp/ps; grep -c ' Z ' /tmp/ps", "0"), ("free | tail -n 1", None)],
"windows": [("ls /windows", None)],
}
try:
    from wintests import W; G["windows"] = W
except ImportError: pass
def group(n):
    v = VM(); o = []; bad = 0
    try:
        v.boot()
        for c, want in G[n]:
            t = time.time()
            try:
                got = v.run(c, 12)
                if ("$?" in got and "$?" not in c) or got.replace("\n", "") == str(want).replace("\n", "") != got: got = v.run(c, 12)   # what the test itself typed ahead got into the output: once more
            except TimeoutError as e: o.append(f"NG   {c}\n     {e}"); bad += 1; break
            ok = True if want is None else (want.search(got) is not None if hasattr(want, "search") else got == want.strip())
            bad += not ok; o.append(f"{'ok  ' if ok else 'NG  '} {c[:100]}" + ("" if ok and want is not None else f"\n     got: {got[:900]!r}"))
    except Exception as e: o.append(f"NG   start: {e}"); bad += 1
    finally: v.close()
    return n, bad, o
if __name__ == "__main__":
    names = [a for a in sys.argv[1:]] or list(G); tot = 0
    with cf.ThreadPoolExecutor(2) as ex:   # keep the load on the PC low
        for n, bad, o in ex.map(group, names):
            print(f"== {n}: {len(o)-bad}/{len(G[n])} passed"); tot += bad; print("\n".join(x for x in o if x.startswith("NG") or "results" in x or "-v" in sys.argv))
    sys.exit(bool(tot))
