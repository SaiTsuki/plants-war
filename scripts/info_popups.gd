extends Control
## Окна информации подготовки к бою (SettingScene::Popup*Info):
## герой — hero_info_ui (3D-превью, характеристики с очками sp, 4 скилла; касание скилла — PopupSkillInfo),
## союзник — setting_popup2_ui (HP/POWER/DEFENSE, UNLOCK у закрытого), предмет — setting_popup3_ui (цена, BUY),
## скилл — setting_popup_ui.
## Свободные параметры: скиллы в hero_info — ряд 4 ячейки 42 px с шагом 57 на y = 19 (IconSlideBar 320×56
## от (−106, −2), зазор 15 из InitHeroList); полосы характеристик — доля от максимума по каталогу.

## Описание в окне скилла: справа от иконки (x от −62), под строкой ACTIVE/PASSIVE (y от −28) до кнопок (y 24).
const COMMENT_POS := Vector2(33, -2)  # центр, px раскладки
const COMMENT_WIDTH := 190.0
const COMMENT_MAX_H := 52.0

signal unlock_unit(id: int)
signal buy_item(id: int)

const UiView := preload("res://scripts/ui_view.gd")
const HeroPreview := preload("res://scripts/hero_preview.gd")
const VH := 480.0
const SKILL_Y := 19.0
const SKILL_X0 := -85.0
const SKILL_STEP := 57.0

var game: PWGame
var models: PWModels
var hero_ui: UiView
var unit_ui: UiView
var item_ui: UiView
var skill_ui: UiView
var preview: TextureRect
var skills: Array = []
var current := {}
var max_stats := {}


func setup(g: PWGame, m: PWModels) -> void:
	game = g
	models = m
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	hero_ui = _make("hero_info_ui")
	preview = HeroPreview.new()
	add_child(preview)
	preview.setup(models)
	unit_ui = _make("setting_popup2_ui")
	item_ui = _make("setting_popup3_ui")
	skill_ui = _make("setting_popup_ui")
	for v in [hero_ui, unit_ui, item_ui, skill_ui]:
		v.visible = false
		v.pressed.connect(_on_button.bind(v))
	visible = false
	for t in ["player", "npc"]:
		for u in game.get_catalog(t):
			for k in ["hp", "power", "armor", "speed", "mp"]:
				max_stats[t + k] = maxf(float(max_stats.get(t + k, 1.0)), float(u[k]))


func _make(layout: String) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	add_child(v)
	return v


func _open(v: UiView) -> void:
	visible = true
	for c: Control in [self as Control, hero_ui, unit_ui, item_ui, skill_ui]:
		c.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	v.visible = true
	queue_redraw()


func close_all() -> void:
	for v in [hero_ui, unit_ui, item_ui, skill_ui]:
		v.visible = false
	preview.visible = false
	visible = false


## PopupHeroInfo: прибавки от очков — ×1.4 сила, ×1.2 защита, ×3 скорость, ×10 HP, ×5.4 MP (UpdateUnitData).
func show_hero(h: Dictionary, stats: Array) -> void:
	current = h
	skills = h.get("skills", [])
	var v := hero_ui
	v.set_text("information_txt", "Information")
	v.set_text("name_txt", str(h.title).strip_edges())
	v.set_text("comment_txt", str(h.info))
	# Описание героя длинное, а рамка comment — до кнопки CLOSE: шрифт мельче (в оригинале — растровый main_font2).
	v.by_name["comment_txt"].size = 10
	v.set_text("close_txt", "CLOSE")
	var mul := [1.4, 1.2, 3.0, 10.0, 5.4]
	var keys := ["power", "armor", "speed", "hp", "mp"]
	var names := ["power", "defense", "speed", "hp", "mp"]
	for i in 5:
		var add := int(float(stats[i]) * mul[i])
		var base := int(h[keys[i]])
		v.set_text(names[i] + "_num", "%d (+%d)" % [base, add] if add > 0 else str(base))
		var bar: Dictionary = v.by_name.get(names[i] + "_statbar", {})
		if not bar.is_empty():
			var frac := clampf(float(base + add) / float(max_stats.get("player" + keys[i], 1.0)), 0.0, 1.0)
			var p: Vector2 = bar.pos
			v.set_fill(names[i], Rect2(Vector2(160, 240) + p - Vector2(38, 2.5), Vector2(77.0 * frac, 5)), Color(0.98, 0.78, 0.2), names[i] + "_statbar")
	_open(v)
	preview.visible = true
	preview.show_model(str(h.name))
	_place_preview(Vector2(-45, -85), Vector2(110, 110))


