# CLAUDE.md

Порт Plants War (Gamevil, Android 1.5.0, 2013) на ПК: Godot 4.7 + C++.
Ядро `core/` — чистый C++20 без Godot (данные, сетка/A*, симуляция боя); `gdext/` — GDExtension
(`PWGame` — симуляция, `PWModels` — 3D-модели/анимации/земля); `scenes/` и `scripts/` — отрисовка, ввод, HUD.

## Сборка и проверка
- Сборка для Linux (~77 МБ): `tools/export_linux.sh` → `build/export/linux/` (`start.sh` + `PlantsWar.x86_64` + `.pck` + `libplantswar.so`).
  Нужны шаблоны экспорта Godot 4.7.2 (`~/.local/share/godot/export_templates/4.7.2.stable/linux_release.x86_64`). Расширение для экспорта собирается
  отдельно с godot-cpp `template_release` (`build_rel/`): debug-сборка с release-шаблоном падает (порча кучи). `data*/` в сборку не входят —
  игрок импортирует свой APK при первом запуске. Windows не поддерживается. Лист карты — `assets/worldmap/map_hN.png` из `tools/map_blender.py`
  (`blender -b -P tools/map_blender.py -- --sheet 1 --out assets/worldmap/map_h1.png --scale 4 --samples 128`; готов только лист 1).
- Готовая папка игры для личного запуска: `tools/make_game_folder.sh "/путь/Games/Plants War"` (exe + `data/` + `data_hd/` + `data_ref/comic/` рядом; `Session.game_dir()`).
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
  Магазин (окно под ПК, не раскладка оригинала; ←/→ вкладки, ↑/↓ выбор, Enter купить, Esc закрыть) и инвентарь — `scripts/shop.gd`, `scripts/inventory.gd` (оверлеи, общие для подготовки и боя);
  в бою окно сразу: `-- --open=inventory|shop|upgrade|pause`; экран достижений: `-- --achievement-shot=out.png`.
  Окна информации подготовки — `scripts/info_popups.gd`, 3D-превью героя — `scripts/hero_preview.gd`.
  Биржа листьев (вкладка LEAF) и достижения — `pw::Progress` (`leaf_price`, `add_record`, `check_achievements`). Предметы в бою — `World::use_item`.
  HUD боя: полоса скиллов/предметов и окно прокачки — `scripts/battle_hud.gd`; отладочный текст — F1.
  Обучение — `scripts/tutorial.gd` (`Session.tutorial` 1..6, проверка `-- --tutorial=N [--auto=1]`); первый запуск без ресурсов —
  `scenes/import.tscn` (`scripts/apk_import.gd`, данные в `user://data`; `--apk=путь`); широкий экран — `scripts/side_fill.gd`, `UiView.zoom/edge_x/anchor_y`.
  Бесконечный режим — `scripts/infinity.gd`, бой `-- --play=0`. Комикс-концовка (порта нет в оригинале) — `scripts/ending.gd`: картинки
  кладутся в `data_ref/`, `python3 tools/comic_pack.py` режет их в `data_ref/comic/`; пока без них сцена пропускается.
- Карта мира — горизонтальная (свободный параметр порта): лист 320×1024 поворачивается на 90° по часовой в рантайме
  (`worldmap.gd`, `_sheet_texture`; «COMING SOON» листа 2 затирается), стадии (x, y) → (−y, x), прокрутка по X, панели сжаты
  HUD_ZOOM и прижаты к краям (`UiView.bottom_from/edge_x/anchor_y`).
- Тексты UI: `godot --headless --path . -s tools/text_audit.gd [-- --verbose]` — проверка по всем раскладкам, худшим строкам
  (string_table, литералы, числа предельной разрядности) и набору масштабов окна, что надпись не вылезает из плашки/ячейки/
  бюджета высоты и не налезает на соседние; код выхода 1 при ошибках. Длинные тексты ужимает/обрезает `UiView.fit_wrapped`.
  Числа, `max_h`, позиции, которые задают сцены, продублированы в таблицах аудита — менять вместе.
