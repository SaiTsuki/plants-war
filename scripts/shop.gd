extends Control
## Магазин (Shop оригинала) поверх подготовки к бою или боя: вкладки ITEM (предметы пачками и очки sp)
## и GOLD (золото за листья). Вкладка LEAF оригинала — покупка листьев за деньги, в порте её нет.
## Правила покупки — в pw::Progress::buy_shop (C++), здесь вид и ввод.

signal closed
signal bought  # что-то куплено и сохранено: владельцу обновить валюты и инвентарь

const UiView := preload("res://scripts/ui_view.gd")
## Свободные параметры: строки shop_sel (IconSlideBar задаётся вне найденных функций) — 5 строк по 59 px
## между division_top (y = −127) и division_bottom (y = 169).
const ROW_TOP := -97.0
const ROW_STEP := 59.0
const ROWS := 5
const NO_IAP := "Leaf purchases for real money are not available in this version."

var game: PWGame
var models: PWModels
var save_path := ""
var ui: UiView
var rows: Array[UiView] = []
var popup: UiView
var tab := "item"
var list: Array = []
var sel := -1
var scroll := 0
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
	for i in ROWS:
		var r := _make("shop_sel_ui")
		r.offset = Vector2(0, ROW_TOP + ROW_STEP * i)
		r.pressed.connect(func(_n: String): _select(scroll + i))
		rows.append(r)
	popup = _make("popup_ui")
	popup.visible = false
	ui.pressed.connect(_on_button)
	popup.pressed.connect(_on_popup)
	visible = false


func _make(layout: String) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	add_child(v)
	return v


## Shop::SetTab + SetEnable(true).
func open(t := "item") -> void:
	visible = true
	# Скрытый Control не получал размеры от родителя — растянуть заново.
	for c: Control in [self as Control, ui, popup] + rows:
		c.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_set_tab(t)


func close() -> void:
	visible = false
	popup.visible = false
	closed.emit()


func _set_tab(t: String) -> void:
	tab = t
	sel = -1
	scroll = 0
	list = game.get_shop(tab)
	# Текущая вкладка — подсвеченная картинка *_on и надпись *_txt, остальные — кнопки и *2_txt.
	for n in ["item", "leaf", "gold"]:
		var on: bool = n == tab
		ui.show_item("tab_" + n, not on)
		ui.show_item("tab_%s_on" % n, on)
		ui.show_item(n + "_txt", on)
		ui.show_item(n + "2_txt", not on)
		ui.show_item("new_" + n, false)
	ui.show_item("moregold", tab == "item")
	ui.show_item("moreleaf", false)
	_refresh()


func _refresh() -> void:
	var p: Dictionary = game.get_progress()
	ui.set_text("gold_num", str(int(p.gold)))
	ui.set_text("leaf_num", str(int(p.leaf)))
	ui.set_text("shop_txt", "Shop")
	ui.set_text("buy_txt", "BUY")
	ui.set_text("close_txt", "CLOSE")
	for i in ROWS:
		var r := rows[i]
		var k := scroll + i
		r.visible = k < list.size()
		if not r.visible:
			continue
		var e: Dictionary = list[k]
		r.set_icon("icon", "item_icon_ani", str(e.icon))
		r.set_text("name_txt", str(e.title))
		r.set_text("comment_txt", str(e.comment))
		r.set_text("slot_num", str(int(e.price)))
		r.show_item("slot_num2", false)
		r.show_item("slot_gold", not bool(e.leaf))
		r.show_item("slot_leaf", bool(e.leaf))
		r.set_text("slot_supply_num", "x%d" % int(e.count) if str(e.kind) != "gold" else "")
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
	var what := "%s x%d" % [str(e.title), int(e.count)] if str(e.kind) != "gold" else str(e.title)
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
			_refresh()
			_ask(game.text("shop_success"))
		"no_gold":
			# Не хватает золота — предложить вкладку GOLD (PopupMethod, окно типа 3).
			_ask(game.text("no_gold"), func(): _set_tab("gold"))
		"no_leaf":
			_ask(game.text("no_leaf").get_slice("?", 0).get_slice(".", 0) + ".\n" + NO_IAP)
		_:
			_ask(game.text(err))


func _on_button(name: String) -> void:
	match name:
		"tab_item":
			_set_tab("item")
		"tab_gold", "moregold":
			_set_tab("gold")
		"tab_leaf", "moreleaf":
			_ask(NO_IAP)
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
			var uis: Array = [popup] if popup.visible else [ui] + rows
			if event.pressed:
				_dragging = not popup.visible
				_drag_y = 0.0
				for v: UiView in uis:
					if v.visible and v.press(event.position):
						return
			else:
				_dragging = false
				for v: UiView in uis:
					if v.visible and v.release(event.position):
						return
	elif event is InputEventMouseMotion and _dragging:
		# Перетаскивание списка — по строке на шаг.
		_drag_y += event.relative.y / (size.y / 480.0)
		while _drag_y > ROW_STEP * 0.6:
			_drag_y -= ROW_STEP * 0.6
			_scroll(-1)
		while _drag_y < -ROW_STEP * 0.6:
			_drag_y += ROW_STEP * 0.6
			_scroll(1)


func _scroll(d: int) -> void:
	var s := clampi(scroll + d, 0, maxi(0, list.size() - ROWS))
	if s != scroll:
		scroll = s
		_refresh()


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
		KEY_UP:
			_select(maxi(0, sel - 1))
			if sel < scroll:
				_scroll(-1)
		KEY_DOWN:
			_select(mini(list.size() - 1, sel + 1))
			if sel >= scroll + ROWS:
				_scroll(1)
	get_viewport().set_input_as_handled()
