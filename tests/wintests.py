import re
W = [("/windows/hello.exe 3 'a b' ; echo $?", re.compile(r"Hello from a Windows.*C:\\windows\\hello.exe.*argv\[2\] : a b.*sqrt\(2\)=2\.000000.*\[title\] message box text.*3$", re.S)),
 ("hello 2>/dev/null | wc -l; cd /windows; ./hello.exe | grep exe; cd", re.compile(r"hello\.exe")),
 ("/windows/files.exe", "files: all passed"), ("/windows/threads.exe 2>/dev/null | tail -n 1", "threads: total=80000 sum=26 tls=5 child=7"),
 ("/windows/except.exe", re.compile(r"~d ~d ~d ~d caught deep\nout_of_range\nre42\ne=2.71828 pi=3.14159")),
 ("/extra/zstd.exe --version", re.compile("Zstandard")), ("seq 1 50000 > /tmp/n; /extra/zstd.exe -q -f /tmp/n -o /tmp/n.zst; /extra/zstd.exe -q -d -f /tmp/n.zst -o /tmp/n2; cmp /tmp/n /tmp/n2 && ls -l /tmp/n.zst", re.compile(r"n\.zst")),
 ("cd /tmp; /extra/as.exe /extra/a.s -o a.o && /extra/ld.exe -e start a.o /extra/libkernel32.a -o a.exe && ./a.exe; cd", "assembled inside Lamella")]