- Награда миссии: первая победа — таблица стадии (`Progress::settle`); повторная — вся та же таблица (и leaf, и sp), без скидки
  (свободный параметр порта: у оригинала «no_reward»).
  Экран итогов ставит в `reward_ani` иконку награды из `item_icon_ani` (ClearUI).
- Экономика порта — `core/include/pw/tuning.hpp` (`pw::tune`): цены в золоте ×0.4, в листьях ×0.5, биржа 30 золота/лист (оригинал 80),
  продажа листьев ужата вместе с биржей (иначе купить-продать = золото из воздуха). `PW_NO_TUNING=1` — цены оригинала;
  `./build/pw_tests data economy [этап]` печатает «боёв до покупки» (до/после). Тесты прогресса идут на данных оригинала.
- Цели миссий (свободный параметр порта) — `ObjType` в `core/include/pw/data.hpp`, таблица в `apply_port_objective` (`data.cpp`): с этапа 20 по кругу
  Survive / Capture / Destroy / Escort / Boss / Capture (этапы 1..19 — как в оригинале, их рекорды в сейве считались по сносу базы);
  логика — `World::setup_objective/update_objective/objective_goal`, HUD — `scripts/objective_hud.gd`. При любой цели, кроме Destroy, святилище
  зверей неуязвимо, а автономные растения и звери идут к точке цели, а не на святилище. `PW_NO_OBJECTIVES=1` — всюду «снести святилище».
- Большие карты (свободный параметр порта) — `core/src/mapgen.cpp`: на этапах с 20-го карта в памяти по строке `gen:<layout>:<WxH>:<seed>:<biome>:<башни>`
  (`GameData::load_map`), layout triple/river/ring/fork, биом по номеру этапа (лес/зима/пустыня); слой земли `MapData::ground` (0 трава, 1 дорога, 2 лес — непроходим),
  площадки `MapData::spots` для Capture. Текстуру земли запекает `PWModels::build_ground` (`bake_ground`). `PW_NO_BIGMAPS=1` — карты оригинала.
  Проверка: `./build/pw_tests data mapgen [каталог с .ppm]` (160 карт: связность по тому же `Grid`, детерминизм).
- Повадки зверей (свободный параметр порта, без новых врагов) — `enemy_roles`/`update_roles`/`find_target` в `world.cpp`, роль выводится из статов и имени:
  флангеры (ближний бой, скорость ≥ 90) бьют слабых и стрелков; кайт (стрелки без толстой брони) отходят при перезарядке; ярость (ближний бой, HP ≥ 250) при HP < 35 %;
  стая (dog, madwolf, mouse, ...) +12 % атаки за сородича рядом; охотники (raven, tiger, ...) выбирают героя; герой у святилища зверей стягивает зверей в радиусе;
  на больших картах часть волны идёт через площадку (`Unit::waypoint`). Опыт за убийства не режется (фарм — осознанно приятная часть игры).
  `PW_NO_ROLES=1` — звери как в оригинале; `PW_SEED=N` — другой seed боя (разброс баланса: гонять `campaign 1 100` по нескольким seed, один прогон шумит ±5 этапов).
- Приказы растениям (RTS, свободный параметр порта): `World::order_units`, `Cmd` в `world.hpp`; выделение, рамка и клавиши Q/E/X/C/B, F2–F5 — `scripts/squad.gd`;
  скиллы героя целятся в самое весомое скопление зверей у клика (`use_skill`, `kAimSearch`); выбор точки — мигающий прицел и надпись сверху. ПКМ по земле — идти и встать в оборону (`Cmd::Stand`: бьёт в пределах `kGuardLeash` от якоря, не гонится, возвращается на место); Q — атаковать базу (`Auto`);
  Ctrl+ПКМ — атака-движение, по зверю — фокус; те же приказы — кнопками слева внизу (`squad.gd`, `_buttons`); миникарта принимает приказы и камеру.
- Движение: юниты занимают клетки (`Grid::occupy`, область тайлы·2 детальных клеток); дальний путь — по
  препятствиям, ближний (`Grid::local_path`, окно 16×16) — в обход занятых клеток (`World::move_towards`).
- Бот-герой `core/src/bot.cpp` (`pw::HeroBot`) играет только приказами игрока; в сцене — клавиша T или `-- --auto=1`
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
