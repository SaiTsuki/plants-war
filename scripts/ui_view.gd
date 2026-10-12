extends Control
## UI-раскладка оригинала (UI::LoadFromXML / DrawUI): кнопки, картинки-ролики .wa2, текстовые поля.
## Координаты раскладки — от центра экрана 320×480 (портрет), Y вниз; масштаб — по высоте окна.
## Под широкий экран (свободный параметр порта): раскладка остаётся цельной полосой 320 px по центру,
## а по Y элемент дальше 120 px от центра держится за ближний край окна (верхняя и нижняя панели).

signal pressed(name: String)

const VW := 320.0
const VH := 480.0
const TICK_MS := 17.0

var models: PWModels
var ani := ""
var items: Array = []
var by_name := {}  # имя -> элемент
var textures: Array = []
var font := {}  # растровый шрифт раскладки
var _bold_font: FontVariation
var _down := ""  # нажатая кнопка
## Сдвиг всей раскладки, px оригинала: "multi"-раскладки (строка магазина, ячейка инвентаря) рисуются
## в нескольких местах (IconSlideBar) — по экземпляру UiView на место.
var offset := Vector2.ZERO
## Свободные параметры порта для широкого экрана: zoom > 1 уменьшает раскладку (бой — не телефонный масштаб);
## edge_x — элементы дальше 100 px от центра по X прижаты к краям окна (кнопки верхней панели в углы).
var zoom := 1.0
var edge_x := false
## anchor_y — панели боя: элемент дальше 120 px от центра по Y держится за ближний край окна (верх/низ).
var anchor_y := false
## Множитель системного шрифта: размер из раскладки (iOS) × 1.25 на телефоне, на ПК мельче.
const TEXT_K := 1.0
## Порог прижатия к низу окна: кнопка прокачки боя (ingame_bottom, y = 109) должна держаться у полосы скиллов;
## нижняя панель карты мира (y от 45) прижата целиком.
var bottom_from := 100.0
const MIN_BOX := Vector2(40.0, 20.0)  # плашка меньше — иконка под надписью, не контейнер
const MIN_FONT := 8
const FIT_MIN := 0.8  # длинный текст ужимается не ниже этой доли номинального кегля
var _alt_tex := {}  # ani -> текстуры картинок с чужим ani (иконки предметов)


## ani_override — та же раскладка с другим ani (item_sel_ui в бою — inventory_ani, в меню — main_ani).
func setup(m: PWModels, layout: String, ani_override := "") -> bool:
	models = m
	var d: Dictionary = m.ui_layout(layout)
	if d.is_empty():
		return false
	ani = d.ani if ani_override == "" else ani_override
	font = m.bitmap_font(d.font) if str(d.font) != "" else {}
	for it in d.items:
		var e: Dictionary = it.duplicate()
		e["visible"] = bool(e.enable)
		e["tick"] = 0
		e["acc"] = 0.0
		items.append(e)
		by_name[e.name] = e
	# Все ролики раскладки — из одного ani: текстуры общие.
	for e in items:
		var mv := _movie_of(e)
		if mv != "":
			var info: Dictionary = m.ani_movie_info(ani, mv)
			if not info.is_empty():
				textures = info.textures
				break
	_bold_font = FontVariation.new()
	_bold_font.base_font = ThemeDB.fallback_font
	_bold_font.variation_embolden = 0.8
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE  # нажатия разбирает сцена (press/release), раскладок несколько
	_fit_wrapped()
	return true


## Границы для длинных текстов (свободный параметр порта: системный шрифт крупнее iOS-ного): у каждой надписи с
## шириной (TextBox width) высота ограничена контейнером — кнопкой или плашкой, внутри которой она стоит;
## _draw_text ужимает кегль, пока перенесённый текст не влезет (не ниже MIN_FONT).
func _fit_wrapped() -> void:
	for e in items:
		if e.kind != "text" or float(e.get("width", 0)) <= 0.0:
			continue
		var c := container_of(e)
		if c.has_area():
			var top := float(e.pos.y)
			var h := c.end.y - top if str(e.valign) != "middle" else 2.0 * minf(top - c.position.y, c.end.y - top)
			if h >= 2.0 * float(e.size) * 1.25:  # меньше двух строк — это не поле абзаца (заголовок-плашка над ним)
				e["fit_h"] = h


