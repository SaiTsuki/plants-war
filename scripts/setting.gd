extends Control
## Подготовка к бою (SettingScene оригинала): шаг героя — выбор, открытие, очки характеристик;
## шаг союзников — вкладка PLANTS (открытие, отряд в ячейках по PLANT POINTS, докупка ячеек и очков, START)
## и вкладка ITEM (инвентарь, быстрые ячейки для боя, вход в магазин).
## Правила — в pw::Progress (C++), здесь только вид и ввод. Экран 320×480, масштаб по высоте окна.

const UiView := preload("res://scripts/ui_view.gd")
const VW := 320.0
const VH := 480.0
const MAIN := "main_ani"
const ICONS := "unit_icon_ani"
const TICK_MS := 17.0
## Свободные параметры: геометрия списков (IconSlideBar) по раскладкам. Ряд героев — шаг 56 px
## (SettingScene::InitHeroList: 0x38), полоса 320×75 под заголовком; союзники — сетка 2 ряда, отряд — 6 ячеек.
const HERO_ROW_Y := -139.0
const HERO_STEP := 56.0
const UNIT_TOP := -152.0
const UNIT_COLS := 6
const UNIT_STEP := 52.0
const UNIT_ROW_STEP := 60.0
const TRAY_Y := 75.0
const TRAY_STEP := 50.0
## Инвентарь (SettingScene::InitItemList): IconSlideBar 224×168 от (−105, −135), ячейка 42, зазор 14×10 —
## сетка 4×3, 12 предметов на страницу.
const ITEM_PAGE := 12
const ITEM_COLS := 4
const ITEM_ORIGIN := Vector2(-105, -135)
const ITEM_STEP := Vector2(56, 52)
const STAT_NAMES := ["power", "defense", "speed", "hp", "mp"]
const STAT_KEYS := ["power", "armor", "speed", "hp", "mp"]

var game := PWGame.new()
var models := PWModels.new()
var progress := {}
var heroes: Array = []
var npcs: Array = []
var step := "hero"  # hero | plants
var tab := "plants"  # вкладка шага союзников: plants | item
var item_page := 0  # SettingScene+0x2a0
var item_sel := 0   # SettingScene+600: выбранный предмет (id), 0 — нет
var quick_edit := false  # SettingScene+0x29c: кнопки "add" на предметах
var item_ui: UiView
var item_cells: Array[UiView] = []
var shop: Control
var items_info := {}  # id -> каталог предмета
var _ach_bar: Control
var info: Control      # окна информации (scripts/info_popups.gd)
var preview: TextureRect  # 3D-превью героя на шаге HERO (scripts/hero_preview.gd)
var view_hero := 1
var info_unit := -1  # союзник, описание которого внизу
var top: UiView
var bottom: UiView
var hero_ui: UiView
var plants_ui: UiView
var popup: UiView
var points_ui: UiView
var _popup_ok := Callable()  # что сделать по OK; пусто — просто закрыть
var _tex := {}  # ani -> текстуры
var _tick := 0
var _acc := 0.0
var _hero_scroll := 0.0
var _drag := ""  # hero | units — какой список тянем
var _drag_from := Vector2.ZERO
var _drag_moved := 0.0
var _music: AudioStreamPlayer
var _layer: Control
var _c: CanvasItem = self  # куда рисуют помощники: корень (фон) или слой иконок


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var dir := Session.data_dir()
	if not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры: " + game.error())
		return
	if not game.load_progress(Session.save_path()):
		push_error("Сохранение не читается: " + game.error())
	game.select_stage(Session.stage, Session.difficulty)
	heroes = game.get_catalog("player")
	npcs = game.get_catalog("npc")
	top = _make_ui("setting_top_ui")
	hero_ui = _make_ui("hero_ui")
	plants_ui = _make_ui("unit_ui")
	item_ui = _make_ui("item_ui")
	for i in ITEM_PAGE:
		var c := _make_ui("item_sel_ui")
		c.offset = _item_pos(i)
		item_cells.append(c)
	for it in game.get_items():
		items_info[int(it.id)] = it
	# Иконки — над панелями шага, под нижней/верхней панелью и окнами.
	_layer = Control.new()
	_layer.set_anchors_preset(Control.PRESET_FULL_RECT)
	_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_layer.draw.connect(_draw_icons)
	add_child(_layer)
	bottom = _make_ui("setting_bottom_ui")
	popup = _make_ui("popup_ui")
	points_ui = _make_ui("setting_popup4_ui")
	popup.visible = false
	points_ui.visible = false
	preview = preload("res://scripts/hero_preview.gd").new()
	add_child(preview)
	move_child(preview, _layer.get_index())
	preview.setup(models)
	info = preload("res://scripts/info_popups.gd").new()
	add_child(info)
	info.setup(game, models)
	info.unlock_unit.connect(func(id: int): _ask_unlock_unit(_npc(id)))
	info.buy_item.connect(func(_id: int): shop.open("item"))
	shop = preload("res://scripts/shop.gd").new()
	add_child(shop)
	shop.setup(game, models, Session.save_path())
	shop.bought.connect(_refresh)
	var ach_bar := preload("res://scripts/achievement_bar.gd").new()
	add_child(ach_bar)
	ach_bar.setup(game, models)
	_ach_bar = ach_bar
	shop.closed.connect(_refresh)
	_refresh()
	view_hero = int(progress.hero)
	_set_step("hero")
	_play_music("menu.mp3")
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--setting-shot="):
			# Снимок обоих шагов: путь_hero.png и путь_plants.png (визуальная проверка).
			var base := a.trim_prefix("--setting-shot=").trim_suffix(".png")
			for s in ["hero", "info", "plants", "item", "shop"]:
				if s == "item":
					_set_tab("item")
				elif s == "shop":
					shop.open("leaf")
				elif s == "info":
					_show_more()
				else:
					info.close_all()
					_set_step(s)
				await get_tree().create_timer(0.6).timeout
				await RenderingServer.frame_post_draw
				get_viewport().get_texture().get_image().save_png("%s_%s.png" % [base, s])
			get_tree().quit()


