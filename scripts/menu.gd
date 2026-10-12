extends Control
## Главное меню (MenuScene, раскладка main_ui): CONTINUE / NEW GAME, достижения со счётчиком
## неполученных наград, настройки (option_ui: музыка, звуки, сброс игры).
## Кнопки сетевых сервисов (web, gift, policy, morecoin) не переносятся.

const UiView := preload("res://scripts/ui_view.gd")

var game := PWGame.new()
var models := PWModels.new()
var ui: UiView
var popup: UiView
var option: UiView
var credit: UiView
var has_save := false
var _popup_ok := Callable()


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
	option = _make("option_ui")
	option.visible = false
	credit = _make("credit_ui")
	credit.visible = false
	for n in ["version_kr", "txt4_1_kr", "txt4_2_kr", "txt_cscode_kr", "cscode_kr", "credit_txt_kr"]:
		credit.show_item(n, false)  # корейский вариант (GetCountryCode == 1) не нужен
	credit.set_text("version", "v1.5.0")
	credit.set_text("cscode", "-")
	credit.pressed.connect(func(_n: String) -> void: credit.visible = false)
	popup = _make("popup_ui")
	popup.visible = false
	ui.pressed.connect(_on_button)
	option.pressed.connect(_on_option)
	popup.pressed.connect(_on_popup)
	for n in ["web", "gift", "policy", "morecoin", "logo_kr"]:
		ui.show_item(n, false)
	for n in ["vibration_on", "vibration_off", "vib_txt"]:
		option.show_item(n, false)
	_show_save_buttons()
	ui.set_text("resume_txt", "CONTINUE")
	ui.set_text("newgame_txt", "NEW GAME")
	ui.set_text("ranking_txt", "INFINITY")
	ui.set_text("achievement_txt", "ACHIEVEMENT")
	ui.set_text("version", "Plants War — PC port" + ("   [N] New game" if has_save else ""))
	var unclaimed := 0
	for a in game.get_achievements():
		unclaimed += int(bool(a.done) and not bool(a.got))
	ui.show_item("achievement_num", unclaimed > 0)
	ui.set_text("achievement_num", str(unclaimed))
	_play_music("menu.mp3")


## MenuScene::MenuScene: CONTINUE при сохранении, иначе NEW GAME; INFINITY — только при сохранении.
func _show_save_buttons() -> void:
	for n in ["resume", "resume_txt", "ranking", "ranking_txt"]:
		ui.show_item(n, has_save)
	ui.show_item("newgame", not has_save)
	ui.show_item("newgame_txt", not has_save)


func _make(layout: String) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	add_child(v)
	return v


func _draw() -> void:
	SideFill.draw(self, size, 320.0 * size.y / 480.0)


func _on_button(name: String) -> void:
	_play_sound("interface_button")
	match name:
		"resume":
			Session.to_worldmap()
		"newgame":
			# PlayManager::InitData и сюжетное интро.
			game.reset_progress()
			game.save_progress(Session.save_path())
			Session.to_intro()
		"ranking":
			Session.to_infinity()
		"info":
			# MenuScene::TouchEnd "info": титры credit_ui по центру экрана.
			credit.visible = true
		"achievement":
			Session.to_achievement()
		"option":
			_open_option()
		"guide":
			Session.to_guide()


## MenuScene::PopupOptionUI: из пары bgm_on/bgm_off (и effect_*) видна кнопка текущего состояния.
func _open_option() -> void:
	option.visible = true
	option.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	option.show_item("bgm_on", Session.bgm)
	option.show_item("bgm_off", not Session.bgm)
	option.show_item("effect_on", Session.fx)
	option.show_item("effect_off", not Session.fx)


func _on_option(name: String) -> void:
	_play_sound("interface_button")
	match name:
		"close":
			option.visible = false
		"bgm_on", "bgm_off":
			Session.set_option(name == "bgm_off", Session.fx)
			_open_option()
		"effect_on", "effect_off":
			Session.set_option(Session.bgm, name == "effect_off")
			_open_option()
		"reset":
			_ask(game.text("game_reset"), _reset_game)


## MenuScene::PopupMethod(1): InitData, удаление сохранения, сообщение game_reset_ok.
func _reset_game() -> void:
	game.reset_progress()
	DirAccess.remove_absolute(Session.save_path())
	has_save = false
	option.visible = false
	_show_save_buttons()
	ui.show_item("achievement_num", false)
	popup.show_popup(game.text("game_reset_ok"), false)
	_popup_ok = Callable()


func _ask(text: String, on_ok: Callable) -> void:
	popup.show_popup(text, true)
	_popup_ok = on_ok


func _on_popup(name: String) -> void:
	popup.visible = false
	if name == "ok" and _popup_ok.is_valid():
		_popup_ok.call()


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT and ui:
		var v: UiView = popup if popup.visible else credit if credit.visible else option if option.visible else ui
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
			KEY_N:
				# Порт: новая игра при существующем сохранении — с подтверждением, затем интро и обучение.
				if has_save and not popup.visible and not option.visible and not credit.visible:
					_ask(game.text("game_reset"), func() -> void: _on_button("newgame"))
			KEY_ESCAPE:
				if popup.visible:
					_on_popup("cancel")
				elif credit.visible:
					credit.visible = false
				elif option.visible:
					option.visible = false
				else:
					get_tree().quit()


func _play_music(file: String) -> void:
	Session.play_music(self, file)


func _play_sound(n: String) -> void:
	Session.play_sound(self, n)
