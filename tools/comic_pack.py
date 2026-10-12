#!/usr/bin/env python3
"""Нарезает 11 картинок комикса-концовки из data_ref/ под косые панели широких страниц 1280x720 (scripts/ending.gd).

    python3 tools/comic_pack.py
Читает data_ref/<название кадра>.png (1536x1024), пишет data_ref/comic/*.jpg (только нужная часть кадра) и
data_ref/comic/layout.json (страницы, многоугольники панелей, текстуры). Раскладка страниц — здесь: сцена только читает JSON.
Страница со звездой — кадр 10 целиком, камера наезжает на три готовые врезки «ночей» (в исходной картинке они справа внизу).
"""
import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent / "data_ref"
OUT = ROOT / "comic"
OUT.mkdir(exist_ok=True)
SCALE = 1.5  # пикселей текстуры на логический пиксель страницы
W, H = 1280, 720
M, G = 24, 6  # поля страницы и половина просвета между панелями

NAMES = [
    "The Last Green Place", "A Tiny Seep in the Quarry", "Standoff Across the Dark Chasm",
    "Leaf heroes hold the quarry line", "A Thirsty Firegnome Meets Leafy", "Wary Leafy Offers Water to Miner",
    "Silent Lion Approaches Leafy’s Water", "Shared water on the quarry edge", "Gnomes Channel Water to New Growth",
    "Starry lakeside with sleepy creatures", "A White Craft Among the Trees",
]
# Центр окна кадра (доли исходника) и допустимая полоса по x — чтобы в панель попало главное.
FOCUS = {1: (0.0, 0.55), 2: (0.5, 0.57), 3: (0.5, 0.42), 4: (0.5, 0.5), 5: (0.5, 0.55), 6: (0.55, 0.52),
         7: (0.5, 0.6), 8: (0.5, 0.58), 9: (0.5, 0.62), 10: (0.5, 0.5), 11: (0.5, 0.5)}
# Точка в кадре (доли исходника): звезда в кадре 10, корабль в кадре 11 (камера медленно наезжает на него).
STAR_SRC = (1060, 125)  # нарисованная звезда в кадре 10 (пиксели исходника): замазывается, в сцене рисуется программно
SKY_FILE = ROOT / "Без имени.png"  # пустое небо для врезок «ночей» (звёзды и росчерк рисует сцена)
FOCUS_SRC = {10: (STAR_SRC[0] / 1536, STAR_SRC[1] / 1024), 11: (0.76, 0.56)}

layout = {"w": W, "h": H, "pages": []}
jobs = []  # (файл, кадр, bbox, прямой прямоугольник исходника или None)


def lerp(a, b, t):
    return a + (b - a) * t


def panel(frame, poly, tex=None, **extra):
    xs, ys = [p[0] for p in poly], [p[1] for p in poly]
    bbox = [min(xs), min(ys), max(xs) - min(xs), max(ys) - min(ys)]
    tex = tex or f"p{frame}.jpg"
    jobs.append((tex, frame, bbox, extra.pop("src", None)))
    return {"frame": frame, "poly": [[round(x, 1), round(y, 1)] for x, y in poly], "bbox": [round(v, 1) for v in bbox],
            "tex": tex, **extra}


def x_on(top, bot, y, y0=M, y1=H - M):
    """x косой вертикальной линии (верх x, низ x) на высоте y."""
    return lerp(top, bot, (y - y0) / (y1 - y0))


def y_on(left, right, x):
    return lerp(left, right, (x - M) / (W - 2 * M))


# Страница типа A: большая панель слева, справа две малые друг над другом.
def page_a(big, small1, small2, vt=800, vb=730, hl=392, hr=332):
    xl = x_on(vt, vb, hl)
    return [
        panel(big, [(M, M), (vt - G, M), (vb - G, H - M), (M, H - M)]),
        panel(small1, [(vt + G, M), (W - M, M), (W - M, y_on(hl, hr, W - M) - G), (x_on(vt, vb, hl) + G, hl - G)]),
        panel(small2, [(xl + G, hl + G), (W - M, y_on(hl, hr, W - M) + G), (W - M, H - M), (vb + G, H - M)]),
    ]


# Страница типа B: широкая панель сверху, две малые снизу.
def page_b(top, left, right, hl=452, hr=404, dt=690, db=610):
    ym = y_on(hl, hr, dt)
    xm = x_on(dt, db, ym, ym, H - M)
    return [
        panel(top, [(M, M), (W - M, M), (W - M, hr - G), (M, hl - G)]),
        panel(left, [(M, hl + G), (dt - G, ym + G), (db - G, H - M), (M, H - M)]),
        panel(right, [(dt + G, ym + G), (W - M, hr + G), (W - M, H - M), (db + G, H - M)]),
    ]


