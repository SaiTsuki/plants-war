extends Control
## Инвентарь в бою (Inventory оригинала, раскладка ingame_inventory): 12 предметов на страницу,
## быстрые ячейки, USE, вход в магазин. Применение — PWGame.use_item (Inventory::UseItem в C++).

signal closed
signal used(item_id: int)  # предмет применён (расход уже в прогрессе — владельцу сохранить)

const UiView := preload("res://scripts/ui_view.gd")
const PAGE := 12
const COLS := 4
## Inventory::Initialize: IconSlideBar 224×168 от (−105, −154), ячейка 42, зазор 14×10 — сетка 4×3.
const ORIGIN := Vector2(-105, -154)
const STEP := Vector2(56, 52)

var game: PWGame
var models: PWModels
var shop: Control
var ui: UiView
var cells: Array[UiView] = []
var popup: UiView
var page := 0
var sel := -1  # Inventory+8: ячейка на странице
var quick_edit := false
var items_info := {}
var _popup_ok := Callable()


func setup(g: PWGame, m: PWModels, shop_overlay: Control) -> void:
	game = g
	models = m
	shop = shop_overlay
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	ui = _make("inven_ui")
	for i in PAGE:
		# item_sel_ui в бою — с inventory_ani (main_resourcelist), в меню — с main_ani.
		var c := _make("item_sel_ui", "inventory_ani")
		c.offset = ORIGIN + Vector2(STEP.x * (i % COLS), STEP.y * (i / COLS)) + Vector2(21, 21)
		c.pressed.connect(_on_cell.bind(i))
		cells.append(c)
	popup = _make("popup_ui")
	popup.visible = false
	ui.pressed.connect(_on_button)
	popup.pressed.connect(_on_popup)
	for it in game.get_items():
		items_info[int(it.id)] = it
	visible = false


func _make(layout: String, ani := "") -> UiView:
	var v := UiView.new()
	v.setup(models, layout, ani)
	add_child(v)
	return v


func open() -> void:
	visible = true
	for c: Control in [self as Control, ui, popup] + cells:
		c.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	sel = -1
	refresh()


func close() -> void:
	visible = false
	popup.visible = false
	closed.emit()


func _owned() -> Array:
	return game.get_progress().get("items", [])


func _selected_id() -> int:
	var owned := _owned()
	var k := page * PAGE + sel
	return int(owned[k].id) if sel >= 0 and k < owned.size() else 0


func refresh() -> void:
	var p: Dictionary = game.get_progress()
	var owned: Array = p.get("items", [])
	var pages := maxi(1, (owned.size() + PAGE - 1) / PAGE)
	page = clampi(page, 0, pages - 1)
	ui.set_text("gold_num", str(int(p.gold)))
	ui.set_text("leaf_num", str(int(p.leaf)))
	ui.set_text("inventory_txt", "Inventory")
	ui.set_text("use_txt", "USE")
	ui.set_text("use_off_txt", "USE")
	ui.set_text("close_txt", "CLOSE")
	ui.set_text("shop_txt", "SHOP")
	ui.show_item("left", pages > 1)
	ui.show_item("right", pages > 1)
	ui.show_item("quick_off", not quick_edit)
	ui.show_item("quick_on", quick_edit)
	var quick: Array = p.get("quick", [0, 0, 0])
	for i in 3:
		var id := int(quick[i])
		var n := 0
		for o in owned:
			if int(o.id) == id:
				n = int(o.count)
		ui.set_text("quick%d" % (i + 1), str(n) if id > 0 else "")
		ui.set_icon("quick%d" % (i + 1), "item_icon_ani", str(items_info.get(id, {}).get("icon", "")) if id > 0 else "")
	for i in PAGE:
		var c := cells[i]
		var k := page * PAGE + i
		var has := k < owned.size()
		var id := int(owned[k].id) if has else 0
		c.show_item("icon", has)
		if has:
			c.set_icon("icon", "item_icon_ani", str(items_info.get(id, {}).get("icon", "")))
		c.set_text("num", str(int(owned[k].count)) if has else "")
		c.show_item("slot_down", has and i == sel)
		c.show_item("zero", false)
		# Идёт перезарядка — затемнение cooltime.
		c.show_item("cooltime", has and game.item_cooldown(id) > 0.0)
		c.show_item("add", has and quick_edit)
	var id := _selected_id()
	var usable := id > 0
	ui.show_item("use", usable)
	ui.show_item("use_txt", usable)
	ui.show_item("use_off", not usable)
	ui.show_item("use_off_txt", not usable)
	ui.show_item("icon", usable)
	ui.show_item("guide_txt", not usable)
	ui.show_item("name_txt", usable)
	ui.show_item("comment_txt", usable)
	if usable:
		var it: Dictionary = items_info.get(id, {})
		ui.set_icon("icon", "item_icon_ani", str(it.get("icon", "")))
		ui.set_text("name_txt", str(it.get("title", "")))
		ui.set_text("comment_txt", str(it.get("info", "")))
	else:
		ui.set_text("guide_txt", game.text("inventory_comment"))


## Применить предмет (Inventory::UseItem); ошибка — окном. true — применён.
func use(id: int) -> bool:
	var err: String = game.use_item(id)
	if err == "":
		used.emit(id)
		refresh()
		return true
	if err != "no_item":
		_ask(game.text(err))
	return false


func _on_cell(name: String, i: int) -> void:
	var owned := _owned()
	var k := page * PAGE + i
	if k >= owned.size():
		sel = -1
		refresh()
		return
	if name == "add":
		game.add_quick(int(owned[k].id))
		used.emit(0)  # быстрые ячейки поменялись — сохранить
		refresh()
		return
	if sel == i:
		# Повторное касание выбранного — "Use [a]?".
		var id := int(owned[k].id)
		var title := str(items_info.get(id, {}).get("title", ""))
		_ask(game.text("inven_use_item").replace("[a]", title), func(): use(id))
		return
	sel = i
	refresh()


func _on_button(name: String) -> void:
	match name:
		"close":
			close()
		"use":
			var id := _selected_id()
			if id > 0:
				use(id)
		"left", "right":
			var pages := maxi(1, (_owned().size() + PAGE - 1) / PAGE)
			page = (page + (1 if name == "right" else pages - 1)) % pages
			sel = -1
		"quick_off":
			quick_edit = true
		"quick_on":
			quick_edit = false
		"quick1", "quick2", "quick3":
			game.remove_quick(int(name.right(1)) - 1)
			used.emit(0)
		"shop", "cart":
			shop.open("item")
	refresh()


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


func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.6))




func _gui_input(event: InputEvent) -> void:
	accept_event()
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		var uis: Array = [popup] if popup.visible else [ui] + cells
		for v: UiView in uis:
			if v.visible and (v.press(event.position) if event.pressed else v.release(event.position)):
				return


func _unhandled_key_input(event: InputEvent) -> void:
	if not visible or not event.pressed or event.echo:
		return
	match event.keycode:
		KEY_ESCAPE, KEY_I:
			if popup.visible:
				_on_popup("cancel")
			else:
				close()
		KEY_ENTER, KEY_KP_ENTER:
			if popup.visible:
				_on_popup("ok" if popup.by_name.ok.visible else "ok2")
			else:
				_on_button("use")
	get_viewport().set_input_as_handled()