func _make_ui(layout: String) -> UiView:
	var v := UiView.new()
	if not v.setup(models, layout):
		v.free()
		push_error("нет раскладки " + layout)
		return null
	add_child(v)
	v.pressed.connect(_on_button.bind(v))
	return v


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


func _play_sound(name: String) -> void:
	var path := Session.data_dir() + "/Sound/" + name + ".wav"
	if name == "" or not FileAccess.file_exists(path):
		return
	var p := AudioStreamPlayer.new()
	p.stream = AudioStreamWAV.load_from_file(path)
	add_child(p)
	p.play()
	p.finished.connect(p.queue_free)


func _refresh() -> void:
	progress = game.get_progress()
	heroes = game.get_catalog("player")
	npcs = game.get_catalog("npc")
	top.set_text("gold_num", str(int(progress.gold)))
	top.set_text("leaf_num", str(int(progress.leaf)))
	_update_hero_panel()
	_update_plants_panel()
	_update_item_panel()


func _hero(id: int) -> Dictionary:
	for h in heroes:
		if int(h.id) == id:
			return h
	return {}


func _npc(id: int) -> Dictionary:
	for u in npcs:
		if int(u.id) == id:
			return u
	return {}


## SettingScene::InitHeroList / InitUnitList: что видно на шаге.
func _set_step(s: String) -> void:
	step = s
	tab = "plants"
	var hero_step := s == "hero"
	for n in ["hero", "hero_txt"]:
		top.show_item(n, hero_step)
	top.show_item("cart", true)
	_show_tabs()
	bottom.show_item("next", hero_step)
	bottom.show_item("next_txt", hero_step)
	bottom.show_item("start", not hero_step)
	bottom.show_item("start_txt", not hero_step)
	bottom.show_item("more", hero_step)
	bottom.show_item("icon", false)
	bottom.set_text("back_txt", "BACK")
	bottom.set_text("next_txt", "OK")
	bottom.set_text("start_txt", "START")
	if hero_step:
		_show_guide(game.text("hero_comment"))
	else:
		info_unit = -1
		_show_guide(game.text("char_comment"))
	_refresh()


