extends Control
## Карта мира (WorldmapScene оригинала): два листа по 50 стадий, выбор стадии и сложности, запуск боя.
## Под широкий монитор (свободный параметр порта) лист повёрнут на 90° и лежит горизонтально: стадии идут
## слева направо, прокрутка по X; верхняя и нижняя панели оригинала сжаты (HUD_ZOOM) и прижаты к краям окна.

const UiView := preload("res://scripts/ui_view.gd")
const VW := 320.0
const VH := 480.0
const ANI := "main_ani"
const TICK_MS := 17.0
## WorldmapScene::Draw: лист карты в (W/2 − 1, H − 695 + прокрутка), стадия — в (W/2 + x, H − 695 + y + прокрутка);
## карта видна выше нижней панели (H − 195), прокрутка в [0, 1245 − H].
## Лист — 320×1024; стадии заданы от его центра. Поворот по часовой стрелке: (x, y) → (−y, x).
## Вдоль листа расстояния растянуты (свободный параметр порта: оригинал ужат); тот же коэффициент — в tools/map_blender.py (--stretch).
const LEN_K := 2.5
const SHEET_LEN := 1024.0 * LEN_K
const SHEET_THICK := 320.0
const PANEL_H := 195.0  # высота нижней панели в пикселях 320×480
const HUD_ZOOM := 1.6
## Участки листа 2 с надписью «COMING SOON» и пунктиром (в оригинале — заглушка области): затираются
## вертикальной интерполяцией, иначе после поворота текст лёг бы боком. {x0, y0, x1, y1} в px оригинала.
const SMEAR_AREA2 := [Rect2i(104, 44, 112, 20), Rect2i(0, 66, 320, 9)]
const SHEET := 50
const PAN_SPEED := 560.0  # прокрутка клавишами и краем окна, px листа в секунду
const EDGE_PX := 4.0
## Озеро и щит листа 1 рисуются здесь (вектором), а не в Blender: центр и радиусы в px листа — как lake_params() в tools/map_blender.py.
const LAKE_C := Vector2(109.0 * LEN_K, 82.0)
const LAKE_R := Vector2(24.0 * LEN_K, 40.0)
const COL_LINE := Color(0.86, 0.7, 0.25)
const COL_BACK := Color(0.03, 0.05, 0.03)
const TAP_SLOP := 6.0  # px экрана 320×480: дальше — прокрутка, а не нажатие

var game := PWGame.new()
var models := PWModels.new()
var progress := {}
var stages: Array = []  # worldmap_data: {num, x, y}
var sheet := 1  # WorldmapScene+0x30: 1 — стадии 1–50, 2 — 51–100
var scroll := 0.0  # смещение левого края окна от левого края листа, px листа (WorldmapScene+0x38 — по Y в оригинале)
var _center_pending := true  # прокрутка к выбранной стадии — когда известен размер окна
var _sheets := {}  # лист (1/2) -> повёрнутая текстура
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
var _own_art := {}  # лист -> true, если взят отрисованный в Blender
var _mouse_seen := false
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
	v.zoom = HUD_ZOOM
	v.anchor_y = true
	v.edge_x = layout == "map_top_ui"
	if layout == "map_bottom_ui":
		v.bottom_from = 0.0  # панель и подписи стадии/области — у нижнего края
	add_child(v)
	v.pressed.connect(_on_button)
	return v


func _play_music(file: String) -> void:
	Session.play_music(self, file)


## WorldmapScene::SetMap: лист, прокрутка к текущей стадии, кнопки листов и счётчики прохождений.
func _set_map(n: int) -> void:
	sheet = n
	_center_pending = true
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


## Управление под ПК (свободный параметр): A/D и стрелки двигают карту (Shift — быстрее), курсор у левого/правого края окна — тоже.
func _pan(delta: float) -> void:
	if story_tick >= 0 or _dragging:
		return
	var d := 0.0
	if Input.is_physical_key_pressed(KEY_A) or Input.is_physical_key_pressed(KEY_LEFT):
		d -= 1.0
	if Input.is_physical_key_pressed(KEY_D) or Input.is_physical_key_pressed(KEY_RIGHT):
		d += 1.0
	if d == 0.0 and _mouse_seen and DisplayServer.window_is_focused():
		var mp := get_viewport().get_mouse_position()
		if Rect2(Vector2.ZERO, Vector2(size.x, _map_h())).has_point(mp):
			d = -1.0 if mp.x < EDGE_PX else (1.0 if mp.x > size.x - EDGE_PX else 0.0)
	if d != 0.0:
		var sp := PAN_SPEED * (2.5 if Input.is_physical_key_pressed(KEY_SHIFT) else 1.0)
		scroll = clampf(scroll + d * sp * delta, 0.0, _max_scroll())


