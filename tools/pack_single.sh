#!/usr/bin/env bash
# Один исполняемый файл: build/export/PlantsWar (самораспаковывающийся: xz-архив после скрипта).
# При первом запуске распаковывается в ~/.cache/PlantsWar/<id> и запускает игру; сохранения — в user:// Godot, не в кэше.
#   tools/pack_single.sh [--no-export]   # --no-export: взять уже собранный build/export/linux
set -euo pipefail
cd "$(dirname "$0")/.."
[ "${1:-}" = "--no-export" ] || ./tools/export_linux.sh >/dev/null
SRC=build/export/linux
OUT=build/export/PlantsWar
PAY=$(mktemp)
tar -C "$SRC" -cf - PlantsWar.x86_64 PlantsWar.pck libplantswar.so | xz -9 -T0 > "$PAY"
ID=$(sha256sum "$PAY" | cut -c1-12)
cat > "$OUT" <<STUB
#!/bin/sh
# Plants War (порт) — самораспаковывающийся запуск
ID=$ID
BASE="\${XDG_CACHE_HOME:-\$HOME/.cache}/PlantsWar"
D="\$BASE/\$ID"
if [ ! -x "\$D/PlantsWar.x86_64" ]; then
  rm -rf "\$D.tmp"; mkdir -p "\$D.tmp" || exit 1
  tail -n +__SKIP__ "\$0" | xz -dc | tar -xf - -C "\$D.tmp" || { echo "распаковка не удалась" >&2; exit 1; }
  rm -rf "\$D"; mv "\$D.tmp" "\$D"
  find "\$BASE" -mindepth 1 -maxdepth 1 ! -name "\$ID" -exec rm -rf {} + 2>/dev/null
fi
cd "\$D" && exec ./PlantsWar.x86_64 "\$@"
exit 1
STUB
SKIP=$(( $(wc -l < "$OUT") + 1 ))
sed -i "s/__SKIP__/$SKIP/" "$OUT"
# sed мог изменить длину первой строки только внутри строки, число строк то же
cat "$PAY" >> "$OUT"
rm -f "$PAY"
chmod +x "$OUT"
ls -la "$OUT"