func show_unit(u: Dictionary) -> void:
	current = u
	var v := unit_ui
	v.set_text("information_txt", "Information")
	v.set_text("name_txt", "%s  (%d)" % [str(u.title).strip_edges(), int(u.unit_point)])
	v.set_text("comment_txt", str(u.info))
	v.set_text("close_txt", "CLOSE")
	v.set_text("unlock_txt", "UNLOCK")
	v.set_icon("icon", "unit_icon_ani", str(u.name))
	for p in [["hp", "hp", "hp"], ["attack", "power", "power"], ["defense", "armor", "armor"]]:
		v.set_text(p[0] + "_num", str(int(u[p[1]])))
		var bar: Dictionary = v.by_name.get(p[0] + "_statbar", {})
		if not bar.is_empty():
			var frac := clampf(float(u[p[1]]) / float(max_stats.get("npc" + p[2], 1.0)), 0.0, 1.0)
			var bp: Vector2 = bar.pos
			v.set_fill(p[0], Rect2(Vector2(160, 240) + bp - Vector2(38, 2.5), Vector2(77.0 * frac, 5)), Color(0.98, 0.78, 0.2), p[0] + "_statbar")
	var locked := not bool(u.unlocked)
	v.show_item("unlock", locked)
	v.show_item("unlock_txt", locked)
	_open(v)


func show_item(it: Dictionary) -> void:
	current = it
	var v := item_ui
	v.set_text("information_txt", "Information")
	v.set_text("name_txt", str(it.title))
	v.set_text("comment_txt", str(it.info))
	v.set_text("close_txt", "CLOSE")
	v.set_text("buy_txt", "BUY")
	v.set_icon("icon", "item_icon_ani", str(it.icon))
	v.set_text("slot_num", str(int(it.cost)))
	v.show_item("slot_num2", false)
	v.show_item("slot_gold", not bool(it.leaf))
	v.show_item("slot_leaf", bool(it.leaf))
	_open(v)


func show_skill(k: Dictionary) -> void:
	var v := skill_ui
	v.set_text("name", str(k.title))
	v.set_text("info", "ACTIVE" if bool(k.active) else "PASSIVE")
	# comment_txt в раскладке выключен: описание скилла (skill_info) между строкой ACTIVE/PASSIVE и кнопками.
	# Положение и высота — свободные параметры порта (те же числа в tools/text_audit.gd).
	var c: Dictionary = v.by_name.comment_txt
	c["pos"] = COMMENT_POS
	c["max_h"] = COMMENT_MAX_H
	c["width"] = COMMENT_WIDTH
	v.show_item("comment_txt", true)
	v.set_text("comment_txt", str(k.info))
	v.set_text("close_txt", "CLOSE")
	v.set_icon("icon", "skill_icon_ani", str(k.icon))
	for n in ["ok", "ok_txt", "cancel", "cancel_txt", "slot_down"]:
		v.show_item(n, false)
	_open(v)


func _place_preview(center: Vector2, sz: Vector2) -> void:
	var s := size.y / VH
	preview.position = size * 0.5 + (center - sz * 0.5) * s
	preview.size = sz * s


func _on_button(name: String, v: UiView) -> void:
	match name:
		"close", "ok", "cancel":
			v.visible = false
			if v == hero_ui:
				preview.visible = false
			if not (hero_ui.visible or unit_ui.visible or item_ui.visible or skill_ui.visible):
				visible = false
			queue_redraw()
		"unlock":
			close_all()
			unlock_unit.emit(int(current.id))
		"buy":
			close_all()
			buy_item.emit(int(current.id))


