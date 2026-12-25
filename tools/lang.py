"""More languages for the installer and the sign in screen
  python tools/lang.py check                      are all texts there, with the same %s and %d?
  python tools/lang.py make KEYFILE OUT           all of lang/*.txt in one signed file (languages.lam)
  python tools/lang.py fonts SC.ttf KR.ttf        make rootfs/lamella/lang/{zh,ko}.ttf, only the letters that are used (needs fonttools)
Format: "LAMLANG1", Ed25519 signature (64 bytes) of "Lamella lang\\0" + SHA-256 of the rest, then for each language: code[8] name[32] u32 size of the texts, u32 size of the font, the texts, the font"""
import hashlib, pathlib, re, struct, sys
R = pathlib.Path(__file__).resolve().parent.parent; IN = R / "rootfs/lamella/lang"; MORE = R / "lang"
def pairs(f): return [l.split("\t", 1) for l in f.read_text(encoding="utf8").splitlines()]
# Room in pixels for the texts that have little of it (card.c)
ROOM = {"Next": 138, **dict.fromkeys(("Install now", "Erase and install"), 168), **dict.fromkeys(("Back", "Cancel", "Save"), 90), "Try it first": 130, "Install": 130, "Text installer": 150, "Without a user": 140, **dict.fromkeys(("Show", "Hide"), 76), "More": 62, "Japanese": 98, "US": 98, "High contrast": 118, **dict.fromkeys(("Language", "Keyboard"), 94), "Network": 84,
        **dict.fromkeys(("Disk", "Files", "Parts", "User", "Computer"), 86), **dict.fromkeys(("Windows, mouse and apps open at the start.", "The shell opens first. Type desktop when you want windows.", "No desktop at all. For very old or slow computers."), 420), **dict.fromkeys(("Desktop", "Command line, with the desktop ready", "Command line only"), 350),
        **dict.fromkeys(("Where Lamella goes.", "You can change what opens first later, in Settings or with startup.", "You can leave out what you do not need.", "Its name and where it is.", "This person uses the computer and can change the system.", "Check it once more. The next button starts.", "Try it from the CD, or put it on the disk of this computer."), 480), **dict.fromkeys(("Connected", "Not connected. You can go on without it", "No network card was found. Lamella works without one"), 390),
        **dict.fromkeys(("Kernel, shell, desktop", "Kernel, shell and basic commands", "Smooth fonts and Japanese text", "Windows programs (.exe)", "BusyBox (extra Linux commands)", "Debian packages from the net (apt)"), 370), **dict.fromkeys(("Sign in by itself when the computer starts", "Administrator (may change the system)"), 380), **dict.fromkeys(("/home is kept, everything else is erased", "Everything on the disk is erased", "none (everything runs as root)"), 360)}
def width(t, code):
    from PIL import ImageFont; F = [ImageFont.truetype(str(p), 145) for p in (IN / f"{code}.ttf", R / "assets/fonts/sans.ttf") if p.exists()]; from fontTools.ttLib import TTFont
    M = [TTFont(f.path).getBestCmap() for f in F]; w = 0
    for c in t: k = next((i for i, m in enumerate(M) if ord(c) in m), None); assert k is not None, f"no shape for {c!r}"; w += round(F[k].getlength(c) / 10)
    return w
def check():
    want = [k for k, _ in pairs(IN / "ja.txt")]; bad = 0; spec = lambda s: re.findall(r"%.|\\n", s)
    src = "".join((R / "user" / n).read_text(encoding="utf8") for n in ("card.c", "inst.c", "acct.c", "upd.c", "net.c", "gui.c", "ulib.c")).replace("\\\\", "\\")
    for f in sorted(IN.glob("*.txt")) + sorted(MORE.glob("*.txt")):
        p = [x for x in pairs(f) if x[0] != "@name"]; k = [x[0] for x in p]; e = [f"missing: {x}" for x in want if x not in k] + [f"not known: {x}" for x in k if x not in want] + [f"other %: {a}" for a, b in p if spec(a) != spec(b)] + [f"a letter was lost: {b}" for a, b in p if "?" in b or "\ufffd" in b]
        for a, b in p:
            try: w = width(b.replace("\\n", " "), f.stem)
            except AssertionError as x: e.append(f"{x}: {b}"); continue
            if w > ROOM.get(a, 9999): e.append(f"too wide, {w} of {ROOM[a]}: {b}")
        print(f"{f.name}: {len(p)} texts, {len(e)} wrong"); print(*("   " + x for x in e), sep="\n", end="\n" if e else ""); bad += len(e)
    for x in want:
        if '"' + x + '"' not in src and x not in src: print("   not in the source:", x); bad += 1
    return bad
def pack(seed, langs):
    """langs: (code, name, texts, font), all as bytes but the first two"""
    import sign; d = b"".join(c.encode().ljust(8, b"\0") + n.encode().ljust(32, b"\0") + struct.pack("<II", len(t), len(f)) + t + f for c, n, t, f in langs)
    return b"LAMLANG1" + sign.sign(seed, b"Lamella lang\0" + hashlib.sha256(d).digest()) + d
def fonts(sc, kr):
    from fontTools import subset; from fontTools.ttLib import TTFont; from fontTools.varLib.instancer import instantiateVariableFont
    for src, code in ((sc, "zh"), (kr, "ko")):
        f = TTFont(src); f = instantiateVariableFont(f, {"wght": 400}) if "fvar" in f else f; text = {ord(c) for c in (IN / f"{code}.txt").read_text(encoding="utf8") + "\u4e2d\u6587\ud55c\uad6d\uc5b4" * (code == "ko") if ord(c) >= 0x2e80}
        lost = [chr(c) for c in text if c not in f.getBestCmap()]; assert not lost, lost
        o = subset.Options(hinting=False, layout_features=[], name_IDs=[], notdef_outline=True); o.drop_tables += ["GSUB", "GPOS", "GDEF", "BASE", "vhea", "vmtx", "VORG", "DSIG", "STAT", "HVAR", "MVAR", "avar"]; s = subset.Subsetter(o); s.populate(unicodes=text); s.subset(f)
        n = f["name"]; n.names = []; [n.setName(t, i, 3, 1, 0x409) for i, t in ((0, "(c) 2014-2021 Adobe (http://www.adobe.com/)"), (1, f"Lamella Sans {code.upper()}"), (2, "Regular"), (4, f"Lamella Sans {code.upper()}"), (6, f"LamellaSans{code.upper()}-Regular"), (13, "SIL Open Font License, Version 1.1"), (14, "http://scripts.sil.org/OFL"))]
        f.save(IN / f"{code}.ttf"); print(code, len(text), "letters", (IN / f"{code}.ttf").stat().st_size, "bytes")
if __name__ == "__main__":
    A = sys.argv[1:]
    if A == ["check"]: sys.exit(1 if check() else 0)
    elif A[:1] == ["make"] and len(A) == 3:
        L = [(f.stem, dict(pairs(f))["@name"], f.read_bytes().replace(b"\r\n", b"\n"), g.read_bytes() if (g := f.with_suffix(".ttf")).exists() else b"") for f in sorted(MORE.glob("*.txt"))]
        pathlib.Path(A[2]).write_bytes(pack(bytes.fromhex(pathlib.Path(A[1]).read_text().strip()), L)); print("OK", A[2], *(x[0] for x in L))
    elif A[:1] == ["fonts"] and len(A) == 3: fonts(*A[1:])
    else: sys.exit(__doc__)