## Вкладки шага союзников (TouchEndUnit/TouchEndItem "tab_*_off" -> ChangeMode): активная — картинка, другая — кнопка.
func _show_tabs() -> void:
	var hero_step := step == "hero"
	var plants := not hero_step and tab == "plants"
	var items := not hero_step and tab == "item"
	hero_ui.visible = hero_step
	if preview:
		preview.visible = hero_step
	plants_ui.visible = plants
	item_ui.visible = items
	for c in item_cells:
		c.visible = items
	top.show_item("tab_plants", plants)
	top.show_item("tab_plants_off", items)
	top.show_item("plants_txt", not hero_step)
	top.show_item("tab_item", items)
	top.show_item("tab_item_off", plants)
	top.show_item("item_txt", not hero_step)


func _set_tab(t: String) -> void:
	tab = t
	_show_tabs()
	if t == "item":
		item_sel = 0
		_show_guide(game.text("item_comment"))
	else:
		info_unit = -1
		_show_guide(game.text("char_comment"))
	_refresh()


func _show_guide(text: String) -> void:
	bottom.show_item("guide_txt", true)
	bottom.show_item("name_txt", false)
	bottom.show_item("comment_txt", false)
	bottom.set_text("guide_txt", text)


func _show_info(title: String, comment: String) -> void:
	bottom.show_item("guide_txt", false)
	bottom.show_item("name_txt", true)
	bottom.show_item("comment_txt", true)
	bottom.set_text("name_txt", title)
	bottom.set_text("comment_txt", comment)


## Панель героя (hero.xml): имя, характеристики с докупленными очками, очки sp, замок и условия открытия.
func _update_hero_panel() -> void:
	var h := _hero(view_hero)
	if h.is_empty():
		return
	# 3D-превью (hero_preview, SettingScene::DrawHero) — в рамке preview раскладки hero.xml.
	if preview:
		preview.visible = step == "hero"
		preview.show_model(str(h.name))
		var sc := _scale()
		var sz := Vector2(110, 120)
		preview.position = _to_screen(Vector2(-58, 14) - sz * 0.5)
		preview.size = sz * sc
		preview.modulate = Color(0.35, 0.35, 0.35) if not bool(h.unlocked) else Color.WHITE
	var unlocked := bool(h.unlocked)
	hero_ui.set_text("name_txt", str(h.title).strip_edges())
	hero_ui.set_text("sp_num", str(int(progress.sp)))
	var st: Array = game.get_hero_stats(view_hero)
	for i in 5:
		var n: String = STAT_NAMES[i]
		var add := int(st[i])
		hero_ui.set_text(n + "_num", "%d (+%d)" % [int(h[STAT_KEYS[i]]), add] if add > 0 else str(int(h[STAT_KEYS[i]])))
		hero_ui.show_item(n + "_add", unlocked)
		# Полоса: докупленные очки из 10 — над дорожкой statbar, под цифрами (свободный параметр:
		# дорожка 77×5 px от x = 32 раскладки).
		var y := float([-43, -13, 17, 47, 77][i])
		hero_ui.set_fill(n, Rect2(VW * 0.5 + 32, VH * 0.5 + y - 2.5, 77.0 * add / 10.0, 5), Color(0.98, 0.78, 0.2), n + "_statbar")
	hero_ui.show_item("lock", not unlocked)
	hero_ui.show_item("unlock", not unlocked)
	hero_ui.show_item("unlock_txt", not unlocked)
	hero_ui.set_text("unlock_txt", "UNLOCK")
	hero_ui.show_item("info", true)
	# Условия открытия: прохождения normal/hard/hell и цена.
	var cond := []
	for d in [["normal", "NORMAL"], ["hard", "HARD"], ["hell", "HELL"]]:
		if int(h[d[0]]) > 0:
			cond.append("%s %d" % [d[1], int(h[d[0]])])
	var show_limit := not unlocked
	hero_ui.show_item("limit", false)
	hero_ui.show_item("limit3_txt", show_limit and not cond.is_empty())
	hero_ui.show_item("limit_txt", false)
	hero_ui.show_item("limit2_txt", show_limit)
	hero_ui.set_text("limit3_txt", ", ".join(cond) + " CLEAR")
	hero_ui.set_text("limit2_txt", "%d %s" % [int(h.cost), game.text("leaf" if bool(h.leaf) else "gold")])