## Выбранная стадия в окне: иначе карта едет к ней.
func _reveal_stage() -> void:
	var c := _stage_pos(_stage_info(stage))
	if c.x < size.x * 0.15 or c.x > size.x * 0.85:
		_center_on_stage()


func _step_stage(d: int) -> void:
	var n := stage + d
	if (n - 1) / SHEET + 1 != sheet:
		return
	_set_stage(n, difficulty)
	_reveal_stage()


func _process(delta: float) -> void:
	_acc += delta * 1000.0
	while _acc >= TICK_MS:
		_acc -= TICK_MS
		tick += 1
		if story_tick >= 0:
			story_tick += 1
	_pan(delta)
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


# --- горизонтальная раскладка ---

func _su() -> float:  # масштаб панелей: px окна на px раскладки 320×480
	return size.y / VH / HUD_ZOOM


func _map_h() -> float:  # высота окна карты: над нижней панелью
	return size.y - PANEL_H * _su()


func _ms() -> float:  # px окна на px листа
	return _map_h() / SHEET_THICK


func _max_scroll() -> float:
	return maxf(0.0, SHEET_LEN - size.x / _ms())


## Левый край листа на экране; лист короче окна — по центру.
func _sheet_x0() -> float:
	var ms := _ms()
	return (size.x - SHEET_LEN * ms) * 0.5 if size.x / ms >= SHEET_LEN else -scroll * ms


## Стадия (x, y от центра листа) -> экран: после поворота вдоль листа идёт −y, поперёк — x.
func _stage_pos(st: Dictionary) -> Vector2:
	var ms := _ms()
	return Vector2(_sheet_x0() + (SHEET_LEN * 0.5 - float(st.y) * LEN_K) * ms, _map_h() * 0.5 + float(st.x) * ms)


func _center_on_stage() -> void:
	var st := _stage_info(stage if (stage - 1) / SHEET + 1 == sheet else (sheet - 1) * SHEET + 1)
	var along := SHEET_LEN * 0.5 - float(st.get("y", 0.0)) * LEN_K
	scroll = clampf(along - size.x / _ms() * 0.5, 0.0, _max_scroll())
	_center_pending = false


## Повёрнутый лист: из data_hd, если есть (models.texture подставляет апскейл), размер — как у оригинала.
func _sheet_texture(n: int) -> Texture2D:
	if _sheets.has(n):
		return _sheets[n]
	# Горизонтальный лист, отрисованный в Blender (tools/map_blender.py), — без поворота и без затирки.
	var own := "res://assets/worldmap/map_h%d.png" % n
	if ResourceLoader.exists(own):
		var oi: Image = (load(own) as Texture2D).get_image().duplicate()
		oi.generate_mipmaps()
		var ot := ImageTexture.create_from_image(oi)
		ot.set_size_override(Vector2i(int(SHEET_LEN), int(SHEET_THICK)))
		_sheets[n] = ot
		_own_art[n] = true
		return ot
	var tex: Texture2D = models.texture("Image/Main/%s.png" % ("map2" if n == 2 else "map"))
	var out: Texture2D = null
	if tex:
		var img: Image = tex.get_image()
		if img:
			img = img.duplicate()
			img.clear_mipmaps()
			var k := float(img.get_width()) / VW
			if n == 2:
				for r: Rect2i in SMEAR_AREA2:
					_smear(img, r, k)
			img.rotate_90(CLOCKWISE)
			img.generate_mipmaps()
			var it := ImageTexture.create_from_image(img)
			it.set_size_override(Vector2i(int(SHEET_LEN), int(SHEET_THICK)))
			out = it
	_sheets[n] = out
	return out


## Затирка участка: строки между верхней и нижней границей — линейный переход от соседних строк.
func _smear(img: Image, r: Rect2i, k: float) -> void:
	var x := int(r.position.x * k)
	var w := int(r.size.x * k)
	var y0 := int(r.position.y * k)
	var h := int(r.size.y * k)
	var two := Image.create(w, 2, false, img.get_format())
	two.blit_rect(img, Rect2i(x, y0 - 1, w, 1), Vector2i(0, 0))
	two.blit_rect(img, Rect2i(x, y0 + h, w, 1), Vector2i(0, 1))
	two.resize(w, h + 2, Image.INTERPOLATE_BILINEAR)
	img.blit_rect(two, Rect2i(0, 1, w, h), Vector2i(x, y0))


