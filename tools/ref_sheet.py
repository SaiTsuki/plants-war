#!/usr/bin/env python3
"""Оставляет в data_ref/ только референсы нужных героев комикса и собирает спрайтшит.

    python3 tools/ref_sheet.py [--keep=leafy,lion,...]

Результат: data_ref/sheet.png (строка на персонажа: front | three_quarter) и data_ref/sheet.json (клетки).
"""
import json
import sys
from pathlib import Path

from PIL import Image

KEEP = ["leafy", "eliteleafy", "peasniper", "seedshooter", "stemskewer", "holyguard", "twinflower", "treeprotector",
        "lion", "bigbear", "firebear", "babybear", "bat", "dog", "gnome", "gnomebaby", "firegnome"]
CELL = 256
ROOT = Path(__file__).resolve().parent.parent / "data_ref"

keep = KEEP
for a in sys.argv[1:]:
    if a.startswith("--keep="):
        keep = a.removeprefix("--keep=").split(",")

removed = 0
for f in list(ROOT.glob("*_front.png")) + list(ROOT.glob("*_three_quarter.png")):  # чужие картинки в data_ref не трогаем
    name = f.stem.replace("_front", "").replace("_three_quarter", "")
    if name not in keep:
        f.unlink()
        removed += 1

cols = 4  # front, three_quarter для двух персонажей в строке
rows = (len(keep) + 1) // 2
sheet = Image.new("RGBA", (cols * CELL, rows * CELL), (0, 0, 0, 0))
cells = {}
for i, name in enumerate(keep):
    for j, view in enumerate(("front", "three_quarter")):
        p = ROOT / f"{name}_{view}.png"
        if not p.exists():
            continue
        x, y = ((i % 2) * 2 + j) * CELL, (i // 2) * CELL
        sheet.alpha_composite(Image.open(p).convert("RGBA").resize((CELL, CELL), Image.LANCZOS), (x, y))
        cells.setdefault(name, {})[view] = [x, y, CELL, CELL]
sheet.save(ROOT / "sheet.png")
(ROOT / "sheet.json").write_text(json.dumps({"cell": CELL, "cells": cells}, ensure_ascii=False, indent=1))
print(f"удалено {removed}, в шите {len(cells)} персонажей: {ROOT / 'sheet.png'}")
