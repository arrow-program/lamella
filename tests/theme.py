"""色の決まりの検査 (VM は使わない): 文字の明暗の比と、役割の名前を通さない直書きの色"""
import pathlib, re, sys
R = pathlib.Path(__file__).resolve().parent.parent; src = {n: re.sub(r"//.*", "", (R / "user" / n).read_text(encoding="utf8")) for n in ("gui.c", "desktop.c", "apps.c", "font.c", "traffic.c", "settings.c")}
def lum(c): return sum(w * (x / 12.92 if x <= .03928 else ((x + .055) / 1.055) ** 2.4) for w, x in zip((.2126, .7152, .0722), ((c >> 16 & 255) / 255, (c >> 8 & 255) / 255, (c & 255) / 255)))
def ratio(a, b): a, b = sorted((lum(a), lum(b)), reverse=True); return (a + .05) / (b + .05)
# (文字や形, 地, 必要な比)。文字は 4.5、部品の境目や絵は 3
RULES = [(f, b, 4.5) for f, bs in {"text": "panel card field bar tab btn", "dim": "panel card field bar", "on": "acc pri danger", "off_text": "off", "danger": "card"}.items() for b in bs.split()] + [("btn_line", "card", 3), ("btn_line", "panel", 3), ("btn_line", "field", 3), ("pri", "term", 3), ("acc", "panel", 3), ("i2", "field", 3), ("i2", "bar", 3)]
bad = 0; body = src["gui.c"]; body = body[body.index("themes[3]={"):body.index("};", body.index("themes[3]={"))]
for name, t in zip(("青", "青緑", "高コントラスト"), re.findall(r"\{\s*(\.desk=.*?)\s*\}(?=,\s*\{|\s*$)", body, re.S)):
    v = {k: int(c, 16) for k, c in re.findall(r"\.(\w+)=(0x[0-9a-f]{6})", t)}; low = min(((ratio(v[f], v[b]) / n, f, b, ratio(v[f], v[b]), n) for f, b, n in RULES)); ng = [(f, b, round(ratio(v[f], v[b]), 2), n) for f, b, n in RULES if ratio(v[f], v[b]) < n]; bad += len(ng)
    print(("NG   " if ng else "ok   ") + f"{name}: {len(RULES)} 組の明暗の比", ng or f"一番ぎりぎり: {low[1]}/{low[2]} {low[3]:.2f} (必要 {low[4]})")
# 直書きしてよいもの: 端末の 15 色 (規格の色)、マウスカーソル、色の取り出し用の 0xffffff、設定アイコンの橙、ロゴ
OK = {"desktop.c": {"0x0a1216", "0xffffff"}, "apps.c": set(re.search(r"pal\[16\]=\{0,(.*?)\}", src["apps.c"])[1].split(",")), "font.c": set(), "traffic.c": set(), "settings.c": set(), "gui.c": {"0xffffff", "0xe0a45a", "0x8fd0ff", "0x5aa9e6", "0x3d7fc4"}}
for n, s in src.items():
    left = sorted(set(re.findall(r"0x[0-9a-fA-F]{6}\b", s.replace(body, ""))) - OK[n]); bad += len(left); print(("NG   " if left else "ok   ") + f"{n}: 直書きの色", left or "なし")
sys.exit(bad > 0)
