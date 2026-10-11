#!/bin/bash
# Сборка ядра, тестов и GDExtension; затем проверки ядра.
# Ресурсы игры: python3 tools/import_apk.py <путь к APK> (один раз, кладёт их в data/).
set -eo pipefail
cd "$(dirname "$0")"
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/pw_tests data stage_001 240
./build/pw_tests data campaign 1 30 | tail -1   # бот-герой проходит стадии 1–30
