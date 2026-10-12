extends Control
## Магазин поверх подготовки к бою или боя: вкладки ITEM (предметы пачками и очки sp), GOLD (золото за листья) и LEAF —
## в оригинале листья за деньги, в порте биржа: листья за золото по плавающему курсу (pw::Progress::leaf_price).
## Правила покупки — в pw::Progress::buy_shop (C++), здесь вид и ввод.
## Оформление под ПК (свободный параметр порта, не раскладка оригинала shop_ui): окно по центру, список слева, описание
## и кнопки справа. Сетка одна на отрисовку и нажатия (_layout), поэтому курсор попадает ровно туда, где нарисовано.
## Управление: ←/→ (или Tab, 1–3) — вкладки, ↑/↓/PgUp/PgDn/Home/End — выбор, Enter/Space — купить, Esc — закрыть.

signal closed
signal bought  # что-то куплено и сохранено: владельцу обновить валюты и инвентарь

const ITEM_ANI := "item_icon_ani"
const MAIN := "main_ani"
const TABS := ["item", "gold", "leaf"]
const TAB_NAMES := {"item": "ITEM", "gold": "GOLD", "leaf": "LEAF"}
# Размеры в единицах окна 960×600; u — масштаб на экран.
const PANEL := Vector2(960, 600)
const ROW_H := 84.0
const ROW_GAP := 6.0
const COL_WOOD := Color(0.20, 0.12, 0.06)
const COL_WOOD2 := Color(0.29, 0.19, 0.09)
const COL_GOLD := Color(0.96, 0.76, 0.28)
const COL_GREEN := Color(0.46, 0.66, 0.12)
const COL_GREEN_D := Color(0.28, 0.44, 0.06)
const COL_TEXT := Color(1, 0.97, 0.88)
const COL_DIM := Color(0.78, 0.7, 0.55)

var game: PWGame
var models: PWModels
var save_path := ""
var tab := "item"
var list: Array = []
var sel := -1
var scroll := 0.0  # в единицах окна
var hover := ""  # "row:N", "tab:x", "buy", "close", "close_x", "dlg_ok", "dlg_cancel"
var dlg := {}  # {text, ok: Callable, cancel: bool, focus: 0|1} — окно подтверждения/сообщения
var clip: Control  # область списка: строки обрезаются по ней
var L := {}  # раскладка: имя -> Rect2 (координаты self)
var _u := 1.0
var _tex := {}


func setup(g: PWGame, m: PWModels, path: String) -> void:
	game = g
	models = m
	save_path = path
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	clip = Control.new()
	clip.clip_contents = true
	clip.mouse_filter = Control.MOUSE_FILTER_IGNORE
	clip.draw.connect(_draw_list)
	add_child(clip)
	visible = false


func open(t := "item") -> void:
	visible = true
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	dlg = {}
	hover = ""
	_set_tab(t)


func close() -> void:
	visible = false
	dlg = {}
	closed.emit()


func _set_tab(t: String) -> void:
	tab = t
	scroll = 0.0
	list = game.get_shop(tab)
	sel = 0 if not list.is_empty() else -1
	_relayout()


func _relayout() -> void:
	queue_redraw()
	if clip:
		clip.queue_redraw()


# --- раскладка ---

