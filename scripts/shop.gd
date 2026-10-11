extends Control
## Магазин (Shop оригинала) поверх подготовки к бою или боя: вкладки ITEM (предметы пачками и очки sp),
## GOLD (золото за листья) и LEAF — в оригинале листья за деньги, в порте пачки бесплатны.
## Правила покупки — в pw::Progress::buy_shop (C++), здесь вид и ввод.

signal closed
signal bought  # что-то куплено и сохранено: владельцу обновить валюты и инвентарь

const UiView := preload("res://scripts/ui_view.gd")
## Shop::Initialize: ListScrollBar (вертикальный) — область 270×285 от (−134, −121), строка 78 px, зазор 2 px;
## строки обрезаются по области (ListScrollBar::Draw — Scissor).
const AREA := Rect2(-134, -121, 270, 285)
const ROW_H := 78.0
const ROW_GAP := 2.0

var game: PWGame
var models: PWModels
var save_path := ""
var ui: UiView
var rows: Array[UiView] = []
var clip: Control  # область списка: строки рисуются внутри и обрезаются
var popup: UiView
var tab := "item"
var list: Array = []
var sel := -1
var scroll := 0.0  # px оригинала
var _popup_ok := Callable()
var _drag_y := 0.0
var _dragging := false


func setup(g: PWGame, m: PWModels, path: String) -> void:
	game = g
	models = m
	save_path = path
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	ui = _make("shop_ui")
	clip = Control.new()
	clip.clip_contents = true
	clip.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(clip)
	popup = _make("popup_ui")
	popup.visible = false
	ui.pressed.connect(_on_button)
	popup.pressed.connect(_on_popup)
	visible = false


func _make(layout: String, parent: Node = self) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	parent.add_child(v)
	return v


## Строки — экземпляры shop_sel_ui внутри clip; их система координат совпадает с окном магазина.
func _layout_rows() -> void:
	var sc := size.y / 480.0
	clip.position = size * 0.5 + AREA.position * sc
	clip.size = AREA.size * sc
	while rows.size() < list.size():
		var r := _make("shop_sel_ui", clip)
		var k := rows.size()
		r.pressed.connect(func(_n: String): _select(k))
		rows.append(r)
	for i in rows.size():
		var r := rows[i]
		r.set_anchors_preset(Control.PRESET_TOP_LEFT)
		r.position = -clip.position
		r.size = size
		r.visible = i < list.size()
		# ListScrollBar::AlignIcon: x — середина области, y — зазор + i·(строка + зазор) + полстроки.
		r.offset = Vector2(AREA.position.x + AREA.size.x * 0.5,
			AREA.position.y + ROW_GAP + i * (ROW_H + ROW_GAP) + ROW_H * 0.5 - scroll)


func _max_scroll() -> float:
	return maxf(0.0, ROW_GAP + list.size() * (ROW_H + ROW_GAP) - AREA.size.y)


## Shop::SetTab + SetEnable(true).
func open(t := "item") -> void:
	visible = true
	# Скрытый Control не получал размеры от родителя — растянуть заново.
	for c: Control in [self as Control, ui, popup]:
		c.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_set_tab(t)


func close() -> void:
	visible = false
	popup.visible = false
	closed.emit()


func _set_tab(t: String) -> void:
	tab = t
	sel = -1
	scroll = 0.0
	list = game.get_shop(tab)
	# Текущая вкладка — подсвеченная картинка *_on и надпись *_txt, остальные — кнопки и *2_txt.
	for n in ["item", "leaf", "gold"]:
		var on: bool = n == tab
		ui.show_item("tab_" + n, not on)
		ui.show_item("tab_%s_on" % n, on)
		ui.show_item(n + "_txt", on)
		ui.show_item(n + "2_txt", not on)
		ui.show_item("new_" + n, false)
	ui.show_item("moregold", tab != "gold")
	ui.show_item("moreleaf", tab == "gold")
	_refresh()


func _refresh() -> void:
	var p: Dictionary = game.get_progress()
	ui.set_text("gold_num", str(int(p.gold)))
	ui.set_text("leaf_num", str(int(p.leaf)))
	ui.set_text("shop_txt", "Shop")
	ui.set_text("buy_txt", "BUY")
	ui.set_text("close_txt", "CLOSE")
	_layout_rows()
	for k in list.size():
		var r := rows[k]
		var e: Dictionary = list[k]
		r.set_icon("icon", "item_icon_ani", str(e.icon))
		r.set_text("name_txt", str(e.title))
		r.set_text("comment_txt", str(e.comment))
		var free := str(e.kind) == "leaf"
		r.set_text("slot_num", "FREE" if free else str(int(e.price)))
		r.show_item("slot_num2", false)
		r.show_item("slot_gold", not free and not bool(e.leaf))
		r.show_item("slot_leaf", not free and bool(e.leaf))
		r.set_text("slot_supply_num", "x%d" % int(e.count) if str(e.kind) in ["item", "sp"] else "")
		r.show_item("new", bool(e.get("new", false)))
		r.show_item("select", k == sel)


