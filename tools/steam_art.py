#!/usr/bin/env python3
"""Оформление для библиотеки Steam (стороннее приложение): капсулы, hero, логотип, иконка.

    python3 tools/steam_art.py OUT_DIR APPID

Файлы получают имена по appid ярлыка: {id}.png (горизонтальная капсула 460×215), {id}p.png (вертикальная 600×900),
{id}_hero.png (1920×620), {id}_logo.png (прозрачный), {id}_icon.png. Фон — лист карты из Blender (assets/worldmap),
логотип — data_hd, персонажи — рендеры референсов data_ref (в репозиторий не входят).
"""
import sys
from pathlib import Path

from PIL import Image, ImageEnhance, ImageFilter

ROOT = Path(__file__).resolve().parent.parent


def load_trim(p: Path, h: int) -> Image.Image:
    im = Image.open(p).convert("RGBA")
    im = im.crop(im.getchannel("A").point(lambda v: 255 if v > 8 else 0).getbbox())
    return im.resize((max(1, round(im.width * h / im.height)), h), Image.LANCZOS)


def shadowed(im: Image.Image, blur=10, op=0.55) -> Image.Image:
    pad = blur * 3
    out = Image.new("RGBA", (im.width + pad * 2, im.height + pad * 2), (0, 0, 0, 0))
    sh = Image.new("RGBA", out.size, (0, 0, 0, 0))
    a = im.getchannel("A").point(lambda v: int(v * op))
    sh.paste((0, 0, 0, 255), (pad, pad + blur // 2), a)
    out.alpha_composite(sh.filter(ImageFilter.GaussianBlur(blur)))
    out.alpha_composite(im, (pad, pad))
    return out


def place(canvas: Image.Image, im: Image.Image, cx: int, bottom: int) -> None:
    s = shadowed(im)
    canvas.alpha_composite(s, (cx - s.width // 2, bottom - s.height + (s.height - im.height) // 2 - 0))


def bg_crop(sheet: Image.Image, box, size, dark=0.8) -> Image.Image:
    c = sheet.crop(box).resize(size, Image.LANCZOS).convert("RGBA")
    c = ImageEnhance.Brightness(c).enhance(dark)
    # затемнение к низу и краям
    v = Image.new("L", size, 0)
    px = v.load()
    for y in range(size[1]):
        for x in range(size[0]):
            ex = abs(x / size[0] - 0.5) * 2
            px[x, y] = int(120 * (y / size[1]) ** 2 + 70 * ex ** 3)
    c.alpha_composite(Image.merge("RGBA", (Image.new("L", size, 0),) * 3 + (v,)))
    return c


def main() -> None:
    out = Path(sys.argv[1])
    aid = sys.argv[2]
    out.mkdir(parents=True, exist_ok=True)
    sheet = Image.open(ROOT / "assets/worldmap/map_h1.png").convert("RGB")
    ref = ROOT / "data_ref"
    logo = Image.open(ROOT / "data_hd/Image/Main/main_bg_logo.png").convert("RGBA")
    logo = logo.crop((20, 30, 1220, 400))
    a = logo.getchannel("A").point(lambda v: 0 if v < 60 else min(255, int((v - 60) * 255 / 195)))  # без прямоугольного ореола
    logo.putalpha(a)
    leafy = ref / "leafy_three_quarter.png"
    friends = [ref / n for n in ("peasniper_front.png", "seedshooter_front.png", "twinflower_front.png", "treeprotector_front.png")]
    foes = [ref / n for n in ("bigbear_front.png", "firebear_front.png", "lion_front.png")]

    # hero 1920×620
    hero = bg_crop(sheet, (0, 0, 2973, 960), (1920, 620))
    place(hero, load_trim(foes[0], 470), 1560, 600)
    place(hero, load_trim(foes[1], 330), 1790, 610)
    place(hero, load_trim(friends[1], 300), 880, 610)
    place(hero, load_trim(friends[0], 330), 1090, 615)
    place(hero, load_trim(leafy, 540), 1290, 620)
    hero.convert("RGB").save(out / f"{aid}_hero.png")

    # логотип
    lg = logo.resize((1280, round(logo.height * 1280 / logo.width)), Image.LANCZOS)
    lg.save(out / f"{aid}_logo.png")

    # вертикальная капсула 600×900
    full = bg_crop(sheet, (400, 0, 1040, 960), (600, 900))
    place(full, load_trim(foes[0], 330), 150, 880)
    place(full, load_trim(friends[0], 260), 470, 885)
    place(full, load_trim(leafy, 470), 320, 905)
    l2 = logo.resize((560, round(logo.height * 560 / logo.width)), Image.LANCZOS)
    full.alpha_composite(l2, (20, 40))
    full.convert("RGB").save(out / f"{aid}p.png")

    # горизонтальная капсула 460×215
    wide = bg_crop(sheet, (0, 0, 2054, 960), (460, 215))
    place(wide, load_trim(foes[0], 120), 420, 212)
    place(wide, load_trim(leafy, 190), 325, 218)
    l3 = logo.resize((250, round(logo.height * 250 / logo.width)), Image.LANCZOS)
    wide.alpha_composite(l3, (12, 12))
    wide.convert("RGB").save(out / f"{aid}.png")

    # иконка
    ic = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    base = bg_crop(sheet, (500, 100, 1300, 900), (256, 256), 1.0)
    mask = Image.new("L", (256, 256), 0)
    from PIL import ImageDraw
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, 255, 255), 48, fill=255)
    ic.paste(base, (0, 0), mask)
    ic.alpha_composite(load_trim(leafy, 236), (128 - load_trim(leafy, 236).width // 2, 20))
    ic.save(out / f"{aid}_icon.png")
    print("ok", out)


main()