func _layout() -> void:
	_u = minf(size.y / 720.0, size.x / 1000.0)
	var o := (size - PANEL * _u) * 0.5
	var r := func(x: float, y: float, w: float, h: float) -> Rect2:
		return Rect2(o + Vector2(x, y) * _u, Vector2(w, h) * _u)
	L = {
		"panel": r.call(0, 0, PANEL.x, PANEL.y),
		"title": r.call(0, 0, PANEL.x, 68),
		"close_x": r.call(884, 12, 56, 44),
		"list": r.call(24, 138, 600, 382),
		"side": r.call(644, 138, 292, 382),
		"buy": r.call(660, 424, 260, 52),
		"close": r.call(660, 484, 260, 36),
		"hint": r.call(24, 548, 912, 36),
		"gold": r.call(440, 12, 200, 44),
		"leaf": r.call(650, 12, 200, 44),
	}
	for i in TABS.size():
		L["tab:" + TABS[i]] = r.call(24 + i * 164, 80, 156, 46)
	var dr := Rect2(size * 0.5 - Vector2(280, 130) * _u, Vector2(560, 260) * _u)
	L["dlg"] = dr
	var ok_only: bool = not dlg.get("cancel", false)
	L["dlg_ok"] = Rect2(dr.position + Vector2(180 if ok_only else 60, 190) * _u, Vector2(200 if ok_only else 190, 52) * _u)
	L["dlg_cancel"] = Rect2(dr.position + Vector2(310, 190) * _u, Vector2(190, 52) * _u)
	var lr: Rect2 = L["list"]
	if clip:
		clip.position = lr.position
		clip.size = lr.size


func _max_scroll() -> float:
	var h := 382.0
	return maxf(0.0, list.size() * (ROW_H + ROW_GAP) - ROW_GAP - h)


func _row_rect(i: int) -> Rect2:
	var lr: Rect2 = L["list"]
	return Rect2(lr.position + Vector2(0, (i * (ROW_H + ROW_GAP) - scroll) * _u), Vector2(lr.size.x - 14 * _u, ROW_H * _u))


func _ensure_visible() -> void:
	if sel < 0:
		return
	var top := sel * (ROW_H + ROW_GAP)
	scroll = clampf(clampf(scroll, top + ROW_H - 382.0, top), 0.0, _max_scroll())


# --- отрисовка ---

func _box(c: CanvasItem, rect: Rect2, bg: Color, border := Color.TRANSPARENT, bw := 0.0, radius := 8.0) -> void:
	var sb := StyleBoxFlat.new()
	sb.bg_color = bg
	sb.set_corner_radius_all(int(radius * _u))
	if bw > 0.0:
		sb.border_color = border
		sb.set_border_width_all(maxi(1, int(bw * _u)))
	sb.anti_aliasing = true
	c.draw_style_box(sb, rect)


func _text(c: CanvasItem, text: String, at: Vector2, px: float, col := COL_TEXT, align := HORIZONTAL_ALIGNMENT_LEFT, width := -1.0) -> void:
	var f := ThemeDB.fallback_font
	var fs := maxi(1, int(round(px * _u)))
	c.draw_string_outline(f, at, text, align, width, fs, maxi(2, int(px * _u * 0.18)), Color(0, 0, 0, 0.85))
	c.draw_string(f, at, text, align, width, fs, col)