## PLANT POINTS (plants.xml): занято / стадия(+докуплено), красным — перебор (SettingScene::CalcUnitPoint).
func _update_plants_panel() -> void:
	var used := int(progress.unit_points_used)
	var cap := int(progress.stage_points)
	var bonus := int(progress.standby_bonus)
	plants_ui.set_text("standby_txt", "PLANTS POINT")
	plants_ui.set_text("standby_num", "%d / %d" % [used, cap] if bonus == 0 else "%d / %d+%d" % [used, cap, bonus])
	var e: Dictionary = plants_ui.by_name.get("standby_num", {})
	if not e.is_empty():
		e.color = Color(1, 0, 0) if used > cap + bonus else Color(1, 1, 1)


## Инвентарь (item.xml + item_sel.xml): страница предметов, быстрые ячейки, режим добавления в них.
func _update_item_panel() -> void:
	if item_ui == null:
		return
	if bottom and step != "hero":
		bottom.show_item("more", (tab == "plants" and info_unit >= 0) or (tab == "item" and item_sel > 0))
	var owned: Array = progress.get("items", [])
	var pages := maxi(1, (owned.size() + ITEM_PAGE - 1) / ITEM_PAGE)
	item_page = clampi(item_page, 0, pages - 1)
	item_ui.set_text("inventory_txt", "INVENTORY")
	item_ui.set_text("shop_txt", "SHOP")
	item_ui.show_item("left", pages > 1)
	item_ui.show_item("right", pages > 1)
	item_ui.show_item("quick_off", not quick_edit)
	item_ui.show_item("quick_on", quick_edit)
	var quick: Array = progress.get("quick", [0, 0, 0])
	for i in 3:
		var id := int(quick[i])
		item_ui.set_text("quick%d" % (i + 1), "%d" % _owned(id) if id > 0 else "")
		item_ui.set_icon("quick%d" % (i + 1), "item_icon_ani", str(items_info.get(id, {}).get("icon", "")) if id > 0 else "")
	for i in ITEM_PAGE:
		var c := item_cells[i]
		var k := item_page * ITEM_PAGE + i
		var has := k < owned.size()
		var id := int(owned[k].id) if has else 0
		c.show_item("icon", has)
		if has:
			c.set_icon("icon", "item_icon_ani", str(items_info.get(id, {}).get("icon", "")))
		c.set_text("num", str(int(owned[k].count)) if has else "")
		c.show_item("slot_down", has and id == item_sel)
		c.show_item("zero", false)
		c.show_item("cooltime", false)
		c.show_item("add", has and quick_edit)


func _owned(id: int) -> int:
	for o in progress.get("items", []):
		if int(o.id) == id:
			return int(o.count)
	return 0


func _item_pos(i: int) -> Vector2:
	# IconSlideBar::AlignIcon: столбец·(ячейка + зазор) + полъячейки.
	return ITEM_ORIGIN + Vector2(ITEM_STEP.x * (i % ITEM_COLS), ITEM_STEP.y * (i / ITEM_COLS)) + Vector2(21, 21)


func _on_item_cell(i: int, name: String) -> void:
	var owned: Array = progress.get("items", [])
	var k := item_page * ITEM_PAGE + i
	if k >= owned.size():
		item_sel = 0
		_refresh()
		return
	var id := int(owned[k].id)
	if name == "add":
		# "add": в первую пустую быструю ячейку.
		game.add_quick(id)
		_play_sound("interface_install")
		_save_and_refresh()
		return
	item_sel = id
	var it: Dictionary = items_info.get(id, {})
	_show_info("%s  x%d" % [str(it.get("title", "")), int(owned[k].count)], str(it.get("info", "")))
	_refresh()


