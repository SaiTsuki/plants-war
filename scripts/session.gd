extends Node
## Связь между сценами: какую стадию карта мира отдала в бой. Прогресс живёт в файле сохранения
## (pw::Progress), сцены читают и пишут его через PWGame.

const SAVE_PATH := "user://save.xml"
const DATA_DIR := "res://data"

var from_map := false  # бой запущен с карты мира: итоги идут в сохранение
var stage := 1
var difficulty := 0  # 0 normal, 1 hard, 2 hell


## --save=путь — другой файл сохранения (проверки не трогают настоящее).
func save_path() -> String:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--save="):
			return a.trim_prefix("--save=")
	return ProjectSettings.globalize_path(SAVE_PATH)


func data_dir() -> String:
	return ProjectSettings.globalize_path(DATA_DIR)


func start_battle(stage_num: int, diff: int) -> void:
	from_map = true
	stage = stage_num
	difficulty = diff
	get_tree().change_scene_to_file("res://scenes/battle.tscn")


## Подготовка к бою (герой, отряд) выбранной стадии.
func to_setting(stage_num: int, diff: int) -> void:
	from_map = false
	stage = stage_num
	difficulty = diff
	get_tree().change_scene_to_file("res://scenes/setting.tscn")


func to_menu() -> void:
	from_map = false
	get_tree().change_scene_to_file("res://scenes/menu.tscn")


func to_achievement() -> void:
	from_map = false
	get_tree().change_scene_to_file("res://scenes/achievement.tscn")


func to_worldmap() -> void:
	from_map = false
	get_tree().change_scene_to_file("res://scenes/worldmap.tscn")
