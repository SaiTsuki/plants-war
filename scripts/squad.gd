extends RefCounted
## RTS-управление растениями (свободный параметр порта: в оригинале они автономны).
## Выделение (клик, рамка, двойной клик, Shift), приказы и группы. Без выделения приказы идут герою, как раньше.
## Ядро: World::order_units; приказ Cmd — те же числа, что enum class Cmd в world.hpp.

enum Cmd { AUTO, MOVE, ATTACK_MOVE, STAND, HOLD, FOCUS }

const DRAG_MIN := 6.0      # px: меньше — это клик
const DOUBLE_CLICK := 0.35  # с
const PLAYER_SIDE := 0

var host: Node3D  # battle.gd: camera, game, _to3d, _ground_point, _hero, _spawn_marker
var selected := {}  # id -> true
var groups := {}    # номер -> Array[id]
var mode := ""      # "attack" — следующий клик: атака-движение; "rally" — точка сбора
var rally := Vector2(-1, -1)
var _from := Vector2(-1, -1)
var _dragging := false
var _last_click_id := -1
var _last_click_t := -10.0


func setup(battle: Node3D) -> void:
	host = battle


func _own() -> Array:
	var out := []
	for u in host.game.get_units():
		if u.side == PLAYER_SIDE and (u.kind == "npc" or u.kind == "hero") and not u.caravan and u.state != "end" and u.state != "dead":
			out.append(u)
	return out


func _screen(u: Dictionary) -> Vector2:
	return host.camera.unproject_position(host._to3d(u.x, u.y, 10))


func _behind(u: Dictionary) -> bool:
	return host.camera.is_position_behind(host._to3d(u.x, u.y, 10))


func prune() -> void:
	var alive := {}
	for u in _own():
		alive[u.id] = true
	for id in selected.keys():
		if not alive.has(id):
			selected.erase(id)


func count() -> int:
	return selected.size()


# --- Мышь ---

func press(pos: Vector2) -> void:
	for b in _buttons():
		if b.rect.has_point(pos):
			_click_button(b.id)
			_from = Vector2(-1, -1)
			return
	_from = pos
	_dragging = false


func release(pos: Vector2, shift: bool) -> void:
	if _from.x < 0:
		return
	var moved := pos.distance_to(_from)
	var from := _from
	_from = Vector2(-1, -1)
	_dragging = false
	if mode != "":  # клик режима: куда
		_apply_mode(host._ground_point(pos))
		return
	if moved >= DRAG_MIN:
		_box_select(Rect2(from, pos - from).abs(), shift)
	else:
		_click_select(pos, shift)


func cancel_drag() -> void:
	_from = Vector2(-1, -1)
	_dragging = false


func _click_select(pos: Vector2, shift: bool) -> void:
	var best := -1
	var best_d := 40.0
	var best_name := ""
	for u in _own():
		if _behind(u):
			continue
		var d := _screen(u).distance_to(pos)
		if d < best_d:
			best_d = d
			best = u.id
			best_name = u.name
	var now := Time.get_ticks_msec() / 1000.0
	if best < 0:
		if not shift:
			selected.clear()
		return
	if best == _last_click_id and now - _last_click_t < DOUBLE_CLICK:  # двойной клик: все такие же в кадре
		var vp := host.get_viewport().get_visible_rect()
		for u in _own():
			if u.name == best_name and not _behind(u) and vp.has_point(_screen(u)):
				selected[u.id] = true
	else:
		if not shift:
			selected.clear()
		if shift and selected.has(best):
			selected.erase(best)
		else:
			selected[best] = true
	_last_click_id = best
	_last_click_t = now


func _box_select(rect: Rect2, shift: bool) -> void:
	if not shift:
		selected.clear()
	var npcs := []
	for u in _own():
		if not _behind(u) and rect.has_point(_screen(u)):
			npcs.append(u)
	# Рамка берёт войска; герой — только если в рамке никого больше нет.
	for u in npcs:
		if u.kind != "hero" or npcs.size() == 1:
			selected[u.id] = true


# --- Приказы ---

## Кому отдавать: выделенным, а без выделения — герою (прежнее управление).
func _targets() -> Array:
	prune()
	if not selected.is_empty():
		return selected.keys()
	var h: Dictionary = host._hero()
	return [h.id] if not h.is_empty() else []


func _split(ids: Array) -> Dictionary:
	var hero_id := int(host.game.get_status().hero)
	var npcs := PackedInt32Array()
	var hero := false
	for id in ids:
		if int(id) == hero_id:
			hero = true
		else:
			npcs.append(int(id))
	return {"npcs": npcs, "hero": hero}