# --- всплывающие окна (popup.xml, setting_popup4.xml) ---

## Сообщение (ok2) или вопрос (ok/cancel) с действием по OK.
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


func _alert(err: String) -> void:
	if err != "":
		_ask(game.text(err))


## "[a] [b] are required": цена и валюта.
func _price_text(id: String, price: int, leaf: bool) -> String:
	return game.text(id).replace("[a]", str(price)).replace("[b]", game.text("leaf" if leaf else "gold"))


func _show_points() -> void:
	points_ui.visible = true
	var once := int(progress.standby_once)
	var all := int(progress.standby_all)
	var po: Array = progress.price_once_standby
	var pa: Array = progress.price_all_standby
	points_ui.set_text("information_txt", "Plants Point")
	points_ui.set_text("txt", game.text("plantspoint_this"))
	points_ui.set_text("txt2", game.text("plantspoint_all"))
	points_ui.set_text("info", game.text("plantspoint_info"))
	points_ui.set_text("once_num", str(once))
	points_ui.set_text("infinity_num", str(all))
	points_ui.set_text("total_num", str(mini(3, once + all)))
	points_ui.set_text("once_gold_num", str(int(po[once].price)) if once < po.size() else "-")
	points_ui.set_text("infinity_leaf_num", str(int(pa[all].price)) if all < pa.size() else "-")
	points_ui.set_text("close_txt", "CLOSE")


func _buy_points(all_stages: bool) -> void:
	var list: Array = progress.price_all_standby if all_stages else progress.price_once_standby
	var n := int(progress.standby_all if all_stages else progress.standby_once)
	if int(progress.standby_all) + int(progress.standby_once) >= 3 or n >= list.size():
		_alert("plantspoint_max")
		return
	var pr: Dictionary = list[n]
	_ask(_price_text("standby_add", int(pr.price), bool(pr.leaf)), func():
		_alert(game.buy_standby(all_stages))
		_save_and_refresh()
		_show_points())


func _save_and_refresh() -> void:
	game.save_progress(Session.save_path())
	_refresh()


# --- кнопки раскладок ---

func _on_button(name: String, ui: UiView) -> void:
	_play_sound(str(ui.by_name[name].get("sound", "interface_button")) if ui.by_name.has(name) else "")
	if ui == popup:
		popup.visible = false
		var cb := _popup_ok
		_popup_ok = Callable()
		if name == "ok" and cb.is_valid():
			cb.call()
		return
	if ui == points_ui:
		match name:
			"btn":
				_buy_points(false)
			"btn2":
				_buy_points(true)
			"close":
				points_ui.visible = false
		return
	if ui == hero_ui and name == "info":
		_show_more()
		return
	if ui == hero_ui:
		var i := STAT_NAMES.find(name.trim_suffix("_add"))
		if name.ends_with("_add") and i >= 0:
			var err: String = game.add_stat(view_hero, i)
			if err == "no_stat":
				# "Purchase at the Shop?" — очки sp продаются на вкладке ITEM магазина.
				_ask(game.text(err), func(): shop.open("item"))
			else:
				_alert(err)
			_save_and_refresh()
		elif name == "unlock":
			_unlock_hero(view_hero)
		return
	if ui == plants_ui and name == "supply":
		_show_points()
		return
	if ui == item_ui:
		match name:
			"left", "right":
				var pages := maxi(1, (progress.get("items", []).size() + ITEM_PAGE - 1) / ITEM_PAGE)
				item_page = (item_page + (1 if name == "right" else pages - 1)) % pages
				item_sel = 0
			"quick_off":
				quick_edit = true
			"quick_on":
				quick_edit = false
			"quick1", "quick2", "quick3":
				game.remove_quick(int(name.right(1)) - 1)
				game.save_progress(Session.save_path())
			"shop":
				shop.open("item")
		_refresh()
		return
	var cell := item_cells.find(ui)
	if cell >= 0:
		_on_item_cell(cell, name)
		return
	match name:
		"more":
			_show_more()
		"cart":
			shop.open("item")
		"tab_item_off":
			_set_tab("item")
		"tab_plants_off":
			_set_tab("plants")
		"next":
			_set_step("plants")
		"back":
			if step == "plants":
				_set_step("hero")
			else:
				game.save_progress(Session.save_path())
				Session.to_worldmap()
		"start":
			_try_start()


