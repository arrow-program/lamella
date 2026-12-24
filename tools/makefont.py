"""Makes the fonts for the desktop (they are already in assets/fonts, so normally there is no need to run this). Needs fonttools from pip
  python tools/makefont.py [variable font of Noto Sans JP] [DejaVuSansMono.ttf]"""
import pathlib, sys
from fontTools.ttLib import TTFont
from fontTools import subset
from fontTools.varLib import instancer
R = pathlib.Path(__file__).resolve().parent.parent; OUT = R / "assets/fonts"
def jis(rows):
    r = []
    for a in rows:
        for b in range(0x21, 0x7f):
            try: r.append(ord(bytes([a + 0x80, b + 0x80]).decode("euc_jp")))
            except UnicodeDecodeError: pass
    return r
def make(src, name, chars, axes=None):
    f = TTFont(src); o = subset.Options(); o.hinting = False; o.layout_features = []; o.glyph_names = False; o.notdef_outline = True; o.name_IDs = [0, 13, 14]; o.drop_tables += ["GSUB", "GPOS", "GDEF", "BASE", "VORG", "vhea", "vmtx", "STAT", "HVAR", "MVAR", "VVAR", "DSIG", "FFTM"] if not axes else ["GSUB", "GPOS", "BASE", "VORG", "vhea", "vmtx", "VVAR"]
    s = subset.Subsetter(o); s.populate(unicodes=chars); s.subset(f)
    if axes: f = instancer.instantiateVariableFont(f, axes)
    for t in ("STAT", "GDEF", "HVAR", "MVAR", "avar", "post"):
        if t in f and t != "post": del f[t]
    f["post"].formatType = 3.0
    for i, v in ((1, name), (4, name), (6, name.replace(" ", ""))): f["name"].setName(v, i, 3, 1, 0x409)
    p = OUT / (name.split()[-1].lower() + ".ttf"); f.save(p); print(p, p.stat().st_size // 1024, "KB", len(f.getBestCmap()), " characters", f["head"].unitsPerEm)
mpl = lambda: __import__("matplotlib").get_data_path() + "/fonts/ttf/DejaVuSansMono.ttf"
A = sys.argv[1:]; ascii_ = list(range(32, 127)); extra = list(range(0xa0, 0x100)) + [0x2013, 0x2014, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2026, 0x20ac, 0x2122, 0xfffd]
make(A[0] if A else "C:/Windows/Fonts/NotoSansJP-VF.ttf", "Lamella Sans", ascii_ + extra + list(range(0xff61, 0xffa0)) + jis(range(0x21, 0x29)) + jis(range(0x30, 0x50)), {"wght": 400})
make(A[1] if len(A) > 1 else mpl(), "Lamella Mono", ascii_ + extra + list(range(0x2500, 0x25a0)))
