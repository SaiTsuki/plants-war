#!/usr/bin/env python3
"""Апскейл текстур оригинала в data_hd/ (рядом с data/) через realesrgan-ncnn-vulkan.

PWModels берёт картинку из data_hd/, если она есть, и рисует её в логическом размере оригинала
(ImageTexture::set_size_override) — раскладки, атласы шрифтов и UV моделей не меняются.

    python3 tools/upscale.py [--data data] [--gpu 0] [--force]

2D (Image/, Font/) — модель realesrgan-x4plus-anime, текстуры моделей и земли (3d/, Map/) — realesrgan-x4plus.
Всё ×4. Уже посчитанные файлы (новее оригинала) пропускаются.
Каждый результат проверяется: уменьшенный обратно до размера оригинала, он должен совпадать с ним
(цвет с учётом прозрачности). Пакетный режим realesrgan иногда пишет пустые картинки — такие
пересчитываются по одной, а не исправившиеся удаляются (игра возьмёт оригинал).
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

MODELS = "/usr/share/realesrgan-ncnn-vulkan/models"
GROUPS = {"Image": "realesrgan-x4plus-anime", "Font": "realesrgan-x4plus-anime",
          "3d": "realesrgan-x4plus", "Map": "realesrgan-x4plus"}


def premul(im: Image.Image) -> Image.Image:
    im = im.convert("RGBA")
    a = im.getchannel("A")
    rgb = [ImageChops.multiply(c, a) for c in im.split()[:3]]
    return Image.merge("RGBA", (*rgb, a))


def good(orig: Path, hd: Path, limit: float = 30.0) -> bool:
    """HD, уменьшенный до оригинала, отличается от него в среднем не больше limit (0–255)."""
    try:
        o = Image.open(orig)
        h = Image.open(hd).resize(o.size, Image.BOX)
    except OSError:
        return False
    d = ImageStat.Stat(ImageChops.difference(premul(o), premul(h))).mean
    return max(d) <= limit


def lanczos4(src: Path, dst: Path) -> None:
    """Запасной ×4 на CPU для картинок, которые нейросеть не берёт (крошечные: map_arrow, statbar, cooltimezero):
    Lanczos по предумноженному альфа-каналу."""
    import numpy as np
    im = Image.open(src).convert("RGBA")
    a = np.asarray(im).astype(np.float32) / 255
    pm = a.copy()
    pm[..., :3] *= a[..., 3:]
    size = (im.width * 4, im.height * 4)
    r = np.stack([np.asarray(Image.fromarray(pm[..., i]).resize(size, Image.LANCZOS)) for i in range(4)], -1).clip(0, 1)
    al = r[..., 3:]
    rgb = np.where(al > 1e-4, r[..., :3] / np.maximum(al, 1e-4), 0).clip(0, 1)
    Image.fromarray((np.concatenate([rgb, al], -1) * 255 + 0.5).astype(np.uint8), "RGBA").save(dst)


def upscale(exe: str, src: str, dst: str, model: str, gpu: str) -> bool:
    r = subprocess.run([exe, "-i", src, "-o", dst, "-n", model, "-s", "4", "-f", "png", "-m", MODELS, "-g", gpu],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stderr[-2000:], file=sys.stderr)
    return r.returncode == 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="data")
    ap.add_argument("--gpu", default="0")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    data = Path(a.data).resolve()
    hd = data.parent / (data.name + "_hd")
    exe = shutil.which("realesrgan-ncnn-vulkan")
    if not exe:
        print("нет realesrgan-ncnn-vulkan (AUR: realesrgan-ncnn-vulkan-bin)", file=sys.stderr)
        return 1
    done = 0
    failed = []
    for top, model in GROUPS.items():
        # По каталогам: realesrgan обрабатывает каталог целиком, без вложенных.
        dirs = sorted({p.parent for p in (data / top).rglob("*.png")})
        for d in dirs:
            rel = d.relative_to(data)
            todo = [p for p in sorted(d.glob("*.png"))
                    if a.force or not (hd / rel / p.name).exists()
                    or (hd / rel / p.name).stat().st_mtime < p.stat().st_mtime]
            if not todo:
                continue
            (hd / rel).mkdir(parents=True, exist_ok=True)
            with tempfile.TemporaryDirectory() as tin, tempfile.TemporaryDirectory() as tout:
                for p in todo:
                    shutil.copy2(p, Path(tin) / p.name)  # симлинки realesrgan не читает
                if not upscale(exe, tin, tout, model, a.gpu):
                    return 1
                for p in todo:
                    out = Path(tout) / p.name
                    if not (out.exists() and good(p, out)):
                        # Повтор по одному файлу.
                        upscale(exe, str(p), str(out), model, a.gpu)
                    dst = hd / rel / p.name
                    if out.exists() and good(p, out):
                        shutil.move(str(out), dst)
                        done += 1
                    else:
                        dst.unlink(missing_ok=True)
                        lanczos4(p, dst)
                        if good(p, dst):
                            done += 1
                        else:
                            dst.unlink(missing_ok=True)
                            failed.append(str(rel / p.name))
            print(f"{rel}: {len(todo)}")
    print(f"готово: {done} файлов -> {hd}")
    if failed:
        print(f"не вышло ({len(failed)}), остаются оригиналы: " + ", ".join(failed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
