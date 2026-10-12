extends Node
## Связь между сценами: какую стадию карта мира отдала в бой. Прогресс живёт в файле сохранения
## (pw::Progress), сцены читают и пишут его через PWGame.

const SAVE_PATH := "user://save.xml"
const OPTION_PATH := "user://option.cfg"
const DATA_DIR := "res://data"

var from_map := false  # бой запущен с карты мира: итоги идут в сохранение
var infinity := false  # бой — бесконечный режим (stage_000); итоги идут в сохранение, как с карты
var stage := 1
var difficulty := 0  # 0 normal, 1 hard, 2 hell
## Настройки (PlayManager::SaveOption): музыка и звуки. Вибрация и push не переносятся.
var bgm := true
var fx := true
var _sounds := {}  # имя -> AudioStreamWAV (кэш звуков)


func _ready() -> void:
	for b in ["Music", "SFX"]:
		if AudioServer.get_bus_index(b) < 0:
			AudioServer.add_bus()
			AudioServer.set_bus_name(AudioServer.bus_count - 1, b)
	var cfg := ConfigFile.new()
	if cfg.load(OPTION_PATH) == OK:
		bgm = cfg.get_value("sound", "bgm", true)
		fx = cfg.get_value("sound", "fx", true)
	_apply_option()
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--scene-shot="):
			_scene_shot.call_deferred(a.trim_prefix("--scene-shot="))


## Проверка экранов: `godot --path . res://scenes/X.tscn -- --scene-shot=out.png [--call=метод,метод:арг]
## [--shot-at=с]` — вызвать методы сцены по очереди (с одним аргументом после ":" — число или строка), снять окно и выйти.
func _scene_shot(path: String) -> void:
	var at := 1.5
	var calls: PackedStringArray = []
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--shot-at="):
			at = float(a.trim_prefix("--shot-at="))
		elif a.begins_with("--call="):
			calls = a.trim_prefix("--call=").split(",")
	await get_tree().create_timer(0.5).timeout
	for c in calls:
		var m := c.split(":", true, 1)
		if m.size() == 2:
			get_tree().current_scene.call(m[0], m[1].to_int() if m[1].is_valid_int() else m[1])
		else:
			get_tree().current_scene.call(c)
		await get_tree().create_timer(0.3).timeout
	await get_tree().create_timer(at).timeout
	get_viewport().get_texture().get_image().save_png(path)
	get_tree().quit()


## PlayManager::SetEnableBGM / SetEnableEffect.
func set_option(bgm_on: bool, fx_on: bool) -> void:
	bgm = bgm_on
	fx = fx_on
	_apply_option()
	var cfg := ConfigFile.new()
	cfg.set_value("sound", "bgm", bgm)
	cfg.set_value("sound", "fx", fx)
	cfg.save(OPTION_PATH)


func _apply_option() -> void:
	AudioServer.set_bus_mute(AudioServer.get_bus_index("Music"), not bgm)
	AudioServer.set_bus_mute(AudioServer.get_bus_index("SFX"), not fx)


## Звук из Sound/<name>.wav: одноразовый плеер под parent на шине SFX.
func play_sound(parent: Node, name: String, volume_db := 0.0) -> void:
	if name == "":
		return
	var stream: AudioStream = _sounds.get(name)
	if stream == null and not _sounds.has(name):
		var path := data_dir() + "/Sound/" + name + ".wav"
		stream = AudioStreamWAV.load_from_file(path) if FileAccess.file_exists(path) else null
		_sounds[name] = stream
	if stream == null:
		return
	var p := AudioStreamPlayer.new()
	p.stream = stream
	p.volume_db = volume_db
	p.bus = "SFX"
	parent.add_child(p)
	p.play()
	p.finished.connect(p.queue_free)


## Музыка из Sound/<file> на шине Music. player — свой плеер сцены, иначе создаётся под parent.
func play_music(parent: Node, file: String, loop := true, player: AudioStreamPlayer = null) -> AudioStreamPlayer:
	var path := data_dir() + "/Sound/" + file
	if not FileAccess.file_exists(path):
		return player
	if player == null:
		player = AudioStreamPlayer.new()
		player.volume_db = -10.0
		parent.add_child(player)
	var s := AudioStreamMP3.load_from_file(path)
	s.loop = loop
	player.stream = s
	player.bus = "Music"
	player.play()
	return player


