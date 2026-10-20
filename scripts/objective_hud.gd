extends RefCounted
## Цель миссии в бою (свободный параметр порта): заголовок и полоса прогресса сверху, кольца точек захвата,
## флаг и метка каравана на земле. Рисуется на host.bars; для миникарты — markers().

var host: Node3D
var _o := {}
var _t := 0.0
var _start := Vector2(-1, -1)  # где караван начал путь (для полосы прогресса)


func setup(battle: Node3D) -> void:
	host = battle


func update(delta: float) -> void:
	_t += delta
	_o = host.game.get_objective()


func active() -> bool:
	return not _o.is_empty() and _o.type != "destroy"


func _fmt(sec: float) -> String:
	var s := int(maxf(sec, 0.0))
	return "%d:%02d" % [s / 60, s % 60]


func title_and_fraction() -> Array:
	match _o.type:
		"survive":
			return ["DEFEND THE BASE  %s" % _fmt(float(_o.time) - float(_o.progress)), float(_o.progress) / maxf(1.0, float(_o.time))]
		"capture":
			var mine := 0
			for p in _o.points:
				mine += int(p.owner == 0)
			return ["CAPTURE  %d/%d points held   %s" % [mine, _o.points.size(), _fmt(float(_o.time) - float(_o.progress))],
					float(_o.progress) / maxf(1.0, float(_o.time))]
		"boss":
			return ["HUNT THE BOSS  %d/%d" % [int(_o.boss_kills), int(_o.count)], float(_o.boss_kills) / maxf(1.0, float(_o.count))]
		"escort":
			var c := _caravan()
			var frac := 0.0
			if not c.is_empty():
				if _start.x < 0:
					_start = Vector2(c.x, c.y)
				var d0: float = maxf(1.0, _start.distance_to(Vector2(_o.dest_x, _o.dest_y)))
				frac = clampf(1.0 - Vector2(c.x, c.y).distance_to(Vector2(_o.dest_x, _o.dest_y)) / d0, 0.0, 1.0)
			return ["ESCORT THE CARAVAN  HP %d%%" % [int(100.0 * float(c.hp) / maxf(1.0, float(c.max_hp)))] if not c.is_empty() else "ESCORT THE CARAVAN", frac]
	return ["", 0.0]


func _caravan() -> Dictionary:
	for u in host.game.get_units():
		if u.id == _o.caravan:
			return u
	return {}


func _ground(x: float, y: float) -> Vector2:
	return host.camera.unproject_position(host._to3d(x, y, 0))


func draw(canvas: Control, ui_scale: float) -> void:
	if not active():
		return
	var font := ThemeDB.fallback_font
	var tf := title_and_fraction()
	var fs := int(13.0 * ui_scale)
	var w := 240.0 * ui_scale
	var x := (canvas.size.x - w) * 0.5
	var y := 6.0 * ui_scale
	canvas.draw_rect(Rect2(x - 4, y - 2, w + 8, fs + 12.0 * ui_scale), Color(0.1, 0.07, 0.02, 0.8))
	canvas.draw_string(font, Vector2(x, y + fs), String(tf[0]), HORIZONTAL_ALIGNMENT_CENTER, w, fs, Color(1, 0.95, 0.7))
	var bar := Rect2(x, y + fs + 3.0 * ui_scale, w, 4.0 * ui_scale)
	canvas.draw_rect(bar, Color(0, 0, 0, 0.6))
	canvas.draw_rect(Rect2(bar.position, Vector2(bar.size.x * clampf(float(tf[1]), 0.0, 1.0), bar.size.y)), Color(0.55, 0.9, 0.35))
	# Кольца точек захвата: серое — ничья, зелёное — наша, красное — звери.
	for p in _o.points:
		var c: Vector2 = _ground(p.x, p.y)
		var edge: Vector2 = _ground(p.x + p.r, p.y)
		var r := maxf(12.0, absf(edge.x - c.x))
		var col := Color(0.8, 0.8, 0.8)
		if p.owner == 0:
			col = Color(0.4, 1.0, 0.4)
		elif p.owner == 1:
			col = Color(1.0, 0.35, 0.3)
		canvas.draw_arc(c, r, 0, TAU, 36, col, 2.5)
		canvas.draw_circle(c, 4.0, col)
	if _o.type == "escort":
		var f: Vector2 = _ground(_o.dest_x, _o.dest_y)
		var flick := 0.5 + 0.5 * sin(_t * 4.0)
		canvas.draw_line(f, f + Vector2(0, -34), Color(1, 0.85, 0.2), 2.0)
		canvas.draw_colored_polygon(PackedVector2Array([f + Vector2(0, -34), f + Vector2(18, -28 - 3 * flick), f + Vector2(0, -21)]), Color(1, 0.85, 0.2))
		var c := _caravan()
		if not c.is_empty():
			var p: Vector2 = host.camera.unproject_position(host._to3d(c.x, c.y, 60))
			canvas.draw_colored_polygon(PackedVector2Array([p + Vector2(-7, -10), p + Vector2(7, -10), p]), Color(1, 0.85, 0.2))


## Метки для миникарты: [{x, y, color, ring}] — точки захвата, флаг, караван.
func markers() -> Array:
	var out := []
	if not active():
		return out
	for p in _o.points:
		var col := Color(0.8, 0.8, 0.8)
		if p.owner == 0:
			col = Color(0.4, 1.0, 0.4)
		elif p.owner == 1:
			col = Color(1.0, 0.35, 0.3)
		out.append({"x": p.x, "y": p.y, "color": col, "ring": float(p.r)})
	if _o.type == "escort":
		out.append({"x": _o.dest_x, "y": _o.dest_y, "color": Color(1, 0.85, 0.2), "ring": 40.0})
		var c := _caravan()
		if not c.is_empty():
			out.append({"x": c.x, "y": c.y, "color": Color(1, 0.85, 0.2), "ring": 0.0})
	return out
