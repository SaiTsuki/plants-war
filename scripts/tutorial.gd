extends Node
## Обучение: шесть коротких стадий tutorial_001..006 с подсказками TutorialManager::InitTutorial(N): затемнение,
## картинка Image/Tutorial/imgN.wa2, текст tutorial_N, CLOSE (tutorial_ui); указатель-«палец» finger_ui на кнопке.
## Привязка подсказок к стадиям и условия шагов — свободный параметр порта: переключатели PlayScene::UpdateTutorial_1..5
## Ghidra не разобрал. Что подсказка N говорит, видно по строке tutorial_N; номера в оригинале те же.

const UiView := preload("res://scripts/ui_view.gd")
const LAST := 6
## Шаги: [подсказка, кнопка-указатель, условие продолжения]. Условия — в _cond().
const STEPS := {
	1: [[1, "", ""], [2, "", ""], [3, "player", ""], [7, "", "move"], [8, "", "kill"], [6, "", "wait:6"]],
	2: [[4, "", "move"], [5, "hold", "hold"], [16, "", "zoom"], [18, "", "wait:15"]],
	3: [[19, "", "level"], [9, "skill", "learn"], [10, "", "cast"], [11, "", "wait:5"]],
	4: [[12, "item", "inv"], [13, "", "use"], [14, "", "dead"], [15, "", "lowhp"]],
	5: [[20, "", "boss"], [2, "", "wait:20"]],
	6: [[17, "", ""], [4, "", "wait:10"]],
}

var battle  # battle.gd: hud, ui_top/ui_bottom, game, models, paused
var game: PWGame
var models: PWModels
var n := 1
var _steps: Array = []
var _i := -1            # текущий шаг
var _cond_name := ""    # условие, которого ждём после подсказки
var _base := {}         # исходные значения для условия
var _wait_left := 0.0
var _layer: Control     # затемнение и окно подсказки
var _tip: UiView
var _finger: UiView
var _pause_mine := false
var _delay := 1.0       # пауза до первой подсказки, с
var _loaded := {}
var _auto_t := 0.0


func setup(b, stage_n: int) -> void:
	battle = b
	game = b.game
	models = b.models
	n = stage_n
	_steps = STEPS.get(n, [])
	_layer = Control.new()
	_layer.set_anchors_preset(Control.PRESET_FULL_RECT)
	_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_layer.draw.connect(_draw_dim)
	_layer.gui_input.connect(_on_input)
	battle.hud.add_child(_layer)
	_tip = UiView.new()
	if not _tip.setup(models, "tutorial_ui"):
		push_error("нет раскладки tutorial_ui")
	_tip.zoom = battle.HUD_ZOOM
	_tip.visible = false
	_tip.pressed.connect(func(_n: String): _close_tip())
	_layer.add_child(_tip)
	_finger = UiView.new()
	_finger.setup(models, "finger_ui")
	_finger.visible = false
	_layer.add_child(_finger)


func _draw_dim() -> void:
	if _tip.visible:
		_layer.draw_rect(Rect2(Vector2.ZERO, _layer.size), Color(0, 0, 0, 0.55))


func update(delta: float) -> void:
	if _tip.visible and game.get_autoplay():  # прогон ботом (--auto=1): подсказки закрываются сами
		_auto_t += delta
		if _auto_t > 0.3:
			_auto_t = 0.0
			_close_tip()
		return
	if _tip.visible or battle.result_shown:
		return
	if _delay > 0.0:
		_delay -= delta
		return
	if _cond_name != "":
		if _cond_name.begins_with("wait:"):
			_wait_left -= delta
			if _wait_left > 0.0:
				return
		elif not _cond(_cond_name):
			return
		_cond_name = ""
		_finger.visible = false
	_next()