func _ask_unlock_unit(u: Dictionary) -> void:
	_ask(_price_text("unit_unlock", int(u.cost), bool(u.leaf)), func():
		_alert(game.unlock_unit(int(u.id)))
		_save_and_refresh())


## Кнопка "more" / "info": окно информации о том, что выбрано на шаге (SettingScene::Popup*Info).
func _show_more() -> void:
	if step == "hero":
		info.show_hero(_hero(view_hero), game.get_hero_stats(view_hero))
	elif tab == "plants" and info_unit >= 0:
		info.show_unit(_npc(info_unit))
	elif tab == "item" and item_sel > 0:
		info.show_item(items_info.get(item_sel, {}))


func _unlock_hero(id: int) -> void:
	var h := _hero(id)
	if int(progress.clears[0]) < int(h.normal) or int(progress.clears[1]) < int(h.hard) or int(progress.clears[2]) < int(h.hell):
		_alert("error_condition")
		return
	_ask(_price_text("hero_unlock", int(h.cost), bool(h.leaf)), func():
		var err := game.unlock_hero(id)
		if err == "":
			game.select_hero(id)
		_alert(err)
		_save_and_refresh())


## TouchEndUnit "start": пустой отряд — нельзя; остались очки — переспросить; иначе "Start Game?".
func _try_start() -> void:
	var err: String = game.check_start()
	if err == "unit_zero":
		_alert(err)
		return
	var go := func():
		game.save_progress(Session.save_path())
		Session.start_battle(int(progress.stage), int(progress.difficulty))
	if err == "more_unit":
		_ask(game.text("more_unit"), go)
	else:
		_ask(game.text("game_start"), go)


# --- списки иконок ---

func _process(delta: float) -> void:
	_acc += delta * 1000.0
	while _acc >= TICK_MS:
		_acc -= TICK_MS
		_tick += 1
	queue_redraw()
	if _layer:
		_layer.queue_redraw()
	if _ach_bar:
		_ach_bar.poll()


func _scale() -> float:
	return size.y / VH


## Точка раскладки (от центра 320×480) -> экран; по Y, как UiView, без прижатия (списки — в середине).
func _to_screen(p: Vector2) -> Vector2:
	var s := _scale()
	return Vector2(size.x * 0.5 + p.x * s, size.y * 0.5 + p.y * s)


func _to_layout(p: Vector2) -> Vector2:
	var s := _scale()
	return Vector2((p.x - size.x * 0.5) / s, (p.y - size.y * 0.5) / s)


func _hero_pos(i: int) -> Vector2:
	return Vector2(-VW * 0.5 + HERO_STEP * 0.5 + HERO_STEP * i - _hero_scroll, HERO_ROW_Y)


func _unit_pos(i: int) -> Vector2:
	return Vector2(UNIT_STEP * (i % UNIT_COLS - (UNIT_COLS - 1) * 0.5), UNIT_TOP + UNIT_ROW_STEP * (i / UNIT_COLS))


func _tray_pos(i: int) -> Vector2:
	return Vector2(-125.0 + TRAY_STEP * i, TRAY_Y)


func _draw() -> void:
	_c = self
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)
	_draw_movie(MAIN, "bg_default", 0, _to_screen(Vector2.ZERO), _scale())


