extends Control
## Карта мира (WorldmapScene оригинала): два листа по 50 стадий, прокрутка по вертикали, выбор стадии
## и сложности, запуск боя. Экран 320×480 оригинала масштабируется по высоте окна и стоит по центру.

const UiView := preload("res://scripts/ui_view.gd")
const VW := 320.0
const VH := 480.0
const ANI := "main_ani"
const TICK_MS := 17.0
## WorldmapScene::Draw: лист карты в (W/2 − 1, H − 695 + прокрутка), стадия — в (W/2 + x, H − 695 + y + прокрутка);
## карта видна выше нижней панели (H − 195), прокрутка в [0, 1245 − H].
const MAP_TOP := VH - 695.0
const MAP_BOTTOM := VH - 195.0
const SCROLL_MAX := 1245.0 - VH
const SHEET := 50
const TAP_SLOP := 6.0  # px экрана 320×480: дальше — прокрутка, а не нажатие

var game := PWGame.new()
var models := PWModels.new()
var progress := {}
var stages: Array = []  # worldmap_data: {num, x, y}
var sheet := 1  # WorldmapScene+0x30: 1 — стадии 1–50, 2 — 51–100
var scroll := 0.0  # WorldmapScene+0x38
var stage := 1
var difficulty := 0
var textures: Array = []
var tick := 0
var _acc := 0.0
var _drag_from := Vector2.ZERO
var _drag_moved := 0.0
var _dragging := false
var _from_top := false  # кнопки next/back есть в обеих раскладках: верхняя листает карту
var top: UiView
var bottom: UiView
var story_layer: Control
var story_tick := -1  # WorldmapScene::NextMap2: сюжетная картинка story_2_image; < 0 — не показывается


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	# Запуск боя из командной строки (проверки, снимки): карта не нужна.
	# --play=N[,сложность] — бой стадии N как с карты мира, с итогами в сохранение.
	var args := OS.get_cmdline_user_args()
	for a in args:
		if a.begins_with("--setting-shot="):
			(func(): Session.to_setting(1, 0)).call_deferred()
			return
		if a.begins_with("--play="):
			var v := a.trim_prefix("--play=").split(",")
			(func(): Session.start_battle(int(v[0]), int(v[1]) if v.size() > 1 else 0)).call_deferred()
			return
	for a in args:
		if a.begins_with("--stage=") or a.begins_with("--auto=") or a.begins_with("--shot="):
			get_tree().change_scene_to_file.call_deferred("res://scenes/battle.tscn")
			return
	var dir := Session.data_dir()
	if not DirAccess.dir_exists_absolute(dir) or not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры. Запусти: python3 tools/import_apk.py <путь к APK>")
		return
	if not game.load_progress(Session.save_path()):
		push_error("Сохранение не читается: " + game.error())
	stages = game.get_worldmap()
	var info: Dictionary = models.ani_movie_info(ANI, "map")
	textures = info.get("textures", [])
	top = _make_ui("map_top_ui")
	bottom = _make_ui("map_bottom_ui")
	progress = game.get_progress()
	stage = int(progress.stage)
	difficulty = int(progress.difficulty)
	_set_map(2 if stage > SHEET else 1)
	_set_stage(stage, difficulty)
	_play_music("menu.mp3")
	# --map-shot=путь.png: снимок карты через секунду и выход (визуальная проверка).
	for a in args:
		if a.begins_with("--map-shot="):
			await get_tree().create_timer(1.0).timeout
			await RenderingServer.frame_post_draw
			get_viewport().get_texture().get_image().save_png(a.trim_prefix("--map-shot="))
			get_tree().quit()


func _make_ui(layout: String) -> UiView:
	var v := UiView.new()
	if not v.setup(models, layout):
		v.free()
		return null
	add_child(v)
	v.pressed.connect(_on_button)
	return v


