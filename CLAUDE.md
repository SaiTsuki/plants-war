# CLAUDE.md

Порт Plants War (Gamevil, Android 1.5.0, 2013) на ПК: Godot 4.7 + C++.
Ядро `core/` — чистый C++20 без Godot (данные, сетка/A*, симуляция боя); `gdext/` — GDExtension
(`PWGame` — симуляция, `PWModels` — 3D-модели/анимации/земля); `scenes/` и `scripts/` — отрисовка, ввод, HUD.

## Сборка и проверка
- Ресурсы (один раз): `python3 tools/import_apk.py <APK>` → `data/` (XOR 0x86 .dat → .xml). В git не попадают.
- Апскейл текстур (по желанию): `python3 tools/upscale.py` → `data_hd/` (realesrgan-ncnn-vulkan ×4, проверка
  каждого результата). `PWModels` берёт HD-картинку с логическим размером оригинала; `PW_NO_HD=1` — без неё.
- `./build.sh` — godot-cpp (сабмодуль), ядро, `bin/libplantswar.so`, прогон боя `./build/pw_tests data stage_001 240`
  и кампании за бота-героя `./build/pw_tests data campaign 1 30` (`PW_TRACE=1` — ход боя раз в 10 с).
- Главная сцена — меню (`scenes/menu.tscn`: продолжить/новая игра/достижения, `scenes/achievement.tscn`),
  дальше карта мира (`scenes/worldmap.tscn`); прогресс — `pw::Progress` (`core/src/progress.cpp`) в `user://save.xml`.
  Бой как с карты, с итогами в сохранение: `-- --play=N[,сложность] [--save=путь]`; `--stage/--auto/--shot` сразу открывают бой
  без сохранения. Снимок карты: `-- --map-shot=out.png [--save=путь]`; подготовки к бою (`scenes/setting.tscn`):
  `-- --setting-shot=out.png` (пишет out_hero.png, out_plants.png, out_item.png, out_shop.png).
  Магазин и инвентарь — `scripts/shop.gd`, `scripts/inventory.gd` (оверлеи, общие для подготовки и боя);
  в бою окно сразу: `-- --open=inventory|shop|upgrade|pause`; экран достижений: `-- --achievement-shot=out.png`.
  Окна информации подготовки — `scripts/info_popups.gd`, 3D-превью героя — `scripts/hero_preview.gd`.
  Биржа листьев (вкладка LEAF) и достижения — `pw::Progress` (`leaf_price`, `add_record`, `check_achievements`). Предметы в бою — `World::use_item`.
  HUD боя: полоса скиллов/предметов и окно прокачки — `scripts/battle_hud.gd`; отладочный текст — F1.
  Бесконечный режим — `scripts/infinity.gd`, бой `-- --play=0`. Комикс-концовка (порта нет в оригинале) — `scripts/ending.gd`: картинки
  кладутся в `data_ref/`, `python3 tools/comic_pack.py` режет их в `data_ref/comic/`; пока без них сцена пропускается.
- Движение: юниты занимают клетки (`Grid::occupy`, область тайлы·2 детальных клеток); дальний путь — по
  препятствиям, ближний (`Grid::local_path`, окно 16×16) — в обход занятых клеток (`World::move_towards`).
- Бот-герой `core/src/bot.cpp` (`pw::HeroBot`) играет только приказами игрока; в сцене — клавиша A или `-- --auto=1`
  (без окна: `godot --headless --path . -- --auto=1 --speed=8` печатает `result:` и выходит).
- Godot 4.7.2 из Steam: `~/.local/share/Steam/steamapps/common/Godot Engine/godot.x11.opt.tools.64`.
  Снимок без ручной игры: `godot --path . -- --shot=out.png --shot-at=8 [--zoom=0.6 --speed=3 --stage=stage_002 --hero=2]`
  (открывает окно на пару секунд). Отладка модели: `godot --headless --path . -s tools/dump_model.gd -- leafy`.

## Реверс
- `tools/re/decompile.sh <APK>` → `re/libGame_s.c` (Ghidra, строки и константы подставлены; база Ghidra 0x10000).
  `tools/re/fn.sh 'Class::Method'` — функция. C++-символы в libGame.so не вырезаны.
- ABI soft-float: Ghidra теряет float-аргументы (`extraout_s0`) — смотреть дизассемблер (`llvm-objdump --triple=thumbv7`, адрес − 0x10000).
- Механики, взятые из кода, помечать ссылкой на функцию оригинала; не найденные — комментарием «свободный параметр».

## Соглашения
- Мир в пикселях оригинала (тайл 32 px), в Godot 1 тайл = 1 единица. Оси игры (X, Y по карте, Z вверх) → Godot (X, Z, Y).
- Модели: локальная вершина = v + pivot части; кватернион `x y z w`; UV без переворота.

## Правила
- Документация и devlog — вне репозитория: `/home/gillbert/Obsidian/PORT/PlantsWar/` (`index.md`, `todo.md`,
  заметки `YYYY-MM-DD-описание.md`). В репозитории `.md`, кроме этого файла, быть не должно.
- Бэкап: bare-репозиторий `/run/media/gillbert/Vol_Yar_NTP/BACKUPS/plants-war.git`, remote `hdd`.