## Прямоугольник раскладки, внутри которого стоит надпись: наименьшая кнопка (область нажатия) или плашка
## (ролик не меньше MIN_BOX и не больше экрана), содержащая точку надписи. Пустой — контейнера нет.
func container_of(e: Dictionary) -> Rect2:
	var best := Rect2()
	var best_a := 1e12
	var p: Vector2 = e.pos
	for c in items:
		var r := Rect2()
		var k := 1.0
		if c.kind == "button":
			var a: Rect2 = c.area
			r = Rect2(c.pos + a.position - a.size * 0.5, a.size)
			k = 0.5  # кнопка важнее плашки
		elif c.kind == "image":
			r = _movie_rect(c)
			if r.size.x < MIN_BOX.x or r.size.y < MIN_BOX.y or r.size.x > VW or r.size.y > VH * 0.5:
				continue
		else:
			continue
		if not r.grow(2.0).has_point(p):
			continue
		# Две кнопки могут перекрываться областями (quick1..3): выигрывает та, чей центр ближе к надписи.
		var a2 := r.size.x * r.size.y * k + (r.get_center() - p).length() * 0.01
		if a2 < best_a:
			best_a = a2
			best = r
	return best


## Прямоугольник ролика картинки в координатах раскладки (объединение частей кадра 0).
func _movie_rect(c: Dictionary) -> Rect2:
	var mv := _movie_of(c)
	if mv == "" or models == null:
		return Rect2()
	var tx := textures
	var f: PackedFloat32Array = models.ani_movie_frame(ani, mv, 0)
	var r := Rect2()
	var first := true
	for i in f.size() / 7:
		var k := i * 7
		var ti := int(f[k])
		if ti >= tx.size() or tx[ti] == null or f[k + 6] <= 0.01:
			continue
		var sz: Vector2 = tx[ti].get_size() * Vector2(f[k + 3], f[k + 4])
		var pr := Rect2(c.pos + Vector2(f[k + 1], f[k + 2]) - sz * 0.5, sz)
		r = pr if first else r.merge(pr)
		first = false
	return r


## Один ролик по центру без раскладки (MoviePlayer сцен Logo/Ending): картинка с именем "movie".
func setup_movie(m: PWModels, ani_name: String, movie: String) -> bool:
	models = m
	ani = ani_name
	var info: Dictionary = m.ani_movie_info(ani, movie)
	if info.is_empty():
		return false
	textures = info.textures
	var e := {"kind": "image", "name": "movie", "pos": Vector2.ZERO, "movie": movie, "repeat": false,
		"enable": true, "visible": true, "tick": 0, "acc": 0.0}
	items = [e]
	by_name = {"movie": e}
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	return true


## Раскладка popup_ui (PopupManager::InitPopup): вопрос OK/CANCEL или сообщение с одной OK.
func show_popup(text: String, question: bool) -> void:
	visible = true
	set_text("txt", text)
	for n in ["ok", "ok_txt", "cancel", "cancel_txt"]:
		show_item(n, question)
	show_item("ok2", not question)
	show_item("ok2_txt", not question)
	set_text("ok_txt", "OK")
	set_text("ok2_txt", "OK")
	set_text("cancel_txt", "CANCEL")


func set_text(name: String, text: String) -> void:
	if by_name.has(name):
		by_name[name].text = text


func show_item(name: String, on: bool) -> void:
	if by_name.has(name):
		by_name[name].visible = on


## Картинка из ролика другого ani (ImageView::SetMovie с Ani из ResourceManager — иконки item_icon_ani).
## Пустой movie — вернуть картинке её ролик из раскладки.
func set_icon(name: String, icon_ani: String, movie: String) -> void:
	for e in items:
		if e.name != name or e.kind != "image":
			continue
		if not e.has("default_movie"):
			e["default_movie"] = e.get("movie", "")
		if movie == "":
			e.movie = e.default_movie
			e.erase("alt_ani")
		else:
			e.movie = movie
			e["alt_ani"] = icon_ani
		e.tick = 0


## Сменить ролик картинки (UI::GetImageView()->SetMovie) и начать его сначала.
func set_movie(name: String, movie: String) -> void:
	if by_name.has(name):
		var e: Dictionary = by_name[name]
		if e.get("movie", "") != movie:
			e.movie = movie
			e.tick = 0


func _movie_of(e: Dictionary) -> String:
	match e.kind:
		"button":
			return e.selected if _down == e.name and str(e.selected) != "" else e.idle
		"image":
			return e.get("movie", "")
	return ""


func _repeat_of(e: Dictionary) -> bool:
	if e.kind == "button":
		return bool(e.selected_repeat) if _down == e.name else bool(e.idle_repeat)
	return bool(e.get("repeat", false))