func _play_music(file: String) -> void:
	var path := Session.data_dir() + "/Sound/" + file
	if not FileAccess.file_exists(path):
		return
	var p := AudioStreamPlayer.new()
	var s := AudioStreamMP3.load_from_file(path)
	s.loop = true
	p.stream = s
	p.volume_db = -10.0
	add_child(p)
	p.play()


## WorldmapScene::SetMap: лист, прокрутка к текущей стадии, кнопки листов и счётчики прохождений.
func _set_map(n: int) -> void:
	sheet = n
	var st := _stage_info(stage if (stage - 1) / SHEET + 1 == n else (n - 1) * SHEET + 1)
	scroll = clampf(215.0 - float(st.get("y", 0.0)) + VH * 0.5 - 80.0, 0.0, SCROLL_MAX)
	if top:
		top.show_item("back", sheet == 2)
		top.show_item("next", sheet == 1 and int(progress.clears[0]) >= SHEET)
		top.set_text("normal", "NORMAL : %d" % int(progress.clears[0]))
		top.set_text("hard", "HARD : %d" % int(progress.clears[1]))
		top.set_text("hell", "HELL : %d" % int(progress.clears[2]))
	if bottom:
		bottom.set_text("area_num", str(sheet))


func _stage_info(num: int) -> Dictionary:
	for s in stages:
		if int(s.num) == num:
			return s
	return {}


func _record(num: int) -> Dictionary:
	return progress.stages[num - 1] if num >= 1 and num <= progress.stages.size() else {}


func _diff_open(rec: Dictionary, d: int) -> bool:
	return bool(rec.open) if d == 0 else bool(rec.hard_open) if d == 1 else bool(rec.hell_open)


## WorldmapScene::SetStage: выбранная стадия и сложность — название, звёзды, рекорд, вкладки.
func _set_stage(num: int, d: int) -> void:
	var rec := _record(num)
	if rec.is_empty() or not _diff_open(rec, d):
		return
	stage = num
	difficulty = d
	game.select_stage(num, d)
	if bottom == null:
		return
	bottom.set_text("stage_name", "STAGE %2d" % num)
	var grade := int(rec.grade[d])
	for i in 3:
		bottom.show_item("bigstar%d" % (i + 1), grade > i)
	bottom.set_text("point_num", "%d P" % int(rec.best[d]))
	var names := ["normal", "hard", "hell"]
	for i in 3:
		var sel := i == d
		bottom.show_item("tab_" + names[i], sel)
		bottom.show_item("tab_%s_off" % names[i], not sel)
		bottom.show_item(names[i] + "_txt", sel)
		bottom.show_item(names[i] + "2_txt", not sel)
	bottom.show_item("tab_hard_lock", not bool(rec.hard_open))
	bottom.show_item("tab_hell_lock", not bool(rec.hell_open))
	bottom.set_text("back_txt", "BACK")
	bottom.set_text("next_txt", "OK")


func _on_button(name: String) -> void:
	match name:
		"tab_normal_off":
			_set_stage(stage, 0)
		"tab_hard_off":
			_set_stage(stage, 1)
		"tab_hell_off":
			_set_stage(stage, 2)
		"next":
			if _from_top:
				_next_map2()
			else:
				_start()
		"back":
			if _from_top:
				_set_map(1)
			else:
				Session.to_menu()  # WorldmapScene "back" — в главное меню


## WorldmapScene::NextMap2: в первый раз — картинка второй области (story_2_image, SetImageViewMode),
## касание — дальше; потом лист 2 со стадии 51.
func _next_map2() -> void:
	if not bool(progress.get("story2_seen", false)):
		game.set_story2_seen()
		game.save_progress(Session.save_path())
		progress = game.get_progress()
		story_tick = 0
		return
	_set_map(2)


func _start() -> void:
	game.save_progress(Session.save_path())
	Session.to_setting(stage, difficulty)