## --save=путь — другой файл сохранения (проверки не трогают настоящее).
func save_path() -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--save="):
			return a.trim_prefix("--save=")
	return ProjectSettings.globalize_path(SAVE_PATH)


## Папка собранной игры (рядом с исполняемым файлом); в редакторе — "" (там данные лежат в проекте).
func game_dir() -> String:
	return "" if OS.has_feature("editor") else OS.get_executable_path().get_base_dir()


## Ресурсы: рядом с проектом (res://data, разработка), рядом с исполняемым файлом (data/, готовая папка игры)
## или импортированные из APK в user://data (сборка без ресурсов).
func data_dir() -> String:
	if DirAccess.dir_exists_absolute(ProjectSettings.globalize_path(DATA_DIR)):
		return ProjectSettings.globalize_path(DATA_DIR)
	var g := game_dir()
	if g != "" and FileAccess.file_exists(g + "/data/Data/unit_list.xml"):
		return g + "/data"
	return ProjectSettings.globalize_path(ApkImport.OUT)


func has_data() -> bool:
	var g := game_dir()
	return DirAccess.dir_exists_absolute(ProjectSettings.globalize_path(DATA_DIR)) \
			or (g != "" and FileAccess.file_exists(g + "/data/Data/unit_list.xml")) or ApkImport.is_installed()


func start_battle(stage_num: int, diff: int) -> void:
	from_map = true
	infinity = stage_num == 0  # --play=0: бесконечный режим (проверки)
	stage = stage_num
	difficulty = diff
	get_tree().change_scene_to_file("res://scenes/battle.tscn")


## Комикс-концовка (порт; в оригинале её нет): после первой победы на стадии 100, затем меню.
func to_ending() -> void:
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/ending.tscn")


## InfinityScene: окно бесконечного режима с лучшим счётом и кнопкой старта.
func to_infinity() -> void:
	from_map = false
	infinity = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/infinity.tscn")


## InfinityScene::TouchEnd "start": бой на stage_000.
func start_infinity() -> void:
	from_map = true
	infinity = true
	stage = 0
	difficulty = 0
	get_tree().change_scene_to_file("res://scenes/battle.tscn")


## Подготовка к бою (герой, отряд) выбранной стадии.
func to_setting(stage_num: int, diff: int) -> void:
	from_map = false
	infinity = false
	stage = stage_num
	difficulty = diff
	get_tree().change_scene_to_file("res://scenes/setting.tscn")


func to_logo() -> void:
	get_tree().change_scene_to_file("res://scenes/logo.tscn")


func to_menu() -> void:
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/menu.tscn")


func to_intro() -> void:
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/intro.tscn")


## Обучение после интро (IntroScene::PopupMethod, «да»): стадии tutorial_001..006 подряд, затем карта мира.
## tutorial — номер текущей стадии обучения (0 — не обучение).
var tutorial := 0
const TUTORIAL_STAGES := 6
## Награда за обучение (свободный параметр, как набор отказавшегося: tutorial_start обещает награду).
const TUTORIAL_REWARD := [[1, 3], [2, 3], [3, 4], [5, 6]]


func start_tutorial(_game: PWGame) -> void:
	tutorial = 1
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/battle.tscn")


## Итог стадии обучения: победа — следующая стадия или (после последней) награда и карта; поражение — заново.
func finish_tutorial_stage(win: bool, game: PWGame) -> void:
	if win:
		tutorial += 1
	if tutorial > TUTORIAL_STAGES:
		tutorial = 0
		for it in TUTORIAL_REWARD:
			game.add_item(it[0], it[1])
		game.save_progress(save_path())
		to_worldmap()
		return
	get_tree().reload_current_scene()


func to_guide() -> void:
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/guide.tscn")


func to_achievement() -> void:
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/achievement.tscn")


func to_worldmap() -> void:
	from_map = false
	infinity = false
	get_tree().change_scene_to_file("res://scenes/worldmap.tscn")
