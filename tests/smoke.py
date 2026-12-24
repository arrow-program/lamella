import sys; from vm import VM
v = VM()
try:
    print(v.boot()); print("boot", round(v.boot_time, 2))
    for c in sys.argv[1:]: print("$", c); print(v.run(c))
    v.shot("build/shot.png")
except Exception as e: print("NG", e)
finally: v.close()
