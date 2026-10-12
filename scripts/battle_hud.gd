extends Control
## Полоса скиллов и предметов боя, окно прокачки и выбор цели скилла (PlayScene оригинала).
## Полоса (PlayScene::PlayScene, IconSlideBar +0x1fc): 6 ячеек ingame_skill_sel 42×42 с зазором 10 от
## (−153, 143) раскладки — 3 активных скилла и 3 быстрых предмета (TouchEndMain "slot": < 3 — UseSkill).
## Окно прокачки (skill_upgrade_ui): 4 скилла от (−105, −81) и HP/MP от (−105, 2), ячейки 42, зазор 14.

signal use_skill(slot: int)          # скилл без цели — сразу
signal target_skill(slot: int)       # скилл с целью — ждать касания (skill_msg_ui)
signal use_quick(index: int)         # быстрый предмет 0..2
signal modal_changed(open: bool)     # окно прокачки открыто/закрыто (пауза)

const UiView := preload("res://scripts/ui_view.gd")
const BAR_ORIGIN := Vector2(-153, 143)
const BAR_STEP := 52.0
const ICON := 42.0
const UP_SKILLS := Vector2(-105, -81)
const UP_ABILITY := Vector2(-105, 2)
const UP_STEP := 56.0

var game: PWGame
var models: PWModels
var slots: Array[UiView] = []
var upgrade: UiView
var up_slots: Array[UiView] = []  # 4 скилла + HP + MP
var msg: UiView
var guide: UiView  # skill_guide_ui: описание четырёх скиллов (кнопка GUIDE окна прокачки)
var items_info := {}
var bar_skills: Array = []  # слот полосы -> ячейка скилла героя (только активные)
var aiming := -1            # ячейка скилла, ждущая цель
var _prev_cd := {}


func setup(g: PWGame, m: PWModels, layer: Control) -> void:
	game = g
	models = m
	for it in game.get_items():
		items_info[int(it.id)] = it
	for i in 6:
		var v := _make(layer, "ingame_skill_sel_ui")
		v.offset = BAR_ORIGIN + Vector2(BAR_STEP * i + ICON * 0.5, ICON * 0.5)
		v.pressed.connect(_on_slot.bind(i))
		slots.append(v)
	msg = _make(layer, "skill_msg_ui")
	msg.visible = false
	msg.pressed.connect(func(_n: String): cancel_aim())
	upgrade = _make(layer, "skill_upgrade_ui")
	upgrade.visible = false
	upgrade.pressed.connect(_on_upgrade)
	for i in 6:
		var v := _make(layer, "skill_sel_ui")
		var base := UP_SKILLS if i < 4 else UP_ABILITY
		v.offset = base + Vector2(UP_STEP * (i % 4) + ICON * 0.5, ICON * 0.5)
		v.pressed.connect(_on_up_slot.bind(i))
		v.visible = false
		up_slots.append(v)
	guide = _make(layer, "skill_guide_ui")
	guide.visible = false
	guide.pressed.connect(func(n: String): if n == "close": guide.visible = false)


func _make(layer: Control, layout: String) -> UiView:
	var v := UiView.new()
	if not v.setup(models, layout):
		push_error("нет раскладки " + layout)
	v.zoom = 1.6  # = HUD_ZOOM боя
	v.anchor_y = layout in ["ingame_skill_sel_ui", "skill_msg_ui"]
	layer.add_child(v)
	return v


## Раскладки, принимающие касания, сверху вниз.
func views() -> Array:
	if guide.visible:
		return [guide]
	if upgrade.visible:
		return [upgrade] + up_slots
	return ([msg] if msg.visible else []) + slots


func is_modal() -> bool:
	return upgrade.visible or guide.visible


# --- полоса ---

func update(hero_alive: bool) -> void:
	var skills: Array = game.get_skills()
	bar_skills.clear()
	for k in skills:
		if bool(k.active):
			bar_skills.append(k)
	var timers: Dictionary = game.get_item_timers()
	var quick: Array = game.get_progress().get("quick", [0, 0, 0])
	var owned := {}
	for o in game.get_progress().get("items", []):
		owned[int(o.id)] = int(o.count)
	var hero_mp := 0
	for u in game.get_units():
		if int(u.id) == int(game.get_status().get("hero", -1)):
			hero_mp = int(u.mp)
	for i in 6:
		var v := slots[i]
		var black := 0.0  # затемнение: не изучен
		var cd_frac := 0.0
		var no_mp := false
		if i < 3:
			var has := i < bar_skills.size()
			v.visible = has
			if not has:
				continue
			var k: Dictionary = bar_skills[i]
			v.set_icon("icon", "skill_icon_ani", str(k.icon))
			v.set_text("num", "")
			var lv := int(k.level)
			if lv < 1:
				black = 0.7
			else:
				var full := maxf(0.001, float(k.cd_full))
				cd_frac = clampf(float(k.cd) / full, 0.0, 1.0)
				no_mp = hero_mp < int(k.mp)
			# Перезарядка кончилась — вспышка cooltime (PlayScene::UpdateSkill).
			var key := "s%d" % i
			var was: float = _prev_cd.get(key, 0.0)
			if was > 0.0 and float(k.cd) <= 0.0:
				_flash(v)
			_prev_cd[key] = float(k.cd)
			v.show_item("zero", float(timers.get("short_skill", 0.0)) > 0.0 and lv > 0)
		else:
			var id := int(quick[i - 3])
			v.visible = true
			v.set_icon("icon", "item_icon_ani", str(items_info.get(id, {}).get("icon", "")) if id > 0 else "")
			v.show_item("icon", id > 0)
			v.set_text("num", str(owned.get(id, 0)) if id > 0 else "")
			v.show_item("zero", false)
			if id > 0:
				var t := float(items_info.get(id, {}).get("time", 0.0))
				var cd: float = game.item_cooldown(id)
				cd_frac = clampf(cd / maxf(0.001, t), 0.0, 1.0) if t > 0.0 else 0.0
				if int(owned.get(id, 0)) <= 0:
					black = 0.7
				var key := "q%d" % i
				if float(_prev_cd.get(key, 0.0)) > 0.0 and cd <= 0.0:
					_flash(v)
				_prev_cd[key] = cd
		v.show_item("slot_down", i < 3 and aiming >= 0 and i < bar_skills.size() and int(bar_skills[i].slot) == aiming)
		if not hero_alive:
			black = maxf(black, 0.5)
		# PlayScene::DrawMainUI: FillRect поверх иконки 42×42 (координаты 320×480 от угла, у ячейки — свои).
		var c := Vector2(160, 240) - Vector2(ICON, ICON) * 0.5
		v.set_fill("black", Rect2(c, Vector2(ICON, ICON) if black > 0.0 else Vector2.ZERO), Color(0, 0, 0, black), "icon")
		v.set_fill("cd", Rect2(c, Vector2(ICON, int(ICON * cd_frac))), Color(0.5, 0.5, 0.5, 0.5), "icon")
		v.set_fill("mp", Rect2(c, Vector2(ICON, ICON) if no_mp else Vector2.ZERO), Color(0, 0, 0.5, 0.5), "icon")
	if upgrade.visible:
		_update_upgrade()