func _skill_pos(i: int) -> Vector2:
	return Vector2(SKILL_X0 + SKILL_STEP * i, SKILL_Y)


func _to_screen(p: Vector2) -> Vector2:
	return size * 0.5 + p * (size.y / VH)


## Иконки скиллов героя в окне героя (рисуются поверх раскладки).
func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(0, 0, 0, 0.55))
	# hero_info — полноэкранное окно без своей подложки: под ним фон экрана (main_ani "bg_default").
	if hero_ui and hero_ui.visible:
		draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)
		var info: Dictionary = models.ani_movie_info("main_ani", "bg_default")
		if not info.is_empty():
			var tex: Array = info.textures
			var s := size.y / VH
			var f: PackedFloat32Array = models.ani_movie_frame("main_ani", "bg_default", 0)
			for j in f.size() / 7:
				var k := j * 7
				var tx: Texture2D = tex[int(f[k])]
				draw_set_transform(size * 0.5 + Vector2(f[k + 1], f[k + 2]) * s, 0.0, Vector2(f[k + 3], f[k + 4]) * s)
				draw_texture(tx, -tx.get_size() * 0.5)
			draw_set_transform(Vector2.ZERO)


func _skills_layer_draw(c: CanvasItem) -> void:
	if not hero_ui.visible or skill_ui.visible:
		return
	var s := size.y / VH
	for i in mini(4, skills.size()):
		var at := _to_screen(_skill_pos(i))
		for pair in [["main_ani", "slot"], ["skill_icon_ani", str(skills[i].icon)]]:
			var info: Dictionary = models.ani_movie_info(pair[0], pair[1])
			if info.is_empty():
				continue
			var tex: Array = info.textures
			var f: PackedFloat32Array = models.ani_movie_frame(pair[0], pair[1], 0)
			for j in f.size() / 7:
				var k := j * 7
				var tx: Texture2D = tex[int(f[k])]
				c.draw_set_transform(at + Vector2(f[k + 1], f[k + 2]) * s, 0.0, Vector2(f[k + 3], f[k + 4]) * s)
				c.draw_texture(tx, -tx.get_size() * 0.5)
	c.draw_set_transform(Vector2.ZERO)


var _skills_layer: Control


func _ready() -> void:
	_skills_layer = Control.new()
	_skills_layer.set_anchors_preset(Control.PRESET_FULL_RECT)
	_skills_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_skills_layer.draw.connect(func(): _skills_layer_draw(_skills_layer))
	add_child(_skills_layer)


func _process(_d: float) -> void:
	if visible and _skills_layer:
		# Слой скиллов — над окном героя, под окном скилла.
		move_child(_skills_layer, skill_ui.get_index())
		_skills_layer.queue_redraw()


func _gui_input(event: InputEvent) -> void:
	accept_event()
	if not (event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT):
		return
	var top: UiView = null
	for v in [skill_ui, item_ui, unit_ui, hero_ui]:
		if v.visible:
			top = v
			break
	if top == null:
		return
	if event.pressed:
		if top.press(event.position):
			return
		# Касание скилла в окне героя — PopupSkillInfo.
		if top == hero_ui:
			var half := 21.0 * size.y / VH
			for i in mini(4, skills.size()):
				var d: Vector2 = (event.position - _to_screen(_skill_pos(i))).abs()
				if d.x <= half and d.y <= half:
					show_skill(skills[i])
					return
	else:
		top.release(event.position)


func _unhandled_key_input(event: InputEvent) -> void:
	if visible and event.pressed and not event.echo and event.keycode in [KEY_ESCAPE, KEY_ENTER, KEY_KP_ENTER]:
		for v in [skill_ui, item_ui, unit_ui, hero_ui]:
			if v.visible:
				_on_button("close", v)
				break
		get_viewport().set_input_as_handled()