func command_ground(p: Vector2, cmd: int) -> void:
	if p.x < 0:
		return
	var s := _split(_targets())
	if s.npcs.size() > 0:
		host.game.order_units(s.npcs, cmd, p, -1)
	if s.hero:
		if cmd == Cmd.HOLD or cmd == Cmd.STAND:
			host.game.order_hold()
		elif cmd != Cmd.AUTO:
			host.game.order_move(p)
	host._spawn_marker(p)


func command_enemy(target: int) -> void:
	var s := _split(_targets())
	if s.npcs.size() > 0:
		host.game.order_units(s.npcs, Cmd.FOCUS, Vector2.ZERO, target)
	if s.hero:
		host.game.order_attack(target)


## Приказ без точки: держать, стоять, вернуть автономию (только выделенным войскам).
func command_stance(cmd: int) -> void:
	prune()
	var s := _split(selected.keys())
	if s.npcs.size() > 0:
		var pos := Vector2.ZERO
		for u in _own():
			if u.id == s.npcs[0]:
				pos = Vector2(u.x, u.y)
		host.game.order_units(s.npcs, cmd, pos, -1)
	if s.hero and (cmd == Cmd.HOLD or cmd == Cmd.STAND):
		host.game.order_hold()


func set_mode(m: String) -> void:
	mode = "" if mode == m else m


## Клик режима по точке (миникарта вызывает напрямую).
func apply_point(p: Vector2) -> void:
	_apply_mode(p)


func _apply_mode(p: Vector2) -> void:
	var m := mode
	mode = ""
	if p.x < 0:
		return
	if m == "attack":
		command_ground(p, Cmd.ATTACK_MOVE)
	elif m == "defend":
		command_ground(p, Cmd.MOVE)
	elif m == "rally":
		rally = p
		host.game.set_rally(p)
		host._spawn_marker(p)


func clear_rally() -> void:
	rally = Vector2(-1, -1)
	host.game.clear_rally()


# --- Кнопки (те же приказы, что и горячие клавиши) ---

const BTN_LABELS := [
	["defend", "Defend point"], ["stand", "Defend here"], ["base", "Attack base"],
	["attack", "Attack-move"], ["hold", "Hold fire"], ["rally", "Rally point"],
]
var _ui_scale := 1.0
var _canvas_h := 0.0


func _buttons() -> Array:
	var out := []
	if host == null or _canvas_h <= 0:
		return out
	var s := _ui_scale
	var w := 112.0 * s
	var h := 22.0 * s
	var y0 := _canvas_h - 24.0 * s - BTN_LABELS.size() * (h + 3.0 * s)
	for i in BTN_LABELS.size():
		out.append({"id": BTN_LABELS[i][0], "label": BTN_LABELS[i][1], "rect": Rect2(8.0, y0 + i * (h + 3.0 * s), w, h)})
	return out


func _click_button(id: String) -> void:
	match id:
		"defend", "attack", "rally":
			set_mode(id)
		"stand":
			command_stance(Cmd.STAND)
		"base":
			command_stance(Cmd.AUTO)
		"hold":
			command_stance(Cmd.HOLD)


# --- Группы ---

func save_group(n: int) -> void:
	prune()
	groups[n] = selected.keys()


func recall_group(n: int) -> void:
	if not groups.has(n):
		return
	var alive := {}
	for u in _own():
		alive[u.id] = true
	selected.clear()
	var cx := 0.0
	var cy := 0.0
	var k := 0
	for id in groups[n]:
		if alive.has(id):
			selected[id] = true
	for u in _own():
		if selected.has(u.id):
			cx += u.x
			cy += u.y
			k += 1
	if k > 0 and _last_group == n and Time.get_ticks_msec() / 1000.0 - _last_group_t < DOUBLE_CLICK:
		host.cam_focus = Vector2(cx / k, cy / k)  # повторное нажатие — камера на группу
		host.follow_hero = false
	_last_group = n
	_last_group_t = Time.get_ticks_msec() / 1000.0


var _last_group := -1
var _last_group_t := -10.0


# --- Отрисовка (поверх HUD, canvas = host.bars) ---