func _flash(v: UiView) -> void:
	v.show_item("cooltime", true)
	v.set_movie("cooltime", "cooltime")
	v.by_name["cooltime"].tick = 0
	get_tree().create_timer(0.5).timeout.connect(func(): v.show_item("cooltime", false))


func _on_slot(_name: String, i: int) -> void:
	if i >= 3:
		use_quick.emit(i - 3)
		return
	if i >= bar_skills.size():
		return
	var k: Dictionary = bar_skills[i]
	if int(k.level) < 1:
		open_upgrade()
		return
	if aiming == int(k.slot):
		cancel_aim()
	elif bool(k.needs_target):
		aim(int(k.slot))
	else:
		use_skill.emit(int(k.slot))


## Выбор цели (skill_msg_ui: "TAP TO THE ENEMY OR TILE", CANCEL).
func aim(slot: int) -> void:
	aiming = slot
	msg.visible = true
	msg.set_text("txt", "TAP TO THE ENEMY OR TILE")
	target_skill.emit(slot)


func cancel_aim() -> void:
	aiming = -1
	msg.visible = false


# --- окно прокачки (кнопка "skill" нижней панели) ---

func open_upgrade() -> void:
	cancel_aim()
	upgrade.visible = true
	for v in up_slots:
		v.visible = true
	_update_upgrade()
	modal_changed.emit(true)


func close_upgrade() -> void:
	upgrade.visible = false
	for v in up_slots:
		v.visible = false
	modal_changed.emit(false)


func _update_upgrade() -> void:
	var points := game.get_skill_points()
	upgrade.set_text("upgrade_txt", "Upgrade")
	upgrade.set_text("skill_txt", "SKILL")
	upgrade.set_text("ability_txt", "ABILITY")
	upgrade.set_text("skillpoint_txt", "SKILL POINT")
	upgrade.set_text("sp_num", str(points))
	upgrade.set_text("close_txt", "CLOSE")
	upgrade.show_item("guide", true)
	upgrade.show_item("guide_txt", true)
	var skills: Array = game.get_skills()
	for i in 6:
		var v := up_slots[i]
		if i < 4:
			var has := i < skills.size()
			v.visible = has
			if not has:
				continue
			var k: Dictionary = skills[i]
			v.set_icon("icon", "skill_icon_ani", str(k.icon))
			v.show_item("levelbox", true)
			v.show_item("level", true)
			v.set_text("level", "LV %d" % int(k.level))
			v.set_text("num", "")
			v.show_item("add", bool(k.can_learn))
		else:
			v.set_icon("icon", "ui_ani", "icon_hp" if i == 4 else "icon_mp")
			v.show_item("levelbox", false)
			v.show_item("level", false)
			v.set_text("num", "")
			v.show_item("add", points > 0)


func _on_upgrade(name: String) -> void:
	if name == "close":
		close_upgrade()
	elif name == "guide":
		open_guide()


func open_guide() -> void:
	guide.visible = true
	guide.set_text("close_txt", "CLOSE")
	guide.set_text("guide_txt", "Guide")
	var skills: Array = game.get_skills()
	for i in 4:
		var n := i + 1
		var has := i < skills.size()
		for k in ["slot%d", "icon%d", "skill%d_name", "skill%d_comment"]:
			guide.show_item(k % n, has)
		if not has:
			continue
		guide.set_icon("icon%d" % n, "skill_icon_ani", str(skills[i].icon))
		guide.set_text("skill%d_name" % n, str(skills[i].name))
		guide.set_text("skill%d_comment" % n, str(skills[i].info))


func _on_up_slot(name: String, i: int) -> void:
	if name != "add":
		return
	if i < 4:
		game.learn_skill(i)
	else:
		game.train_hero(i == 4)  # HP +10 / MP +5 за очко
	_update_upgrade()
