#!/usr/bin/env bash
# Сборка для Linux: build/export/linux/ (PlantsWar.x86_64 + .pck + libplantswar.so + start.sh).
# Нужны: ./build.sh (libplantswar.so) и шаблоны экспорта Godot 4.7.2 (~/.local/share/godot/export_templates/4.7.2.stable).
set -euo pipefail
cd "$(dirname "$0")/.."
GODOT="${GODOT:-$HOME/.local/share/Steam/steamapps/common/Godot Engine/godot.x11.opt.tools.64}"
OUT=build/export/linux
# В экспорт идёт расширение с godot-cpp template_release (debug-сборка с release-шаблоном падает: порча кучи).
cmake -S . -B build_rel -DCMAKE_BUILD_TYPE=Release -DPW_GODOTCPP_TARGET=template_release -DPW_GDEXT_OUT="$PWD/build_rel/lib" -DPW_BUILD_TESTS=OFF >/dev/null
cmake --build build_rel -j"$(nproc)" --target pw_gdext 2>&1 | tail -2
rm -rf "$OUT"; mkdir -p "$OUT"
"$GODOT" --headless --path . --import >/dev/null 2>&1 || true
"$GODOT" --headless --path . --export-release Linux "$OUT/PlantsWar.x86_64"
cat > "$OUT/start.sh" <<'S'
#!/usr/bin/env bash
cd "$(dirname "$(readlink -f "$0")")"
exec ./PlantsWar.x86_64 "$@"
S
cp build_rel/lib/libplantswar.so "$OUT/libplantswar.so"
strip --strip-unneeded "$OUT/libplantswar.so" || true
chmod +x "$OUT/start.sh" "$OUT/PlantsWar.x86_64"
du -sh "$OUT"; ls -la "$OUT"
