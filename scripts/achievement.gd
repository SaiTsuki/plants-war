extends Control
## Достижения (AchievementScene): вкладка ACHIEVEMENT — список с наградами (GET), вкладка MY STATS —
## статистика игрока. Правила — pw::Progress (C++), здесь вид и ввод.
## Списки — ListScrollBar оригинала: достижения 272×(H − 102) от x = −136, строка 78 + зазор 2;
## статистика 320×(H − 102) от (−160, −160), строка 30 + зазор 2. Верх списка достижений (координата Y
## в коде потеряна) — под верхней панелью, y = −188 (свободный параметр).

const UiView := preload("res://scripts/ui_view.gd")
const VH := 480.0
const LIST_AREA := Rect2(-136, -188, 272, 378)
const LIST_ROW := 78.0
const STATS_AREA := Rect2(-160, -160, 320, 378)
const STATS_ROW := 30.0
const GAP := 2.0

var game := PWGame.new()
var models := PWModels.new()
var top: UiView
var bottom: UiView
var popup: UiView
var clip: Control
var rows: Array[UiView] = []
var tab := "achievement"  # achievement | stats
var list: Array = []
var scroll := 0.0
var _dragging := false
var _drag := 0.0
var _music: AudioStreamPlayer


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var dir := Session.data_dir()
	if not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры: " + game.error())
		return
	game.load_progress(Session.save_path())
	clip = Control.new()
	clip.clip_contents = true
	clip.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(clip)
	top = _make("achievement_top_ui")
	bottom = _make("achievement_bottom_ui")
	popup = _make("popup_ui")
	popup.visible = false
	top.pressed.connect(_on_button)
	bottom.pressed.connect(_on_button)
	popup.pressed.connect(func(_n: String): popup.visible = false)
	bottom.set_text("back_txt", "BACK")
	_set_tab("achievement")
	resized.connect(_layout)
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--achievement-shot="):
			var base := a.trim_prefix("--achievement-shot=").trim_suffix(".png")
			for t in ["achievement", "stats"]:
				_set_tab(t)
				await get_tree().create_timer(0.5).timeout
				await RenderingServer.frame_post_draw
				get_viewport().get_texture().get_image().save_png("%s_%s.png" % [base, t])
			get_tree().quit()


func _make(layout: String, parent: Node = self) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	parent.add_child(v)
	return v


func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)
	# Фон — как у подготовки к бою (main_ani "bg_default").
	var info: Dictionary = models.ani_movie_info("main_ani", "bg_default")
	if info.is_empty():
		return
	var tex: Array = info.textures
	var s := size.y / VH
	var f: PackedFloat32Array = models.ani_movie_frame("main_ani", "bg_default", 0)
	for i in f.size() / 7:
		var k := i * 7
		var tx: Texture2D = tex[int(f[k])]
		draw_set_transform(size * 0.5 + Vector2(f[k + 1], f[k + 2]) * s, deg_to_rad(f[k + 5]), Vector2(f[k + 3], f[k + 4]) * s)
		draw_texture(tx, -tx.get_size() * 0.5)
	draw_set_transform(Vector2.ZERO)


func _set_tab(t: String) -> void:
	tab = t
	scroll = 0.0
	for r in rows:
		r.queue_free()
	rows.clear()
	var ach := tab == "achievement"
	list = game.get_achievements() if ach else game.get_stats()
	for i in list.size():
		var r := _make("achievement_list_ui" if ach else "achievement_stats_ui", clip)
		r.pressed.connect(_on_row.bind(i))
		rows.append(r)
	top.show_item("achievemnet_tab", ach)
	top.show_item("achievemnet_tab_off", not ach)
	top.show_item("mystats_tab", not ach)
	top.show_item("mystats_tab_off", ach)
	_refresh()