func _select(k: int) -> void:
	if k < list.size():
		sel = k
		_refresh()


# --- окна ---

func _ask(text: String, on_ok := Callable()) -> void:
	popup.visible = true
	popup.set_text("txt", text)
	var question := on_ok.is_valid()
	for n in ["ok", "ok_txt", "cancel", "cancel_txt"]:
		popup.show_item(n, question)
	popup.show_item("ok2", not question)
	popup.show_item("ok2_txt", not question)
	popup.set_text("ok_txt", "OK")
	popup.set_text("ok2_txt", "OK")
	popup.set_text("cancel_txt", "CANCEL")
	_popup_ok = on_ok


func _on_popup(name: String) -> void:
	popup.visible = false
	var cb := _popup_ok
	_popup_ok = Callable()
	if name == "ok" and cb.is_valid():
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
	if str(e.kind) == "leaf":
		text = game.text("shop_buy_leaf").replace("[a]", what)  # "Purchase\n[[a]]?" — бесплатно
	var idx := sel
	_ask(text, func(): _do_buy(idx))


func _do_buy(idx: int) -> void:
	var err: String = game.buy_shop(tab, idx)
	match err:
		"":
			game.save_progress(save_path)
			bought.emit()
			_refresh()
			_ask(game.text("shop_success"))
		"no_gold":
			# Не хватает золота — предложить вкладку GOLD (PopupMethod, окно типа 3).
			_ask(game.text("no_gold"), func(): _set_tab("gold"))
		"no_leaf":
			# Не хватает листьев — предложить вкладку LEAF (окно типа 2 → SetTab(1)).
			_ask(game.text("no_leaf"), func(): _set_tab("leaf"))
		_:
			_ask(game.text(err))


func _on_button(name: String) -> void:
	match name:
		"tab_item":
			_set_tab("item")
		"tab_gold", "moregold":
			_set_tab("gold")
		"tab_leaf", "moreleaf":
			_set_tab("leaf")
		"buy":
			_buy()
		"close":
			close()


# --- ввод: окно модальное, всё съедает ---

func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.6))


func _gui_input(event: InputEvent) -> void:
	accept_event()
	if event is InputEventMouseButton:
		if event.button_index == MOUSE_BUTTON_WHEEL_UP and event.pressed:
			_scroll(-1)
		elif event.button_index == MOUSE_BUTTON_WHEEL_DOWN and event.pressed:
			_scroll(1)
		elif event.button_index == MOUSE_BUTTON_LEFT:
			var in_list := Rect2(clip.position, clip.size).has_point(event.position)
			var uis: Array = [popup] if popup.visible else [ui] + (rows as Array if in_list else [])
			if event.pressed:
				_dragging = not popup.visible
				_drag_y = 0.0
				for v: UiView in uis:
					if v.visible and v.press(event.position):
						return
			else:
				_dragging = false
				# Строка срабатывает, только если её не тянули и отпустили внутри списка.
				var tap := _drag_y < 6.0 and in_list
				for v: UiView in ([popup] if popup.visible else [ui] + (rows as Array)):
					var at: Vector2 = event.position if (v == ui or v == popup or tap) else Vector2(-1e6, -1e6)
					if v.visible and v.release(at):
						return
	elif event is InputEventMouseMotion and _dragging:
		# Перетаскивание списка (ListScrollBar::TouchMove).
		var d: float = event.relative.y / (size.y / 480.0)
		_drag_y += absf(d)
		_scroll_px(-d)


func _scroll(d: int) -> void:
	_scroll_px(d * (ROW_H + ROW_GAP) * 0.5)


func _scroll_px(d: float) -> void:
	var s := clampf(scroll + d, 0.0, _max_scroll())
	if s != scroll:
		scroll = s
		_layout_rows()


func _unhandled_key_input(event: InputEvent) -> void:
	if not visible or not event.pressed or event.echo:
		return
	match event.keycode:
		KEY_ESCAPE:
			if popup.visible:
				_on_popup("cancel")
			else:
				close()
		KEY_ENTER, KEY_KP_ENTER:
			if popup.visible:
				_on_popup("ok" if popup.by_name.ok.visible else "ok2")
			else:
				_buy()
		KEY_UP, KEY_DOWN:
			_select(clampi(sel + (1 if event.keycode == KEY_DOWN else -1), 0, list.size() - 1))
			# Выбранная строка — в видимой части.
			var top := ROW_GAP + sel * (ROW_H + ROW_GAP)
			scroll = clampf(clampf(scroll, top + ROW_H - AREA.size.y, top), 0.0, _max_scroll())
			_layout_rows()
	get_viewport().set_input_as_handled()