func _process(delta: float) -> void:
	for e in items:
		if not e.visible or e.kind == "text":
			continue
		e.acc += delta * 1000.0
		while e.acc >= TICK_MS:
			e.acc -= TICK_MS
			var len := int(models.ani_movie_info(e.get("alt_ani", ani), _movie_of(e)).get("length", 0)) if e.tick == 0 else int(e.get("len", 0))
			e["len"] = len
			if e.tick < len - 1:
				e.tick += 1
			elif _repeat_of(e):
				e.tick = 0
	queue_redraw()


func ui_scale() -> float:
	return size.y / VH / zoom


## Точка раскладки -> экран.
func to_screen(p: Vector2) -> Vector2:
	p += offset
	var s := ui_scale()
	var x := size.x * 0.5 + p.x * s
	if edge_x and absf(p.x) > 100.0:
		x = (p.x + VW * 0.5) * s if p.x < 0.0 else size.x - (VW * 0.5 - p.x) * s
	var y := size.y * 0.5 + p.y * s
	if not anchor_y:
		pass
	elif p.y < -120.0:
		y = (p.y + VH * 0.5) * s
	elif p.y > bottom_from:
		y = size.y - (VH * 0.5 - p.y) * s
	return Vector2(x, y)


## Прямоугольник, который код сцены рисует под раскладкой (DrawManager::FillRect в PlayScene::DrawMainUI);
## r — в координатах экрана 320×480 от левого верхнего угла, как в оригинале.
var fills := {}


## after — имя элемента, сразу после которого рисовать (над ним, но под следующими); пусто — под всей раскладкой.
func set_fill(name: String, r: Rect2, color: Color, after := "") -> void:
	fills[name] = {"rect": r, "color": color, "after": after}


func _draw_fill(f: Dictionary, s: float) -> void:
	var r: Rect2 = f.rect
	if r.size.x <= 0.0 or r.size.y <= 0.0:
		return
	var p := to_screen(r.position - Vector2(VW, VH) * 0.5)
	draw_set_transform(Vector2.ZERO)
	draw_rect(Rect2(p, r.size * s), f.color)


func _draw() -> void:
	var s := ui_scale()
	for f in fills.values():
		if str(f.after) == "":
			_draw_fill(f, s)
	for e in items:
		if not e.visible:
			continue
		var origin := to_screen(e.pos)
		if e.kind == "text":
			_draw_text(e, origin, s)
		else:
			var mv := _movie_of(e)
			if mv != "":
				_draw_movie(mv, int(e.tick), origin, s, str(e.get("alt_ani", "")))
		for f in fills.values():
			if str(f.after) == e.name:
				_draw_fill(f, s)
	draw_set_transform(Vector2.ZERO)


func _draw_movie(movie: String, tick: int, origin: Vector2, s: float, alt := "") -> void:
	var tx := textures
	if alt != "":
		if not _alt_tex.has(alt):
			_alt_tex[alt] = models.ani_movie_info(alt, movie).get("textures", [])
		tx = _alt_tex[alt]
	var f: PackedFloat32Array = models.ani_movie_frame(ani if alt == "" else alt, movie, tick)
	for i in f.size() / 7:
		var k := i * 7
		var ti := int(f[k])
		if ti >= tx.size() or tx[ti] == null:
			continue
		var tex: Texture2D = tx[ti]
		draw_set_transform(origin + Vector2(f[k + 1], f[k + 2]) * s, deg_to_rad(f[k + 5]), Vector2(f[k + 3], f[k + 4]) * s)
		draw_texture(tex, -tex.get_size() * 0.5, Color(1, 1, 1, clampf(f[k + 6], 0, 1)))