func _refresh() -> void:
	var done := 0
	var all: Array = list if tab == "achievement" else game.get_achievements()
	for a in all:
		done += int(bool(a.done))
	top.set_text("total", "%d / %d" % [done, all.size()])
	for i in list.size():
		var r := rows[i]
		var e: Dictionary = list[i]
		if tab == "achievement":
			var got := bool(e.got)
			var ready := bool(e.done) and not got
			# Строка — название и описание (как в оригинале); прогресс — к названию, награда — в окне GET.
			var prog := "" if bool(e.done) else "  %d / %d" % [mini(int(e.progress), int(e.value)), int(e.value)]
			r.set_text("name_txt", str(e.title).strip_edges() + prog)
			r.set_text("comment_txt", str(e.info).strip_edges())
			r.show_item("lock", not bool(e.done))
			r.show_item("unlock", got)
			r.show_item("get", ready)
			r.show_item("get_txt", ready)
			r.set_text("get_txt", "GET")
		else:
			r.set_text("name_txt", str(e.name))
			r.set_text("num_txt", str(e.value))
	_layout()


func _area() -> Rect2:
	return LIST_AREA if tab == "achievement" else STATS_AREA


func _row_h() -> float:
	return LIST_ROW if tab == "achievement" else STATS_ROW


func _max_scroll() -> float:
	return maxf(0.0, GAP + list.size() * (_row_h() + GAP) - _area().size.y)


## ListScrollBar::AlignIcon: строка по центру области, y = зазор + i·(строка + зазор) + полстроки.
func _layout() -> void:
	var a := _area()
	var sc := size.y / VH
	clip.position = size * 0.5 + a.position * sc
	clip.size = a.size * sc
	for i in rows.size():
		var r := rows[i]
		r.set_anchors_preset(Control.PRESET_TOP_LEFT)
		r.position = -clip.position
		r.size = size
		r.offset = Vector2(a.position.x + a.size.x * 0.5, a.position.y + GAP + i * (_row_h() + GAP) + _row_h() * 0.5 - scroll)


func _on_row(name: String, i: int) -> void:
	if name != "get" or tab != "achievement":
		return
	var e: Dictionary = list[i]
	var err: String = game.claim_achievement(int(e.id))
	if err == "":
		game.save_progress(Session.save_path())
		_play_sound("interface_install")
		popup.visible = true
		popup.set_text("txt", "%s\n%s" % [game.text("achievement_reward"), str(e.reward)])
		popup.show_item("ok", false)
		popup.show_item("ok_txt", false)
		popup.show_item("cancel", false)
		popup.show_item("cancel_txt", false)
		popup.show_item("ok2", true)
		popup.show_item("ok2_txt", true)
		popup.set_text("ok2_txt", "OK")
		list = game.get_achievements()
		_refresh()


func _on_button(name: String) -> void:
	_play_sound("interface_button")
	match name:
		"back":
			Session.to_menu()
		"achievemnet_tab_off":
			_set_tab("achievement")
		"mystats_tab_off":
			_set_tab("stats")


func _play_sound(n: String) -> void:
	var path := Session.data_dir() + "/Sound/" + n + ".wav"
	if not FileAccess.file_exists(path):
		return
	var p := AudioStreamPlayer.new()
	p.stream = AudioStreamWAV.load_from_file(path)
	add_child(p)
	p.play()
	p.finished.connect(p.queue_free)


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP and event.pressed:
			_scroll_by(-40)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN and event.pressed:
			_scroll_by(40)
		elif event.button_index == MOUSE_BUTTON_LEFT:
			var in_list := Rect2(clip.position, clip.size).has_point(event.position)
			if popup.visible:
				if event.pressed: popup.press(event.position)
				else: popup.release(event.position)
				return
			if event.pressed:
				_dragging = true
				_drag = 0.0
				for v: UiView in [top, bottom] + ((rows as Array) if in_list else []):
					if v.press(event.position):
						return
			else:
				_dragging = false
				var tap := _drag < 6.0 and in_list
				for v: UiView in [top, bottom] + (rows as Array):
					var at: Vector2 = event.position if (v == top or v == bottom or tap) else Vector2(-1e6, -1e6)
					if v.release(at):
						return
	elif event is InputEventMouseMotion and _dragging:
		var d: float = event.relative.y / (size.y / VH)
		_drag += absf(d)
		_scroll_by(-d)


func _scroll_by(d: float) -> void:
	scroll = clampf(scroll + d, 0.0, _max_scroll())
	_layout()


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_ESCAPE:
				if popup.visible:
					popup.visible = false
				else:
					Session.to_menu()
			KEY_TAB:
				_set_tab("stats" if tab == "achievement" else "achievement")
