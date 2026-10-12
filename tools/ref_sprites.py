#!/usr/bin/env python3
"""Нарезает референсы data_ref/<имя>_<ракурс>.png в спрайты data_ref/sprites/ (обрезка по контуру, прозрачный фон).

    python3 tools/ref_sprites.py
Спрайты нужны сцене концовки (scripts/ending.gd); сначала tools/render_refs.gd и tools/ref_sheet.py.
"""
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent / "data_ref"
OUT = ROOT / "sprites"
OUT.mkdir(exist_ok=True)
n = 0
for f in sorted(list(ROOT.glob("*_front.png")) + list(ROOT.glob("*_three_quarter.png"))):
    im = Image.open(f).convert("RGBA")
    box = im.getchannel("A").point(lambda a: 255 if a > 8 else 0).getbbox()
    if not box:
        continue
    im.crop(box).save(OUT / f.name)
    n += 1
print(f"{n} спрайтов в {OUT}")