func _draw() -> void:
	if _center_pending and size.x > 0.0:
		_center_on_stage()
	draw_rect(Rect2(Vector2.ZERO, size), COL_BACK)
	if stages.is_empty():  # режимы --play/--shot: карта не загружается
		return
	var ms := _ms()
	var mh := _map_h()
	# Лист карты и стадии — только выше нижней панели (DrawManager::Scissor).
	var clip := Rect2(0, 0, size.x, mh)
	var tex := _sheet_texture(sheet)
	if tex:
		var x0 := _sheet_x0()
		draw_texture_rect(tex, Rect2(x0, 0, SHEET_LEN * ms, mh), false)
		if sheet == 1 and _own_art.has(1):
			_draw_lake(x0, ms)
	var first := (sheet - 1) * SHEET + 1
	for st in stages:
		var num := int(st.num)
		if num < first or num >= first + SHEET:
			continue
		_draw_stage(num, _stage_pos(st), ms, clip)
	_draw_panel_back()
	draw_rect(Rect2(0, 0, size.x, 33.0 * _su()), Color(0, 0, 0, 0.5))  # подложка верхней полосы на всю ширину


## Озеро со щитом листа 1: слои-эллипсы с волнистым контуром, рябь и блики по времени; щит — суперэллипс и градиенты.
func _blob(c: Vector2, r: Vector2, k: float, n := 72) -> PackedVector2Array:
	var pts := PackedVector2Array()
	for i in n:
		var a := TAU * i / n
		var w := 1.0 + 0.045 * sin(3.0 * a + 0.7) + 0.03 * sin(5.0 * a + 2.1) + 0.015 * sin(9.0 * a + 4.0)
		pts.append(c + Vector2(cos(a) * r.x, sin(a) * r.y) * w * k)
	return pts


func _draw_lake(x0: float, ms: float) -> void:
	var t := tick / 60.0
	var c := Vector2(x0, 0.0) + LAKE_C * ms
	var r := LAKE_R * ms * 0.97
	for i in 5:
		draw_colored_polygon(_blob(c, r, 1.2 - i * 0.045), Color(0.6, 0.95, 1.0, 0.05 + 0.018 * i))
	draw_colored_polygon(_blob(c, r, 1.06), Color(0.96, 0.98, 1.0, 0.8))
	var layers := 22
	for i in layers:
		var f := float(i) / (layers - 1)
		var col := Color(0.30, 0.86, 0.98).lerp(Color(0.02, 0.26, 0.66), pow(f, 0.8))
		draw_colored_polygon(_blob(c + Vector2(-0.05, -0.07) * r * f, r, 1.0 - 0.9 * f), col)
	for j in 3:
		var ph := fposmod(t * 0.3 + j / 3.0, 1.0)
		var ring := _blob(c, r, 0.25 + 0.7 * ph, 64)
		ring.append(ring[0])
		draw_polyline(ring, Color(1, 1, 1, 0.4 * (1.0 - ph)), maxf(1.0, 0.7 * ms), true)
	var hl := PackedVector2Array()
	for k in 14:
		var a := 3.5 + 1.0 * k / 13.0
		hl.append(c + Vector2(cos(a) * r.x, sin(a) * r.y) * 0.74)
	draw_polyline(hl, Color(1, 1, 1, 0.45), maxf(1.5, 1.6 * ms), true)
	for i in 7:
		var q := c + Vector2(cos(i * 2.399) * r.x * 0.78 * sqrt((i + 1) / 8.0), sin(i * 2.399) * r.y * 0.78 * sqrt((i + 1) / 8.0))
		var al := pow(maxf(0.0, sin(t * 2.0 + i * 1.7)), 6.0)
		var sz := (2.0 + 2.5 * al) * ms
		draw_line(q - Vector2(sz, 0), q + Vector2(sz, 0), Color(1, 1, 1, al * 0.9), 1.2)
		draw_line(q - Vector2(0, sz), q + Vector2(0, sz), Color(1, 1, 1, al * 0.9), 1.2)
	_draw_shield(c + Vector2(0, -2.0 * ms + sin(t * 1.6) * 0.9 * ms), ms, t)


