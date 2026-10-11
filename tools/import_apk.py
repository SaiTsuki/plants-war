#!/usr/bin/env python3
"""Извлекает ресурсы Plants War из APK в data/.

Оригинальные .dat — XML, зашифрованный XOR 0x86; на выходе — обычный .xml рядом.
Шрифты (Font/*.dat) — открытый текст, их не трогаем.
Ресурсы игры в репозиторий не коммитятся: data/ в .gitignore.

    python3 tools/import_apk.py /path/to/Plants+War_1.5.0_APKPure.apk
"""
import shutil
import sys
import zipfile
from pathlib import Path

XOR_KEY = 0x86
PREFIX = "assets/res/"


def decode_dat(raw: bytes) -> bytes:
    text = bytes(b ^ XOR_KEY for b in raw)
    # После корневого элемента в файлах лежит 4-байтовый хвост (контрольная сумма?).
    # Хвост может сам содержать '>', поэтому режем по последнему закрывающему тегу.
    end = text.find(b">", text.rfind(b"</"))
    return text[: end + 1] + b"\n"


def normalize_xml(raw: bytes) -> bytes:
    # Экспортёр писал \r вместо \n; парсеру всё равно, но так удобнее читать.
    return raw.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def main() -> None:
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    apk = Path(sys.argv[1])
    out = Path(__file__).resolve().parent.parent / "data"
    if out.exists():
        shutil.rmtree(out)
    count = 0
    with zipfile.ZipFile(apk) as z:
        for info in z.infolist():
            if not info.filename.startswith(PREFIX) or info.is_dir():
                continue
            rel = Path(info.filename[len(PREFIX):])
            raw = z.read(info)
            if rel.suffix == ".dat" and rel.parts[0] != "Font":
                rel = rel.with_suffix(".xml")
                raw = normalize_xml(decode_dat(raw))
            elif rel.suffix == ".xml":
                raw = normalize_xml(raw)
            dst = out / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(raw)
            count += 1
    # Godot не должен импортировать сырые ресурсы: читаем их сами.
    (out / ".gdignore").write_text("")
    print(f"{count} файлов -> {out}")


if __name__ == "__main__":
    main()
