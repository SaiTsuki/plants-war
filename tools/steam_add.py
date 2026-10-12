#!/usr/bin/env python3
"""Добавляет игру в библиотеку Steam как стороннюю (shortcuts.vdf + картинки в grid/).

    python3 tools/steam_add.py "/путь/Games/Plants War" [--user ID] [--art DIR] [--dry-run PATH]

Steam должен быть закрыт (при выходе он перезаписывает shortcuts.vdf). Перед записью делается копия
shortcuts.vdf.bak-before-plantswar. Картинки — результат tools/steam_art.py, имена по appid ярлыка.
"""
import argparse
import shutil
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

NAME = "Plants War"


def parse(b: bytes, i: int = 0):
    """Бинарный VDF: 0 — вложенный словарь, 1 — строка, 2 — int32, 8 — конец. Возвращает (dict, позиция)."""
    d = {}
    while True:
        t = b[i]
        i += 1
        if t == 8:
            return d, i
        j = b.index(b"\0", i)
        k = b[i:j].decode("utf-8")
        i = j + 1
        if t == 0:
            d[k], i = parse(b, i)
        elif t == 1:
            j = b.index(b"\0", i)
            d[k] = b[i:j].decode("utf-8")
            i = j + 1
        elif t == 2:
            d[k] = struct.unpack_from("<i", b, i)[0]
            i += 4
        else:
            raise ValueError(f"тип {t} в позиции {i}")


def dump(d: dict) -> bytes:
    o = bytearray()
    for k, v in d.items():
        kb = k.encode("utf-8") + b"\0"
        if isinstance(v, dict):
            o += b"\0" + kb + dump(v)
        elif isinstance(v, int):
            o += b"\2" + kb + struct.pack("<i", v)
        else:
            o += b"\1" + kb + v.encode("utf-8") + b"\0"
    return bytes(o) + b"\x08"


def steam_running() -> bool:
    return subprocess.run(["pgrep", "-x", "steam"], capture_output=True).returncode == 0


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("game_dir")
    ap.add_argument("--user", default="")
    ap.add_argument("--art", default="")
    ap.add_argument("--dry-run", default="")
    a = ap.parse_args()
    game = Path(a.game_dir).resolve()
    exe = f'"{game}/start.sh"'
    appid = (zlib.crc32((exe + NAME).encode()) | 0x80000000)
    ud = Path.home() / ".local/share/Steam/userdata"
    users = [a.user] if a.user else [p.name for p in ud.iterdir() if (p / "config/shortcuts.vdf").exists()]
    if len(users) != 1:
        sys.exit(f"укажи --user (нашлось: {users})")
    cfg = ud / users[0] / "config"
    if steam_running() and not a.dry_run:
        sys.exit("Steam запущен: закрой его (steam -shutdown) и повтори — иначе он перезапишет shortcuts.vdf")
    src = cfg / "shortcuts.vdf"
    raw = src.read_bytes()
    root, end = parse(raw)
    assert dump(root) == raw and end == len(raw), "разбор не воспроизводит файл байт в байт — не пишу"
    sc = root.get("shortcuts", {})
    for e in sc.values():
        if e.get("AppName") == NAME or e.get("Exe") == exe:
            sys.exit("ярлык уже есть")
    tmpl = {"appid": appid - 2 ** 32, "AppName": NAME, "Exe": exe, "StartDir": f'"{game}/"', "icon": str(cfg / "grid" / f"{appid}_icon.png"),
            "ShortcutPath": "", "LaunchOptions": "", "IsHidden": 0, "AllowDesktopConfig": 1, "AllowOverlay": 1, "OpenVR": 0,
            "Devkit": 0, "DevkitGameID": "", "DevkitOverrideAppID": 0, "LastPlayTime": 0, "FlatpakAppID": "",
            "tags": {"0": "Strategy", "1": "Tower Defense"}}
    sc[str(len(sc))] = tmpl
    root["shortcuts"] = sc
    out = Path(a.dry_run) if a.dry_run else src
    if not a.dry_run:
        shutil.copy2(src, cfg / "shortcuts.vdf.bak-before-plantswar")
    out.write_bytes(dump(root))
    if a.art:
        (cfg / "grid").mkdir(exist_ok=True)
        for f in Path(a.art).glob(f"{appid}*"):
            shutil.copy2(f, cfg / "grid" / f.name) if not a.dry_run else None
    print(f"appid {appid}, записано в {out}, ярлыков теперь {len(sc)}")


main()