func _next() -> void:
	_i += 1
	if _i >= _steps.size():
		set_process(false)
		return
	var st: Array = _steps[_i]
	_show_tip(int(st[0]), str(st[1]))
	_cond_name = str(st[2])
	_base = _snapshot()
	if _cond_name.begins_with("wait:"):
		_wait_left = float(_cond_name.get_slice(":", 1))


func _show_tip(num: int, point: String) -> void:
	var key := "tut_img%d" % num
	if not _loaded.has(key):
		models.add_ani(key, "Image/Tutorial/img%d.wa2" % num)
		_loaded[key] = true
	_tip.set_icon("img", key, "#0")
	_tip.set_text("txt", game.text("tutorial_%d" % num))
	_tip.set_text("close_txt", "CLOSE")
	_tip.visible = true
	_finger.visible = false
	_finger.set_meta("point", point)
	if not battle.menu_pause and not battle.paused:
		battle.paused = true
		_pause_mine = true
	_layer.mouse_filter = Control.MOUSE_FILTER_STOP
	_layer.queue_redraw()


func _close_tip() -> void:
	Session.play_sound(self, "interface_button")
	_tip.visible = false
	_layer.mouse_filter = Control.MOUSE_FILTER_IGNORE
	if _pause_mine:
		battle.paused = false
		_pause_mine = false
	_layer.queue_redraw()
	# Указатель — на кнопке, которой касаются по подсказке.
	var point := str(_finger.get_meta("point", ""))
	if point != "":
		_point_at(point)


func _point_at(button: String) -> void:
	for ui: UiView in [battle.ui_bottom, battle.ui_top]:
		if ui and ui.by_name.has(button):
			var at: Vector2 = ui.to_screen(ui.by_name[button].pos)
			_finger.offset = (at - _layer.size * 0.5) / _finger.ui_scale()
			_finger.visible = true
			return


func _on_input(event: InputEvent) -> void:
	if not (event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT):
		return
	if event.pressed:
		_tip.press(event.position)
	else:
		_tip.release(event.position)


func _unhandled_input(event: InputEvent) -> void:
	if _tip.visible and event is InputEventKey and event.pressed and not event.echo \
			and event.keycode in [KEY_ENTER, KEY_KP_ENTER, KEY_SPACE, KEY_ESCAPE]:
		_close_tip()
		get_viewport().set_input_as_handled()


# --- условия шагов ---

func _hero() -> Dictionary:
	return battle._hero()


func _snapshot() -> Dictionary:
	var h := _hero()
	var items := 0
	for o in game.get_progress().get("items", []):
		items += int(o.count)
	var levels := 0
	for k in game.get_skills():
		levels += int(k.level)
	return {"pos": Vector2(h.get("x", 0.0), h.get("y", 0.0)), "kills": int(game.get_status().kills),
		"level": int(h.get("level", 1)), "items": items, "skills": levels, "zoom": battle.zoom}


func _cond(name: String) -> bool:
	var h := _hero()
	if h.is_empty():
		return false
	match name:
		"move":
			return Vector2(h.x, h.y).distance_to(_base.pos) > 96.0
		"kill":
			return int(game.get_status().kills) > int(_base.kills)
		"level":
			return int(h.level) > int(_base.level)
		"learn":
			var levels := 0
			for k in game.get_skills():
				levels += int(k.level)
			return levels > int(_base.skills)
		"cast":
			for k in game.get_skills():
				if bool(k.active) and float(k.cd) > 0.0:
					return true
			return false
		"inv":
			return battle.inventory.visible
		"use":
			var items := 0
			for o in game.get_progress().get("items", []):
				items += int(o.count)
			return items < int(_base.items)
		"hold":
			return battle.hold_on
		"zoom":
			return not is_equal_approx(battle.zoom, float(_base.zoom))
		"dead":
			return float(game.get_status().get("hero_respawn", 0.0)) > 0.0
		"lowhp":
			return int(h.hp) < int(h.max_hp) * 0.5
		"boss":
			for u in game.get_units():
				if u.kind == "boss":
					return true
			return false
	return true