func _shield_pts(c: Vector2, hw: float, hh: float, k := 1.0) -> PackedVector2Array:
	var pts := PackedVector2Array()
	var n := 24
	for i in n + 1:  # верх слева направо, по центру прогиб
		var x := -1.0 + 2.0 * i / n
		pts.append(c + Vector2(x * hw, (-1.0 + 0.16 * (1.0 - x * x)) * hh) * k)
	for i in n + 1:  # низ справа налево: суперэллипс с остриём
		var x := 1.0 - 2.0 * i / n
		var yb := 0.12 + 0.88 * pow(maxf(0.0, 1.0 - pow(absf(x), 1.25)), 1.0 / 1.25)
		pts.append(c + Vector2(x * hw, yb * hh) * k)
	return pts


func _grad_colors(pts: PackedVector2Array, top: Color, bot: Color) -> PackedColorArray:
	var y0 := INF
	var y1 := -INF
	for p in pts:
		y0 = minf(y0, p.y)
		y1 = maxf(y1, p.y)
	var cols := PackedColorArray()
	for p in pts:
		cols.append(top.lerp(bot, (p.y - y0) / maxf(y1 - y0, 0.001)))
	return cols


func _draw_shield(c: Vector2, ms: float, t: float) -> void:
	var hw := 15.0 * ms
	var hh := 19.0 * ms
	# постамент и тень
	draw_colored_polygon(_blob(c + Vector2(0, hh * 1.05), Vector2(hw * 1.25, hh * 0.28), 1.0, 40), Color(0, 0.1, 0.25, 0.35))
	draw_colored_polygon(_blob(c + Vector2(0, hh * 0.95), Vector2(hw * 1.1, hh * 0.24), 1.0, 40), Color(0.34, 0.30, 0.27))
	draw_colored_polygon(_blob(c + Vector2(0, hh * 0.88), Vector2(hw * 1.0, hh * 0.19), 1.0, 40), Color(0.58, 0.53, 0.46))
	# сияние
	var pulse := 0.5 + 0.5 * sin(t * 2.2)
	for i in 4:
		draw_colored_polygon(_blob(c + Vector2(0, hh * 0.1), Vector2(hw, hh) * 1.0, 1.5 - i * 0.12, 48), Color(1.0, 0.95, 0.5, (0.03 + 0.03 * pulse) * (i + 1) * 0.5))
	var o := _shield_pts(c, hw, hh, 1.07)
	draw_colored_polygon(o, Color(0.16, 0.10, 0.04))
	var g := _shield_pts(c, hw, hh, 1.0)
	draw_polygon(g, _grad_colors(g, Color(1.0, 0.93, 0.52), Color(0.74, 0.48, 0.10)))
	var gi := _shield_pts(c, hw, hh, 0.8)
	draw_polygon(gi, _grad_colors(gi, Color(0.56, 0.90, 0.34), Color(0.10, 0.42, 0.16)))
	var ring := _shield_pts(c, hw, hh, 0.84)
	ring.append(ring[0])
	draw_polyline(ring, Color(1.0, 0.86, 0.35, 0.9), maxf(1.0, 0.7 * ms), true)
	# лист: контур по синусу, прожилки
	var left := PackedVector2Array()
	var right := PackedVector2Array()
	var n := 18
	for i in n + 1:
		var u := float(i) / n
		var y := lerpf(0.62, -0.58, u) * hh * 0.82
		var w := 0.36 * hw * pow(sin(PI * u), 0.85) * (1.0 - 0.25 * u)
		left.append(c + Vector2(-w, y))
		right.append(c + Vector2(w, y))
	right.reverse()
	var leaf := left + right
	draw_polygon(leaf, _grad_colors(leaf, Color(0.95, 1.0, 0.62), Color(0.42, 0.80, 0.22)))
	var rib_a := c + Vector2(0, 0.66 * hh * 0.82)
	var rib_b := c + Vector2(0, -0.50 * hh * 0.82)
	draw_line(rib_a, rib_b, Color(0.12, 0.40, 0.10, 0.8), maxf(1.0, 0.6 * ms), true)
	for i in 4:
		var u := 0.2 + 0.18 * i
		var p := rib_a.lerp(rib_b, u)
		var w := 0.28 * hw * sin(PI * u)
		draw_line(p, p + Vector2(w, -w * 0.9), Color(0.12, 0.40, 0.10, 0.55), 1.0, true)
		draw_line(p, p + Vector2(-w, -w * 0.9), Color(0.12, 0.40, 0.10, 0.55), 1.0, true)
	draw_colored_polygon(PackedVector2Array([c + Vector2(-0.78 * hw, -0.8 * hh), c + Vector2(-0.05 * hw, -0.8 * hh), c + Vector2(-0.78 * hw, 0.05 * hh)]), Color(1, 1, 1, 0.13))


