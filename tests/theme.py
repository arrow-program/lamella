"""Checks the color rules (no VM): contrast of the text, and colors written in the code instead of using a role"""
import pathlib, re, sys
R = pathlib.Path(__file__).resolve().parent.parent; src = {n: re.sub(r"//.*", "", (R / "user" / n).read_text(encoding="utf8")) for n in ("gui.c", "desktop.c", "apps.c", "font.c", "traffic.c", "settings.c", "tasks.c")}
def lum(c): return sum(w * (x / 12.92 if x <= .03928 else ((x + .055) / 1.055) ** 2.4) for w, x in zip((.2126, .7152, .0722), ((c >> 16 & 255) / 255, (c >> 8 & 255) / 255, (c & 255) / 255)))
def ratio(a, b): a, b = sorted((lum(a), lum(b)), reverse=True); return (a + .05) / (b + .05)
# (text or shape, background, needed contrast). 4.5 for text, 3 for edges and pictures
RULES = [(f, b, 4.5) for f, bs in {"text": "panel card field bar tab btn", "dim": "panel card field bar", "on": "acc pri danger", "off_text": "off", "danger": "card"}.items() for b in bs.split()] + [("btn_line", "card", 3), ("btn_line", "panel", 3), ("btn_line", "field", 3), ("pri", "term", 3), ("acc", "panel", 3), ("i2", "field", 3), ("i2", "bar", 3)]
bad = 0; body = src["gui.c"]; body = body[body.index("themes[3]={"):body.index("};", body.index("themes[3]={"))]
for name, t in zip(("blue", "teal", "high contrast"), re.findall(r"\{\s*(\.desk=.*?)\s*\}(?=,\s*\{|\s*$)", body, re.S)):
    v = {k: int(c, 16) for k, c in re.findall(r"\.(\w+)=(0x[0-9a-f]{6})", t)}; low = min(((ratio(v[f], v[b]) / n, f, b, ratio(v[f], v[b]), n) for f, b, n in RULES)); ng = [(f, b, round(ratio(v[f], v[b]), 2), n) for f, b, n in RULES if ratio(v[f], v[b]) < n]; bad += len(ng)
    print(("NG   " if ng else "ok   ") + f"{name}: {len(RULES)} pairs, contrast", ng or f"closest to the limit: {low[1]}/{low[2]} {low[3]:.2f} (needed {low[4]})")
# may be written directly: the 15 terminal colors (from the standard), the mouse pointer, 0xffffff and 0xff00ff to take colors apart, the orange of the settings icon, the logo
OK = {"desktop.c": {"0x0a1216", "0xffffff", "0xff00ff"}, "apps.c": set(re.search(r"pal\[16\]=\{0,(.*?)\}", src["apps.c"])[1].split(",")), "font.c": set(), "traffic.c": set(), "settings.c": set(), "tasks.c": set(), "gui.c": {"0xffffff", "0xe0a45a", "0x8fd0ff", "0x5aa9e6", "0x3d7fc4"}}
for n, s in src.items():
    left = sorted(set(re.findall(r"0x[0-9a-fA-F]{6}\b", s.replace(body, ""))) - OK[n]); bad += len(left); print(("NG   " if left else "ok   ") + f"{n}: color written in the code", left or "none")
sys.exit(bad > 0)
