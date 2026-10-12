#!/usr/bin/env bash
# Готовая папка игры для личного запуска: исполняемый файл, ресурсы из data/ и апскейл data_hd/ рядом.
#   tools/make_game_folder.sh "/путь/Games/Plants War"
# Ресурсы — из твоего APK (tools/import_apk.py → data/), в репозиторий и в общую раздачу не попадают.
set -euo pipefail
cd "$(dirname "$0")/.."
DEST="${1:?укажи папку назначения}"
./tools/export_linux.sh >/dev/null
SRC=build/export/linux
mkdir -p "$DEST"
cp "$SRC/PlantsWar.x86_64" "$SRC/PlantsWar.pck" "$SRC/libplantswar.so" "$DEST/"
rsync -a --delete --exclude='*.import' data/ "$DEST/data/"
[ -d data_hd ] && rsync -a --delete --exclude='*.import' data_hd/ "$DEST/data_hd/"
mkdir -p "$DEST/data_ref"
rsync -a --delete --exclude='*.import' --exclude='*.uid' data_ref/comic/ "$DEST/data_ref/comic/"
cat > "$DEST/start.sh" <<'S'
#!/usr/bin/env bash
cd "$(dirname "$(readlink -f "$0")")"
exec ./PlantsWar.x86_64 "$@"
S
chmod +x "$DEST/start.sh" "$DEST/PlantsWar.x86_64"
cp icon.svg "$DEST/icon.svg"
cat > "$DEST/Plants War.desktop" <<D
[Desktop Entry]
Type=Application
Name=Plants War
Exec=$(readlink -f "$DEST")/start.sh
Path=$(readlink -f "$DEST")
Icon=$(readlink -f "$DEST")/icon.svg
Terminal=false
Categories=Game;
D
chmod +x "$DEST/Plants War.desktop"
du -sh "$DEST"