func _fit(text: String, px: float, width: float) -> String:
	var f := ThemeDB.fallback_font
	var fs := maxi(1, int(round(px * _u)))
	if f.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x <= width:
		return text
	while text.length() > 1 and f.get_string_size(text + "…", HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x > width:
		text = text.substr(0, text.length() - 1)
	return text + "…"


func _sprites(c: CanvasItem, ani: String, movie: String, origin: Vector2, s: float) -> void:
	if movie == "":
		return
	var key := ani + "/" + movie
	if not _tex.has(key):
		var info: Dictionary = models.ani_movie_info(ani, movie)
		_tex[key] = {"tex": info.get("textures", []), "ok": int(info.get("length", 0)) > 0}
	var d: Dictionary = _tex[key]
	if not d.ok:
		return
	var f: PackedFloat32Array = models.ani_movie_frame(ani, movie, 0)
	for i in f.size() / 7:
		var k := i * 7
		var ti := int(f[k])
		if ti >= d.tex.size() or d.tex[ti] == null:
			continue
		var tex: Texture2D = d.tex[ti]
		c.draw_set_transform(origin + Vector2(f[k + 1], f[k + 2]) * s, deg_to_rad(f[k + 5]), Vector2(f[k + 3], f[k + 4]) * s)
		c.draw_texture(tex, -tex.get_size() * 0.5, Color(1, 1, 1, clampf(f[k + 6], 0, 1)))
	c.draw_set_transform(Vector2.ZERO)


func _currency(c: CanvasItem, rect: Rect2, leaf: bool, value: int) -> void:
	_box(c, rect, Color(0, 0, 0, 0.35), Color(0, 0, 0, 0.5), 1.0, 20.0)
	_sprites(c, MAIN, "slot_leaf" if leaf else "slot_gold", rect.position + Vector2(24, rect.size.y * 0.5) * _u, 1.5 * _u)
	_text(c, str(value), rect.position + Vector2(48 * _u, rect.size.y * 0.5 + 8 * _u), 24, COL_TEXT)


func _button(c: CanvasItem, rect: Rect2, label: String, key: String, primary: bool, enabled := true) -> void:
	var h := hover == key
	var bg := (COL_GREEN if primary else COL_WOOD2).lerp(Color.WHITE, 0.16 if h and enabled else 0.0)
	if not enabled:
		bg = Color(0.28, 0.26, 0.22)
	_box(c, rect, bg, COL_GOLD if h and enabled else Color(0.1, 0.06, 0.02, 0.9), 2.5, 10.0)
	var fs := 22.0 if primary else 18.0
	_text(c, label, rect.position + Vector2(0, rect.size.y * 0.5 + fs * 0.36 * _u), fs, COL_TEXT if enabled else COL_DIM, HORIZONTAL_ALIGNMENT_CENTER, rect.size.x)


func _draw() -> void:
	_layout()
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.62))
	var p: Rect2 = L.panel
	_box(self, p, COL_WOOD, COL_GOLD, 4.0, 18.0)
	var tr: Rect2 = L.title
	_box(self, tr, COL_GREEN_D, Color.TRANSPARENT, 0.0, 16.0)
	_box(self, Rect2(tr.position + Vector2(0, tr.size.y * 0.55), Vector2(tr.size.x, tr.size.y * 0.45)), COL_GREEN_D, Color.TRANSPARENT, 0.0, 0.0)
	_text(self, "SHOP", tr.position + Vector2(30, 46) * _u, 34, COL_TEXT)
	var prog: Dictionary = game.get_progress()
	_currency(self, L.gold, false, int(prog.gold))
	_currency(self, L.leaf, true, int(prog.leaf))
	_button(self, L.close_x, "✕", "close_x", false)
	for t in TABS:
		var r: Rect2 = L["tab:" + t]
		var on: bool = t == tab
		_box(self, r, COL_GREEN if on else COL_WOOD2, COL_GOLD if on or hover == "tab:" + t else Color(0.1, 0.06, 0.02, 0.9), 2.5, 10.0)
		_text(self, TAB_NAMES[t], r.position + Vector2(0, r.size.y * 0.5 + 8 * _u), 22, COL_TEXT if on else COL_DIM, HORIZONTAL_ALIGNMENT_CENTER, r.size.x)
	_box(self, L.list, Color(0, 0, 0, 0.28), Color(0, 0, 0, 0.5), 1.5, 10.0)
	_draw_side()
	var hr: Rect2 = L.hint
	_text(self, "↑ ↓  select      ← →  tab      Enter  buy      Esc  close", hr.position + Vector2(0, hr.size.y * 0.5 + 6 * _u), 17, COL_DIM, HORIZONTAL_ALIGNMENT_CENTER, hr.size.x)
	if not dlg.is_empty():
		_draw_dialog()