func _draw_text(e: Dictionary, origin: Vector2, s: float) -> void:
	var text: String = e.text
	if text == "":
		return
	var col: Color = e.color
	if bool(e.system_font) or font.is_empty():
		var fnt: Font = _bold_font if bool(e.bold) else ThemeDB.fallback_font
		var fs := maxi(1, int(round(float(e.size) * TEXT_K * s)))
		var w := float(e.get("width", 0)) * s
		if w > 0.0 and fnt.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x > w:
			# Поле с шириной (TextBox width): перенос по словам, длинный текст ужимается и обрезается (fit_wrapped).
			var win := size.y - 2.0 * s - origin.y  # до нижнего края окна
			var fit := fit_wrapped(e, text, s, win if str(e.valign) != "middle" else 2.0 * win)
			var mat := _aligned(e, origin, fit.size)
			draw_set_transform(Vector2.ZERO)
			draw_multiline_string(fnt, mat + Vector2(0, fnt.get_ascent(fit.fs)), fit.text, HORIZONTAL_ALIGNMENT_LEFT, w, fit.fs, -1, col)
			return
		var sz := fnt.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs)
		var at := _aligned(e, origin, sz)
		draw_set_transform(Vector2.ZERO)
		draw_string(fnt, at + Vector2(0, fnt.get_ascent(fs)), text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, col)
	else:
		# JJ_Font::DrawText: глифы атласа, шаг — ширина + интервал.
		var glyphs: PackedInt32Array = font.glyphs
		var w := 0.0
		for ch in text:
			var gi := ch.unicode_at(0) - 32
			if gi >= 0 and gi * 4 < glyphs.size():
				w += glyphs[gi * 4 + 2] + int(font.spacing)
		var sz := Vector2(w, float(font.height)) * s
		var at := _aligned(e, origin, sz)
		draw_set_transform(at, 0.0, Vector2(s, s))
		var x := 0.0
		for ch in text:
			var gi := ch.unicode_at(0) - 32
			if gi < 0 or gi * 4 >= glyphs.size():
				continue
			var r := Rect2(glyphs[gi * 4], glyphs[gi * 4 + 1], glyphs[gi * 4 + 2], glyphs[gi * 4 + 3])
			draw_texture_rect_region(font.texture, Rect2(x, 0, r.size.x, r.size.y), r, col)
			x += r.size.x + int(font.spacing)
		draw_set_transform(Vector2.ZERO)


## Перенос длинного текста в границах высоты (свободный параметр порта: системный шрифт крупнее iOS-ного).
## Бюджет — min(max_h сцены, fit_h контейнера, extra); кегль ужимается до FIT_MIN номинала (не ниже MIN_FONT),
## если и так не влезает — текст обрезается по словам с «…». Возвращает {fs, text, size} (size — px окна).
func fit_wrapped(e: Dictionary, text: String, s: float, extra := 1e9) -> Dictionary:
	var fnt: Font = _bold_font if bool(e.bold) else ThemeDB.fallback_font
	var nominal := maxi(1, int(round(float(e.size) * TEXT_K * s)))
	var w := float(e.get("width", 0)) * s
	var budget := minf(minf(float(e.get("max_h", 1e6)), float(e.get("fit_h", 1e6))) * s, extra)
	var fs := nominal
	var floor_fs := mini(nominal, maxi(MIN_FONT, int(round(nominal * FIT_MIN))))
	var sz := fnt.get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, w, fs)
	while fs > floor_fs and sz.y > budget:
		fs -= 1
		sz = fnt.get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, w, fs)
	if sz.y > budget:
		var words := text.split(" ")
		var n := words.size()
		while n > 1 and sz.y > budget:
			n -= 1
			text = " ".join(words.slice(0, n)).rstrip(".,;:!? \n") + "…"
			sz = fnt.get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, w, fs)
	return {"fs": fs, "text": text, "size": sz}


func _aligned(e: Dictionary, origin: Vector2, sz: Vector2) -> Vector2:
	var at := origin
	match str(e.align):
		"center":
			at.x -= sz.x * 0.5
		"right":
			at.x -= sz.x
	if str(e.valign) == "middle":
		at.y -= sz.y * 0.5
	return at


## Button::CheckArea: прямоугольник с центром pos + area.xy, размер area.wh.
func button_at(screen: Vector2) -> String:
	var s := ui_scale()
	for i in range(items.size() - 1, -1, -1):
		var e: Dictionary = items[i]
		if e.kind != "button" or not e.visible:
			continue
		var a: Rect2 = e.area
		var c := to_screen(e.pos) + a.position * s
		if absf(screen.x - c.x) <= a.size.x * 0.5 * s and absf(screen.y - c.y) <= a.size.y * 0.5 * s:
			return e.name
	return ""


## Нажатие мыши: true, если попали в кнопку (событие съедено).
func press(screen: Vector2) -> bool:
	var b := button_at(screen)
	if b == "":
		return false
	_set_down(b)
	return true


## Отпускание: кнопка срабатывает, если отпустили над ней же (Button::TouchEnd).
func release(screen: Vector2) -> bool:
	if _down == "":
		return false
	var was := _down
	_set_down("")
	if button_at(screen) == was:
		pressed.emit(was)
	return true


func _set_down(b: String) -> void:
	for n in [_down, b]:
		if by_name.has(n):
			by_name[n].tick = 0
			by_name[n].acc = 0.0
	_down = b