func _process(delta: float) -> void:
	_acc += delta * 1000.0
	while _acc >= TICK_MS:
		_acc -= TICK_MS
		tick += 1
		if story_tick >= 0:
			story_tick += 1
	queue_redraw()
	if story_layer == null and models:
		story_layer = Control.new()
		story_layer.set_anchors_preset(Control.PRESET_FULL_RECT)
		story_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
		story_layer.draw.connect(func(): _draw_story(story_layer))
		add_child(story_layer)
	if story_layer:
		story_layer.visible = story_tick >= 0
		if story_layer.visible:
			story_layer.queue_redraw()


# --- экран 320×480 ---

func _scale() -> float:
	return size.y / VH


func _to_screen(p: Vector2) -> Vector2:
	var s := _scale()
	return Vector2(size.x * 0.5 + (p.x - VW * 0.5) * s, p.y * s)


func _to_virtual(p: Vector2) -> Vector2:
	var s := _scale()
	return Vector2((p.x - size.x * 0.5) / s + VW * 0.5, p.y / s)


func _draw() -> void:
	var s := _scale()
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)
	_draw_movie("bg_default", 0, _to_screen(Vector2(VW * 0.5, VH * 0.5)), s, false)
	# Лист карты и стадии — только выше нижней панели (DrawManager::Scissor).
	var clip := Rect2(_to_screen(Vector2(0, 0)), Vector2(VW, MAP_BOTTOM) * s)
	_draw_movie("map2" if sheet == 2 else "map", 0, _to_screen(Vector2(VW * 0.5 - 1, MAP_TOP + scroll)), s, false, clip)
	var first := (sheet - 1) * SHEET + 1
	for st in stages:
		var num := int(st.num)
		if num < first or num >= first + SHEET:
			continue
		var at := _to_screen(Vector2(VW * 0.5 + float(st.x), MAP_TOP + float(st.y) + scroll))
		_draw_stage(num, at, s, clip)


## Значок стадии (worldmap_stage.xml, состояние — WorldmapScene::LoadWorldmapData):
## закрыта — замок; открыта, но normal не пройден — "now"; пройдена — "clear" и медаль:
## бронза — normal, серебро — normal на 3 звезды и пройден hard, золото — hard на 3 и пройден hell.

## Сюжетная картинка поверх карты: ролик area2_1 из story_2_ani по центру, масштаб по высоте.
func _draw_story(c: Control) -> void:
	c.draw_rect(Rect2(Vector2.ZERO, c.size), Color.BLACK)
	var info: Dictionary = models.ani_movie_info("story_2_ani", "area2_1")
	if info.is_empty():
		return
	var tex: Array = info.textures
	var n := maxi(1, int(info.length))
	var s := _scale()
	var f: PackedFloat32Array = models.ani_movie_frame("story_2_ani", "area2_1", mini(story_tick, n - 1))
	for k0 in f.size() / 7:
		var k := k0 * 7
		var tx: Texture2D = tex[int(f[k])]
		c.draw_set_transform(c.size * 0.5 + Vector2(f[k + 1], f[k + 2]) * s, deg_to_rad(f[k + 5]), Vector2(f[k + 3], f[k + 4]) * s)
		c.draw_texture(tx, -tx.get_size() * 0.5, Color(1, 1, 1, clampf(f[k + 6], 0, 1)))
	c.draw_set_transform(Vector2.ZERO)

func _draw_stage(num: int, at: Vector2, s: float, clip: Rect2) -> void:
	var rec := _record(num)
	if rec.is_empty():
		return
	if num == stage:
		_draw_movie("map_ring", tick, at, s, true, clip)
	var g: Array = rec.grade
	if not bool(rec.open):
		_draw_movie("map_lock", 0, at, s, false, clip)
	elif int(g[0]) == 0:
		_draw_movie("map_select", tick, at, s, false, clip)
	else:
		_draw_movie("map_clear", tick, at, s, false, clip)
		var medal := "map_bronze"
		if int(g[0]) == 3 and int(g[1]) > 0:
			medal = "map_gold" if int(g[1]) == 3 and int(g[2]) > 0 else "map_silver"
		_draw_movie(medal, 0, at + Vector2(0, -4) * s, s, false, clip)