func _draw_side() -> void:
	var sr: Rect2 = L.side
	_box(self, sr, COL_WOOD2, Color(0, 0, 0, 0.5), 1.5, 10.0)
	var e: Dictionary = list[sel] if sel >= 0 and sel < list.size() else {}
	if e.is_empty():
		_text(self, game.text("shop_select_item"), sr.position + Vector2(18, 40) * _u, 18, COL_DIM)
	else:
		var cx := sr.position.x + sr.size.x * 0.5
		_box(self, Rect2(Vector2(cx - 54 * _u, sr.position.y + 16 * _u), Vector2(108, 108) * _u), Color(0, 0, 0, 0.35), COL_GOLD, 2.0, 12.0)
		_sprites(self, ITEM_ANI, str(e.icon), Vector2(cx, sr.position.y + 70 * _u), 2.0 * _u)
		_text(self, str(e.title), Vector2(sr.position.x + 12 * _u, sr.position.y + 156 * _u), 22, COL_GOLD, HORIZONTAL_ALIGNMENT_CENTER, sr.size.x - 24 * _u)
		var f := ThemeDB.fallback_font
		var fs := int(round(16 * _u))
		draw_multiline_string(f, Vector2(sr.position.x + 16 * _u, sr.position.y + 184 * _u), str(e.comment), HORIZONTAL_ALIGNMENT_CENTER, sr.size.x - 32 * _u, fs, 5, COL_TEXT)
		var cnt := ("x%d  " % int(e.count)) if str(e.kind) in ["item", "sp"] else ""
		_sprites(self, MAIN, "slot_leaf" if bool(e.leaf) else "slot_gold", Vector2(cx - 36 * _u, sr.position.y + 316 * _u), 1.4 * _u)
		_text(self, "%s%d" % [cnt, int(e.price)], Vector2(cx - 18 * _u, sr.position.y + 324 * _u), 22, COL_TEXT)
	_button(self, L.buy, "BUY", "buy", true, not e.is_empty())
	_button(self, L.close, "CLOSE", "close", false)


func _draw_list() -> void:
	_layout()
	var off: Vector2 = -L.list.position
	for i in list.size():
		var r: Rect2 = _row_rect(i)
		if r.end.y < L.list.position.y or r.position.y > L.list.end.y:
			continue
		r.position += off
		var e: Dictionary = list[i]
		var on := i == sel
		var h := hover == "row:%d" % i
		_box(clip, r, COL_WOOD2.lerp(COL_GREEN_D, 0.5) if on else COL_WOOD2.lerp(Color.WHITE, 0.08 if h else 0.0),
			COL_GOLD if on else (Color(0.7, 0.55, 0.25, 0.8) if h else Color(0.1, 0.06, 0.02, 0.9)), 3.0 if on else 1.5, 10.0)
		var ib := Rect2(r.position + Vector2(10, 10) * _u, Vector2(64, 64) * _u)
		_box(clip, ib, Color(0, 0, 0, 0.35), Color(0, 0, 0, 0.5), 1.0, 8.0)
		_sprites(clip, ITEM_ANI, str(e.icon), ib.get_center(), 1.5 * _u)
		var pw := 150.0 * _u
		_text(clip, _fit(str(e.title), 21, r.size.x - 86 * _u - pw), r.position + Vector2(88, 34) * _u, 21, COL_GOLD if on else COL_TEXT)
		var cm := str(e.comment).replace("\n", " ")
		_text(clip, _fit(cm, 15, r.size.x - 86 * _u - pw), r.position + Vector2(88, 62) * _u, 15, COL_DIM)
		var px := r.end.x - pw + 12 * _u
		_sprites(clip, MAIN, "slot_leaf" if bool(e.leaf) else "slot_gold", Vector2(px + 4 * _u, r.position.y + 28 * _u), 1.3 * _u)
		_text(clip, str(int(e.price)), Vector2(px + 24 * _u, r.position.y + 36 * _u), 21, COL_TEXT)
		if str(e.kind) in ["item", "sp"]:
			_text(clip, "x%d" % int(e.count), Vector2(px + 24 * _u, r.position.y + 64 * _u), 16, COL_DIM)
		if bool(e.get("new", false)):
			_box(clip, Rect2(r.position + Vector2(-2, -2) * _u, Vector2(44, 22) * _u), Color(0.86, 0.2, 0.15), Color.TRANSPARENT, 0.0, 6.0)
			_text(clip, "NEW", r.position + Vector2(4, 14) * _u, 13, Color.WHITE)
	var m := _max_scroll()
	if m > 0.0:
		var lr: Rect2 = L.list
		var track := Rect2(Vector2(lr.size.x - 10 * _u, 4 * _u), Vector2(6 * _u, lr.size.y - 8 * _u))
		_box(clip, track, Color(0, 0, 0, 0.35), Color.TRANSPARENT, 0.0, 3.0)
		var th := maxf(40 * _u, track.size.y * 382.0 / (382.0 + m))
		_box(clip, Rect2(track.position + Vector2(0, (track.size.y - th) * scroll / m), Vector2(track.size.x, th)), COL_GOLD, Color.TRANSPARENT, 0.0, 3.0)


