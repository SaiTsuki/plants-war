extends Control
## Главное меню (MenuScene, раскладка main_ui): CONTINUE / NEW GAME, достижения со счётчиком
## неполученных наград. Кнопки сетевых сервисов (web, gift, policy, morecoin) не переносятся.
## Слот INFINITY (бесконечный режим, M5) пока занят кнопкой NEW GAME, когда сохранение уже есть.

const UiView := preload("res://scripts/ui_view.gd")

var game := PWGame.new()
var models := PWModels.new()
var ui: UiView
var popup: UiView
var has_save := false
var _popup_ok := Callable()
var _music: AudioStreamPlayer


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	# Запуски для проверок (--play, --stage, --shot, снимки) обрабатывает карта мира.
	for a in OS.get_cmdline_user_args():
		for k in ["--play=", "--setting-shot=", "--stage=", "--auto=", "--shot=", "--map-shot="]:
			if a.begins_with(k):
				get_tree().change_scene_to_file.call_deferred("res://scenes/worldmap.tscn")
				return
		if a.begins_with("--achievement-shot="):
			get_tree().change_scene_to_file.call_deferred("res://scenes/achievement.tscn")
			return
	var dir := Session.data_dir()
	if not DirAccess.dir_exists_absolute(dir) or not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры. Запусти: python3 tools/import_apk.py <путь к APK>")
		return
	has_save = FileAccess.file_exists(Session.save_path())
	game.load_progress(Session.save_path())
	ui = _make("main_ui")
	popup = _make("popup_ui")
	popup.visible = false
	ui.pressed.connect(_on_button)
	popup.pressed.connect(_on_popup)
	for n in ["web", "gift", "policy", "morecoin", "info", "logo_kr", "option", "guide"]:
		ui.show_item(n, false)
	ui.show_item("resume", has_save)
	ui.show_item("resume_txt", has_save)
	ui.show_item("newgame", not has_save)
	ui.show_item("newgame_txt", not has_save)
	ui.show_item("ranking", has_save)
	ui.show_item("ranking_txt", has_save)
	ui.set_text("resume_txt", "CONTINUE")
	ui.set_text("newgame_txt", "NEW GAME")
	ui.set_text("ranking_txt", "NEW GAME")
	ui.set_text("achievement_txt", "ACHIEVEMENT")
	ui.set_text("version", "Plants War — PC port")
	var unclaimed := 0
	for a in game.get_achievements():
		unclaimed += int(bool(a.done) and not bool(a.got))
	ui.show_item("achievement_num", unclaimed > 0)
	ui.set_text("achievement_num", str(unclaimed))
	_play_music("menu.mp3")


func _make(layout: String) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	add_child(v)
	return v


func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)


func _on_button(name: String) -> void:
	_play_sound("interface_button")
	match name:
		"resume":
			Session.to_worldmap()
		"newgame":
			_new_game()
		"ranking":
			# Сохранение есть — новая игра его сотрёт: переспросить.
			_ask("Start a new game?\nCurrent progress will be lost.", _new_game)
		"achievement":
			Session.to_achievement()


func _new_game() -> void:
	game.reset_progress()
	game.save_progress(Session.save_path())
	Session.to_worldmap()


func _ask(text: String, on_ok: Callable) -> void:
	popup.visible = true
	popup.set_text("txt", text)
	for n in ["ok", "ok_txt", "cancel", "cancel_txt"]:
		popup.show_item(n, true)
	popup.show_item("ok2", false)
	popup.show_item("ok2_txt", false)
	popup.set_text("ok_txt", "OK")
	popup.set_text("cancel_txt", "CANCEL")
	_popup_ok = on_ok


func _on_popup(name: String) -> void:
	popup.visible = false
	if name == "ok" and _popup_ok.is_valid():
		_popup_ok.call()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT and ui:
		var v: UiView = popup if popup.visible else ui
		if event.pressed:
			v.press(event.position)
		else:
			v.release(event.position)


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_ENTER, KEY_KP_ENTER:
				if popup.visible:
					_on_popup("ok")
				else:
					_on_button("resume" if has_save else "newgame")
			KEY_ESCAPE:
				if popup.visible:
					_on_popup("cancel")
				else:
					get_tree().quit()


func _play_music(file: String) -> void:
	var path := Session.data_dir() + "/Sound/" + file
	if not FileAccess.file_exists(path):
		return
	_music = AudioStreamPlayer.new()
	var s := AudioStreamMP3.load_from_file(path)
	s.loop = true
	_music.stream = s
	_music.volume_db = -10.0
	add_child(_music)
	_music.play()


func _play_sound(n: String) -> void:
	var path := Session.data_dir() + "/Sound/" + n + ".wav"
	if not FileAccess.file_exists(path):
		return
	var p := AudioStreamPlayer.new()
	p.stream = AudioStreamWAV.load_from_file(path)
	add_child(p)
	p.play()
	p.finished.connect(p.queue_free)
