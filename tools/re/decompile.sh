#!/bin/bash
# Декомпиляция libGame.so (Ghidra headless) в re/libGame_s.c с подставленными строками и константами.
#   tools/re/decompile.sh /path/to/Plants+War_1.5.0_APKPure.apk
# Ghidra грузит .so с базой 0x10000 — strfix.py это учитывает. Результат в git не попадает.
set -e
cd "$(dirname "$0")/../.."
APK="$1"; TMP=$(mktemp -d)
unzip -q -o "$APK" lib/armeabi/libGame.so -d "$TMP"
mkdir -p re "$TMP/proj"
/opt/ghidra/support/analyzeHeadless "$TMP/proj" pw -import "$TMP/lib/armeabi/libGame.so" \
  -scriptPath tools/re -postScript DumpAll.java "$TMP/libGame.c" -overwrite > re/ghidra.log 2>&1
python3 -I tools/re/strfix.py "$TMP/lib/armeabi/libGame.so" "$TMP/libGame.c" re/libGame_s.c
rm -rf "$TMP"