func _draw_icons() -> void:
	_c = _layer
	var s := _scale()
	if step == "hero":
		for i in heroes.size():
			var h: Dictionary = heroes[i]
			var p := _hero_pos(i)
			if absf(p.x) > VW * 0.5 - 21:
				continue
			_draw_slot(p, s, str(h.name), int(h.id) == int(progress.hero), not bool(h.unlocked))
			if int(h.id) == view_hero:
				_draw_movie(MAIN, "slot_down", _tick, _to_screen(p), s)
		pass
	elif tab == "plants":
		for i in npcs.size():
			var u: Dictionary = npcs[i]
			var p := _unit_pos(i)
			_draw_slot(p, s, str(u.name), int(u.id) == info_unit, not bool(u.unlocked))
			_draw_cost(p, s, u)
		var tray: Array = progress.tray
		for i in tray.size():
			var p := _tray_pos(i)
			var open := i < int(progress.unit_slots)
			var u := _npc(int(tray[i])) if open else {}
			_draw_slot(p, s, str(u.get("name", "")), false, not open)
			if open and not u.is_empty():
				_draw_movie(MAIN, "slot_x", 0, _to_screen(p + Vector2(15, -15)), s)
			elif not open and i == int(progress.unit_slots):
				var pr: Dictionary = progress.price_unit_slot[i - 3]
				_draw_price(p + Vector2(0, 22), s, int(pr.price), bool(pr.leaf))
	_c.draw_set_transform(Vector2.ZERO)
	_c = self


## Ячейка (hero_sel.xml / setting_sel.xml): рамка, иконка, замок.
func _draw_slot(p: Vector2, s: float, icon: String, selected: bool, locked: bool) -> void:
	var at := _to_screen(p)
	_draw_movie(MAIN, "slot_down" if selected else "slot", 0, at, s)
	if icon != "":
		_draw_movie(ICONS, icon, 0, at, s)
	if locked:
		_draw_movie(MAIN, "slot_lock", 0, _to_screen(p + Vector2(15, -15)), s)


## Цена закрытого союзника и стоимость в PLANT POINTS (slot_supply).
func _draw_cost(p: Vector2, s: float, u: Dictionary) -> void:
	_draw_movie(MAIN, "slot_supply", 0, _to_screen(p + Vector2(-19, -14)), s)
	_draw_label(p + Vector2(-9, -15), str(int(u.unit_point)), s, 12)
	if not bool(u.unlocked):
		_draw_price(p + Vector2(0, 22), s, int(u.cost), bool(u.leaf))


func _draw_price(p: Vector2, s: float, price: int, leaf: bool) -> void:
	_draw_movie(MAIN, "slot_leaf" if leaf else "slot_gold", 0, _to_screen(p + Vector2(-16, 0)), s)
	_draw_label(p + Vector2(-9, 0), str(price), s, 11)


func _draw_label(p: Vector2, text: String, s: float, size_px: int) -> void:
	var fnt := ThemeDB.fallback_font
	var fs := maxi(1, int(round(size_px * 1.25 * s)))
	var at := _to_screen(p)
	_c.draw_set_transform(Vector2.ZERO)
	_c.draw_string_outline(fnt, at + Vector2(0, fnt.get_ascent(fs) * 0.5), text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, 4, Color.BLACK)
	_c.draw_string(fnt, at + Vector2(0, fnt.get_ascent(fs) * 0.5), text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color.WHITE)


func _textures(ani: String, movie: String) -> Array:
	if not _tex.has(ani):
		var info: Dictionary = models.ani_movie_info(ani, movie)
		if info.is_empty():
			return []
		_tex[ani] = info.textures
	return _tex[ani]


func _draw_movie(ani: String, movie: String, t: int, origin: Vector2, s: float) -> void:
	var info: Dictionary = models.ani_movie_info(ani, movie)
	var length := int(info.get("length", 0))
	if length <= 0:
		return
	var textures := _textures(ani, movie)
	var f: PackedFloat32Array = models.ani_movie_frame(ani, movie, t % length)
	for i in f.size() / 7:
		var k := i * 7
		var ti := int(f[k])
		if ti >= textures.size() or textures[ti] == null:
			continue
		var tex: Texture2D = textures[ti]
		_c.draw_set_transform(origin + Vector2(f[k + 1], f[k + 2]) * s, deg_to_rad(f[k + 5]), Vector2(f[k + 3], f[k + 4]) * s)
		_c.draw_texture(tex, -tex.get_size() * 0.5, Color(1, 1, 1, clampf(f[k + 6], 0, 1)))
	_c.draw_set_transform(Vector2.ZERO)