# Страница типа C: две малые сверху, широкая панель снизу.
def page_c(left, right, bottom, hl=330, hr=392, dt=700, db=640):
    ym = y_on(hl, hr, db)
    return [
        panel(left, [(M, M), (dt - G, M), (db - G, y_on(hl, hr, db) - G), (M, hl - G)]),
        panel(right, [(dt + G, M), (W - M, M), (W - M, hr - G), (db + G, y_on(hl, hr, db) - G)]),
        panel(bottom, [(M, hl + G), (W - M, hr + G), (W - M, H - M), (M, H - M)]),
    ]


layout["pages"].append({"kind": "panels", "panels": page_a(1, 2, 3)})
layout["pages"].append({"kind": "panels", "panels": page_b(4, 5, 6)})
layout["pages"].append({"kind": "panels", "panels": page_c(7, 8, 9)})

# Страница со звездой: кадр 10 целиком (летучая мышь, спящие звери и три нарисованные врезки «ночей» справа внизу),
# камера в сцене медленно наезжает на врезки.
layout["pages"].append({"kind": "star", "panels": [
    panel(10, [(130, M), (1110, M), (1150, H - M), (170, H - M)], role="night")]})

# Страница с кораблём: почти весь экран, косые боковые стороны; камера медленно приближается к кораблю.
layout["pages"].append({"kind": "ship", "panels": [
    panel(11, [(M + 44, M), (W - M, M), (W - M - 44, H - M), (M, H - M)], role="ship")]})


def erase_star(im):
    """Замазывает нарисованную звезду кадра 10 кусочком неба справа от неё (звезда анимируется программно)."""
    cx, cy = STAR_SRC
    r = 34
    patch = im.crop((cx + 70 - r, cy - r, cx + 70 + r, cy + r)).filter(ImageFilter.GaussianBlur(0.8))
    mask = Image.new("L", (2 * r, 2 * r), 0)
    ImageDraw.Draw(mask).ellipse((4, 4, 2 * r - 4, 2 * r - 4), fill=255)
    im.paste(patch, (cx - r, cy - r), mask.filter(ImageFilter.GaussianBlur(10)))


def crop_for(frame, bbox, src):
    im = Image.open(ROOT / f"{NAMES[frame - 1]}.png").convert("RGB")
    if frame == 10:
        erase_star(im)
    sw, sh = im.size
    if src:
        out = im.crop(src)
    else:
        a = bbox[2] / bbox[3]
        x_lo, x_hi = 0.0, 1.0
        rw = (x_hi - x_lo) * sw
        cw, ch = rw, rw / a
        if ch > sh:
            ch, cw = sh, sh * a
        fx, fy = FOCUS[frame]
        x0 = min(max(fx * sw - cw / 2, x_lo * sw), x_hi * sw - cw)
        y0 = min(max(fy * sh - ch / 2, 0), sh - ch)
        out = im.crop((int(x0), int(y0), int(x0 + cw), int(y0 + ch)))
        if frame in FOCUS_SRC:  # центр наезда камеры внутри панели (доли bbox)
            fxr = (FOCUS_SRC[frame][0] * sw - x0) / cw
            fyr = (FOCUS_SRC[frame][1] * sh - y0) / ch
            for pg in layout["pages"]:
                for pn in pg["panels"]:
                    if pn["tex"] == f"p{frame}.jpg":
                        pn["focus"] = [round(fxr, 3), round(fyr, 3)]
    return out.resize((int(bbox[2] * SCALE), int(bbox[3] * SCALE)), Image.LANCZOS)


done = set()
for tex, frame, bbox, src in jobs:
    if tex in done:
        continue
    done.add(tex)
    crop_for(frame, bbox, src).save(OUT / tex, quality=88)
for old in OUT.glob("p*.jpg"):
    if old.name not in done:
        old.unlink()
if SKY_FILE.exists():
    Image.open(SKY_FILE).convert("RGB").save(OUT / "sky.png")
# Угловые украшения рамок — из окна игры (Image/Popup/popup_bg.png): лист и лиана с цветком, в 3 раза крупнее.
bg = ROOT.parent / "data" / "Image" / "Popup" / "popup_bg.png"
if bg.exists():
    pb = Image.open(bg).convert("RGBA")
    pw, ph = pb.size
    for name, box in (("corner_leaf", (pw - 26, ph - 26, pw, ph)), ("corner_vine", (0, 0, 50, 44))):
        c = pb.crop(box)
        px = c.load()
        for yy in range(c.height):  # серый фон окна и тени — прозрачными, остаются листья, лиана, цветок
            for xx in range(c.width):
                r, g, b, a = px[xx, yy]
                sat = max(r, g, b) - min(r, g, b)
                if max(r, g, b) < 120 and sat < 40:
                    px[xx, yy] = (r, g, b, 0)
                elif max(r, g, b) < 120:
                    px[xx, yy] = (r, g, b, int(a * min(1.0, (sat - 40) / 40)))
        c.resize((c.width * 3, c.height * 3), Image.LANCZOS).save(OUT / f"{name}.png")
(OUT / "layout.json").write_text(json.dumps(layout, ensure_ascii=False))
print(f"{len(done)} текстур, {len(layout['pages'])} страниц -> {OUT}")