## Дерево нижней панели (bg_default оригинала) на всю ширину окна: копии по бокам зеркальные — швов нет.
func _draw_panel_back() -> void:
	var info: Dictionary = models.ani_movie_info(ANI, "bg_default")
	var tex_i := int(models.ani_movie_frame(ANI, "bg_default", 0)[0]) if not info.is_empty() else -1
	if tex_i < 0 or tex_i >= textures.size() or textures[tex_i] == null:
		return
	var tex: Texture2D = textures[tex_i]
	var su := _su()
	var tile_w := VW * su
	var top := size.y - PANEL_H * su
	var src := Rect2(0, tex.get_height() * 0.5 - VH * 0.5 + (VH - PANEL_H), VW, PANEL_H)  # строки, видимые в оригинале под картой
	# Боковые поля — зеркальные куски середины дерева (края текстуры затемнены), центр — как в оригинале.
	var mid := Rect2(src.position.x + 60.0, src.position.y, 200.0, PANEL_H)
	var mid_w := mid.size.x * su
	var left := size.x * 0.5 - tile_w * 0.5
	var n := int(ceil(left / mid_w)) + 1
	for i in n:
		var flip := i % 2 == 0
		for side in [-1, 1]:
			var x: float = left - (i + 1) * mid_w if side < 0 else size.x - left + i * mid_w
			if flip:
				draw_set_transform(Vector2(x + mid_w, top), 0.0, Vector2(-1, 1))
			else:
				draw_set_transform(Vector2(x, top), 0.0, Vector2.ONE)
			draw_texture_rect_region(tex, Rect2(0, 0, mid_w, PANEL_H * su), mid)
	draw_set_transform(Vector2(left, top), 0.0, Vector2.ONE)
	draw_texture_rect_region(tex, Rect2(0, 0, tile_w, PANEL_H * su), src)
	draw_set_transform(Vector2.ZERO)
	draw_rect(Rect2(0, top - 1.0, size.x, 3.0 * su), COL_LINE)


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
	if event is InputEventMouseMotion:
		_mouse_seen = true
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
			if event.position.y < _map_h():
				_dragging = true
				_drag_from = event.position
				_drag_moved = 0.0
		else:
			for ui: UiView in [bottom, top]:
				if ui and ui.release(event.position):
					return
			if _dragging and _drag_moved < TAP_SLOP:
				_tap(event.position)
			_dragging = false
	elif event is InputEventMouseMotion and _dragging:
		var ms := _ms()
		_drag_moved += (absf(event.relative.x) + absf(event.relative.y)) / ms
		scroll = clampf(scroll - event.relative.x / ms, 0.0, _max_scroll())
	elif event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_WHEEL_UP:
				scroll = clampf(scroll - 90.0, 0.0, _max_scroll())
			MOUSE_BUTTON_WHEEL_DOWN:
				scroll = clampf(scroll + 90.0, 0.0, _max_scroll())


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_ENTER, KEY_KP_ENTER:
				_start()
			KEY_ESCAPE:
				Session.to_menu()
			KEY_1, KEY_2, KEY_3:
				_set_stage(stage, event.keycode - KEY_1)
			KEY_Q:
				_step_stage(-1)
			KEY_E:
				_step_stage(1)
			KEY_W:
				_set_stage(stage, mini(difficulty + 1, 2))
			KEY_S:
				_set_stage(stage, maxi(difficulty - 1, 0))
			KEY_SPACE:
				_center_on_stage()


## Нажатие на значок стадии (кнопки "now"/"clear" 34×42 px листа): открытая — выбрать, normal.
func _tap(p: Vector2) -> void:
	var first := (sheet - 1) * SHEET + 1
	var ms := _ms()
	for st in stages:
		var num := int(st.num)
		if num < first or num >= first + SHEET:
			continue
		var c := _stage_pos(st)
		if absf(p.x - c.x) <= 17.0 * ms and absf(p.y - c.y) <= 21.0 * ms:
			if num == stage:
				_start()
			else:
				_set_stage(num, 0)
			return