func _draw_dialog() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.45))
	var dr: Rect2 = L.dlg
	_box(self, dr, COL_WOOD, COL_GOLD, 4.0, 16.0)
	var f := ThemeDB.fallback_font
	var fs := int(round(20 * _u))
	var txt: String = dlg.text
	var tp := dr.position + Vector2(30, 52) * _u
	draw_multiline_string_outline(f, tp, txt, HORIZONTAL_ALIGNMENT_CENTER, dr.size.x - 60 * _u, fs, -1, 4, Color(0, 0, 0, 0.8))
	draw_multiline_string(f, tp, txt, HORIZONTAL_ALIGNMENT_CENTER, dr.size.x - 60 * _u, fs, -1, COL_TEXT)
	var two: bool = dlg.cancel
	var foc: int = dlg.focus
	_button(self, L.dlg_ok, "OK", "dlg_ok", true)
	if two:
		_button(self, L.dlg_cancel, "CANCEL", "dlg_cancel", false)
	# Рамка клавиатурного фокуса.
	var fr: Rect2 = L.dlg_ok if foc == 0 or not two else L.dlg_cancel
	_box(self, fr.grow(4 * _u), Color.TRANSPARENT, COL_GOLD, 3.0, 12.0)


# --- покупка ---

func _ask(text: String, on_ok := Callable(), cancel := true) -> void:
	dlg = {"text": text, "ok": on_ok, "cancel": cancel and on_ok.is_valid(), "focus": 0}
	_relayout()


func _dlg_done(ok: bool) -> void:
	var cb: Callable = dlg.get("ok", Callable())
	dlg = {}
	_relayout()
	if ok and cb.is_valid():
		cb.call()


## Shop::Buy: "[[a]]\n\nPurchase them?\nCosts [b] [c]." и после OK — Shop::PopupMethod.
func _buy() -> void:
	if sel < 0 or sel >= list.size():
		_ask(game.text("shop_select_item"))
		return
	var e: Dictionary = list[sel]
	var what := "%s x%d" % [str(e.title), int(e.count)] if str(e.kind) in ["item", "sp"] else str(e.title)
	var text := game.text("shop_buy_item").replace("[a]", what).replace("[b]", str(int(e.price)))
	text = text.replace("[c]", game.text("leaf" if bool(e.leaf) else "gold"))
	var idx := sel
	_ask(text, func(): _do_buy(idx))


func _do_buy(idx: int) -> void:
	var err: String = game.buy_shop(tab, idx)
	match err:
		"":
			game.save_progress(save_path)
			bought.emit()
			list = game.get_shop(tab)  # цены биржи сдвинулись
			_ask(game.text("shop_success"), Callable(), false)
		"no_gold":
			# Не хватает золота — предложить вкладку GOLD (PopupMethod, окно типа 3).
			_ask(game.text("no_gold"), func(): _set_tab("gold"))
		"no_leaf":
			# Не хватает листьев — предложить вкладку LEAF (окно типа 2 → SetTab(1)).
			_ask(game.text("no_leaf"), func(): _set_tab("leaf"))
		_:
			_ask(game.text(err), Callable(), false)