func _draw_movie(movie: String, t: int, origin: Vector2, s: float, repeat: bool, clip := Rect2()) -> void:
	var info: Dictionary = models.ani_movie_info(ANI, movie)
	var length := int(info.get("length", 0))
	if length <= 0:
		return
	var frame := t % length if repeat else mini(t, length - 1)
	var f: PackedFloat32Array = models.ani_movie_frame(ANI, movie, frame)
	for i in f.size() / 7:
		var k := i * 7
		var ti := int(f[k])
		if ti >= textures.size() or textures[ti] == null:
			continue
		var tex: Texture2D = textures[ti]
		var pos := origin + Vector2(f[k + 1], f[k + 2]) * s
		var sc := Vector2(f[k + 3], f[k + 4]) * s
		var half := tex.get_size() * 0.5
		var col := Color(1, 1, 1, clampf(f[k + 6], 0, 1))
		if clip.has_area() and is_zero_approx(f[k + 5]):
			# Обрезка по прямоугольнику: часть текстуры, попавшая в clip (поворота у карты нет).
			var r := Rect2(pos - half * sc, tex.get_size() * sc)
			var vis := r.intersection(clip)
			if not vis.has_area():
				continue
			var src := Rect2((vis.position - r.position) / sc, vis.size / sc)
			draw_set_transform(Vector2.ZERO)
			draw_texture_rect_region(tex, vis, src, col)
			continue
		draw_set_transform(pos, deg_to_rad(f[k + 5]), sc)
		draw_texture(tex, -half, col)
	draw_set_transform(Vector2.ZERO)


func _gui_input(event: InputEvent) -> void:
	if story_tick >= 0:
		if event is InputEventMouseButton and event.pressed:
			story_tick = -1
			stage = SHEET + 1
			_set_map(2)
		return
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		if event.pressed:
			_from_top = false
			for ui: UiView in [bottom, top]:
				if ui and ui.press(event.position):
					_from_top = ui == top
					return
			var v := _to_virtual(event.position)
			if v.y < MAP_BOTTOM:
				_dragging = true
				_drag_from = event.position
				_drag_moved = 0.0
		else:
			for ui: UiView in [bottom, top]:
				if ui and ui.release(event.position):
					return
			if _dragging and _drag_moved < TAP_SLOP:
				_tap(_to_virtual(event.position))
			_dragging = false
	elif event is InputEventMouseMotion and _dragging:
		var dy: float = event.relative.y / _scale()
		_drag_moved += absf(dy) + absf(event.relative.x / _scale())
		scroll = clampf(scroll + dy, 0.0, SCROLL_MAX)
	elif event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_WHEEL_UP:
				scroll = clampf(scroll + 30.0, 0.0, SCROLL_MAX)
			MOUSE_BUTTON_WHEEL_DOWN:
				scroll = clampf(scroll - 30.0, 0.0, SCROLL_MAX)


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_ENTER, KEY_KP_ENTER:
				_start()
			KEY_ESCAPE:
				Session.to_menu()
			KEY_1, KEY_2, KEY_3:
				_set_stage(stage, event.keycode - KEY_1)


## Нажатие на значок стадии (кнопки "now"/"clear" 34×42): открытая — выбрать, normal.
func _tap(v: Vector2) -> void:
	var first := (sheet - 1) * SHEET + 1
	for st in stages:
		var num := int(st.num)
		if num < first or num >= first + SHEET:
			continue
		var c := Vector2(VW * 0.5 + float(st.x), MAP_TOP + float(st.y) + scroll)
		if absf(v.x - c.x) <= 17.0 and absf(v.y - c.y) <= 21.0:
			if num == stage:
				_start()
			else:
				_set_stage(num, 0)
			return