func draw(canvas: Control, ui_scale: float) -> void:
	prune()
	_ui_scale = ui_scale
	_canvas_h = canvas.size.y
	var font := ThemeDB.fallback_font
	for b in _buttons():
		var on: bool = mode == b.id
		var usable: bool = not selected.is_empty() or b.id in ["defend", "attack", "rally"]
		canvas.draw_rect(b.rect, Color(0.95, 0.75, 0.2, 0.85) if on else Color(0.05, 0.1, 0.05, 0.7 if usable else 0.4))
		canvas.draw_rect(b.rect, Color(1, 1, 1, 0.5 if usable else 0.2), false, 1.0)
		canvas.draw_string(font, b.rect.position + Vector2(8.0, b.rect.size.y * 0.72), b.label, HORIZONTAL_ALIGNMENT_LEFT,
				b.rect.size.x - 12.0, int(12.0 * ui_scale), Color(1, 1, 1, 1.0 if usable else 0.5))
	for u in _own():
		if not selected.has(u.id) or _behind(u):
			continue
		var c := _screen(u)
		var edge: Vector2 = host.camera.unproject_position(host._to3d(u.x + float(u.size) * 0.5, u.y, 0))
		var foot: Vector2 = host.camera.unproject_position(host._to3d(u.x, u.y, 0))
		var rx := maxf(10.0, absf(edge.x - foot.x) * 1.15)
		var col := Color(1, 0.95, 0.3) if u.kind == "hero" else Color(0.4, 1.0, 0.45)
		canvas.draw_arc(foot, rx, 0, TAU, 28, col, 2.0)
		if int(u.cmd) == Cmd.HOLD:
			canvas.draw_string(font, c + Vector2(-4, -28), "H", HORIZONTAL_ALIGNMENT_LEFT, -1, 12, col)
		elif int(u.cmd) != Cmd.AUTO:
			canvas.draw_circle(c + Vector2(0, -26), 2.5, col)
	if _from.x >= 0:
		var mouse: Vector2 = host.get_viewport().get_mouse_position()
		if mouse.distance_to(_from) >= DRAG_MIN:
			_dragging = true
			var r := Rect2(_from, mouse - _from).abs()
			canvas.draw_rect(r, Color(0.4, 1, 0.45, 0.12))
			canvas.draw_rect(r, Color(0.4, 1, 0.45, 0.9), false, 1.5)
	if rally.x >= 0:
		var rp: Vector2 = host.camera.unproject_position(host._to3d(rally.x, rally.y, 0))
		canvas.draw_arc(rp, 10.0, 0, TAU, 20, Color(1, 0.8, 0.2), 2.0)
		canvas.draw_line(rp, rp + Vector2(0, -22), Color(1, 0.8, 0.2), 2.0)
	var hint := "Squad %d   (RMB: defend point)" % selected.size()
	if mode == "defend":
		hint = "DEFEND POINT: click where the squad should stand (Esc cancels)"
	elif mode == "attack":
		hint = "ATTACK-MOVE: click the target point (Esc cancels)"
	elif mode == "rally":
		hint = "RALLY POINT: click the point (Esc cancels, Shift+B clears)"
	# Выбор цели: мигающий прицел у курсора и надпись сверху.
	var aiming: bool = mode != "" or (host.bar != null and host.bar.aiming >= 0)
	Input.set_default_cursor_shape(Input.CURSOR_CROSS if aiming else Input.CURSOR_ARROW)
	if aiming:
		var pulse := 0.5 + 0.5 * sin(Time.get_ticks_msec() / 1000.0 * TAU * 2.0)
		var mp: Vector2 = host.get_viewport().get_mouse_position()
		var col2 := Color(1, 0.85, 0.2, 0.35 + 0.65 * pulse)
		var r := (11.0 + 5.0 * pulse) * ui_scale
		canvas.draw_arc(mp, r, 0, TAU, 28, col2, 2.0)
		for d in [Vector2(1, 0), Vector2(-1, 0), Vector2(0, 1), Vector2(0, -1)]:
			canvas.draw_line(mp + d * r * 0.5, mp + d * r * 1.5, col2, 2.0)
		var title := "SELECT TARGET"
		if mode == "defend":
			title = "SELECT DEFENSE POINT"
		elif mode == "attack":
			title = "SELECT ATTACK POINT"
		elif mode == "rally":
			title = "SELECT RALLY POINT"
		var fs := int(20.0 * ui_scale)
		var w := font.get_string_size(title, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x
		var bx := Rect2((canvas.size.x - w) * 0.5 - 14.0, 8.0 * ui_scale, w + 28.0, fs + 12.0)
		canvas.draw_rect(bx, Color(0, 0, 0, 0.6))
		canvas.draw_string(font, bx.position + Vector2(14.0, fs + 1.0), title, HORIZONTAL_ALIGNMENT_LEFT, -1, fs,
				Color(1, 0.85, 0.2, 0.55 + 0.45 * pulse))
	var s := 11.0 * ui_scale
	canvas.draw_string(font, Vector2(8, canvas.size.y - 8), hint, HORIZONTAL_ALIGNMENT_LEFT, -1, int(s), Color(1, 1, 1, 0.85))