# --- ввод: окно модальное, всё съедает ---

func _hit(p: Vector2) -> String:
	_layout()
	if not dlg.is_empty():
		if L.dlg_ok.has_point(p):
			return "dlg_ok"
		if dlg.cancel and L.dlg_cancel.has_point(p):
			return "dlg_cancel"
		return ""
	for k in ["close_x", "buy", "close"]:
		if L[k].has_point(p):
			return k
	for t in TABS:
		if L["tab:" + t].has_point(p):
			return "tab:" + t
	if L.list.has_point(p):
		for i in list.size():
			if _row_rect(i).has_point(p):
				return "row:%d" % i
	return ""


func _gui_input(event: InputEvent) -> void:
	accept_event()
	if event is InputEventMouseMotion:
		var h := _hit(event.position)
		if h != hover:
			hover = h
			if h == "dlg_ok" or h == "dlg_cancel":
				dlg.focus = 0 if h == "dlg_ok" else 1
			_relayout()
	elif event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_WHEEL_UP:
				_scroll_by(-(ROW_H + ROW_GAP) * 0.6)
			MOUSE_BUTTON_WHEEL_DOWN:
				_scroll_by((ROW_H + ROW_GAP) * 0.6)
			MOUSE_BUTTON_LEFT:
				_click(_hit(event.position), event.double_click)


func _scroll_by(d: float) -> void:
	if not dlg.is_empty():
		return
	scroll = clampf(scroll + d, 0.0, _max_scroll())
	hover = _hit(get_local_mouse_position())
	_relayout()


func _click(h: String, double: bool) -> void:
	match h:
		"dlg_ok":
			_dlg_done(true)
		"dlg_cancel":
			_dlg_done(false)
		"close", "close_x":
			close()
		"buy":
			_buy()
		_:
			if h.begins_with("tab:"):
				_set_tab(h.substr(4))
			elif h.begins_with("row:"):
				sel = int(h.substr(4))
				_relayout()
				if double:
					_buy()


func _step_tab(d: int) -> void:
	_set_tab(TABS[posmod(TABS.find(tab) + d, TABS.size())])


func _select(i: int) -> void:
	if list.is_empty():
		return
	sel = clampi(i, 0, list.size() - 1)
	_ensure_visible()
	_relayout()


func _input(event: InputEvent) -> void:
	if not is_visible_in_tree() or not (event is InputEventKey) or not event.pressed:
		return
	get_viewport().set_input_as_handled()  # окно модальное: клавиши не доходят до сцены под ним
	if not dlg.is_empty():
		match event.keycode:
			KEY_ESCAPE:
				_dlg_done(false)
			KEY_ENTER, KEY_KP_ENTER, KEY_SPACE:
				if not event.echo:
					_dlg_done(dlg.focus == 0 or not dlg.cancel)
			KEY_LEFT, KEY_RIGHT, KEY_TAB, KEY_UP, KEY_DOWN:
				if dlg.cancel:
					dlg.focus = 1 - int(dlg.focus)
					_relayout()
		return
	match event.keycode:
		KEY_ESCAPE:
			if not event.echo:
				close()
		KEY_ENTER, KEY_KP_ENTER, KEY_SPACE:
			if not event.echo:
				_buy()
		KEY_LEFT:
			_step_tab(-1)
		KEY_RIGHT:
			_step_tab(1)
		KEY_TAB:
			_step_tab(-1 if event.shift_pressed else 1)
		KEY_1, KEY_2, KEY_3:
			_set_tab(TABS[event.keycode - KEY_1])
		KEY_UP:
			_select(sel - 1)
		KEY_DOWN:
			_select(sel + 1)
		KEY_PAGEUP:
			_select(sel - 4)
		KEY_PAGEDOWN:
			_select(sel + 4)
		KEY_HOME:
			_select(0)
		KEY_END:
			_select(list.size() - 1)