# --- ввод ---

func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		var modal := [popup] if popup.visible else [points_ui] if points_ui.visible else []
		var page: Array = [hero_ui] if step == "hero" else [plants_ui] if tab == "plants" else [item_ui] + item_cells
		var uis: Array = modal if not modal.is_empty() else [bottom, top] + page
		if event.pressed:
			for ui: UiView in uis:
				if ui and ui.visible and ui.press(event.position):
					return
			if not modal.is_empty():
				return
			var l := _to_layout(event.position)
			_drag = "hero" if step == "hero" and absf(l.y - HERO_ROW_Y) < 30 else "tap"
			_drag_from = event.position
			_drag_moved = 0.0
		else:
			for ui: UiView in uis:
				if ui and ui.visible and ui.release(event.position):
					return
			if _drag != "" and _drag_moved < 6.0 and modal.is_empty() and (step == "hero" or tab == "plants"):
				_tap(_to_layout(event.position))
			_drag = ""
	elif event is InputEventMouseMotion and _drag != "":
		var dx: float = event.relative.x / _scale()
		_drag_moved += absf(dx) + absf(event.relative.y / _scale())
		if _drag == "hero":
			_hero_scroll = clampf(_hero_scroll - dx, 0.0, maxf(0.0, heroes.size() * HERO_STEP - VW))


func _hit(p: Vector2, c: Vector2, half := 21.0) -> bool:
	return absf(p.x - c.x) <= half and absf(p.y - c.y) <= half


func _tap(l: Vector2) -> void:
	if step == "hero":
		for i in heroes.size():
			if _hit(l, _hero_pos(i)):
				var h: Dictionary = heroes[i]
				view_hero = int(h.id)
				_play_sound("interface_button")
				if bool(h.unlocked):
					game.select_hero(view_hero)
					game.save_progress(Session.save_path())
				_show_info(str(h.title).strip_edges(), str(h.comment))
				_refresh()
				return
		return
	# Отряд: крестик — снять, закрытая следующая ячейка — купить.
	var tray: Array = progress.tray
	for i in tray.size():
		var c := _tray_pos(i)
		if i < int(progress.unit_slots) and int(tray[i]) >= 0 and (_hit(l, c + Vector2(15, -15), 12.0) or _hit(l, c)):
			game.unequip_unit(i)
			_play_sound("interface_install")
			_save_and_refresh()
			return
		if i == int(progress.unit_slots) and _hit(l, c):
			var pr: Dictionary = progress.price_unit_slot[i - 3]
			_ask(_price_text("unlock_unit_slot", int(pr.price), bool(pr.leaf)), func():
				_alert(game.buy_unit_slot())
				_save_and_refresh())
			return
	for i in npcs.size():
		if _hit(l, _unit_pos(i)):
			var u: Dictionary = npcs[i]
			info_unit = int(u.id)
			_show_info("%s  (%d)" % [str(u.title).strip_edges(), int(u.unit_point)], str(u.comment))
			if not bool(u.unlocked):
				_ask_unlock_unit(u)
			else:
				var err: String = game.equip_unit(int(u.id))
				if err == "":
					_play_sound("interface_install")
				_alert(err)
				_save_and_refresh()
			return


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_ENTER, KEY_KP_ENTER:
				if popup.visible:
					_on_button("ok" if popup.by_name.ok.visible else "ok2", popup)
				elif step == "hero":
					_set_step("plants")
				else:
					_try_start()
			KEY_ESCAPE:
				if popup.visible:
					_on_button("cancel", popup)
				elif points_ui.visible:
					points_ui.visible = false
				else:
					_on_button("back", bottom)
