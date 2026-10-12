extends Node3D
## 2D-графика боя по оригиналу: эффекты effect_list (GameEffect), эффекты баффов (Unit::AddBuff),
## снаряды-ролики (Weapon::Draw), шлейфы (AfterImageParticle) и лучи (BeamEffect).
## Правил игры здесь нет — только отрисовка того, что отдаёт PWGame.

const TILE := 32.0
const MovieView := preload("res://scripts/movie_view.gd")
## Высоты точек юнита, если в модели нет служебной точки (пиксели игры).
const POINT_HEIGHT := {"damage": 14.0, "attack": 18.0, "info": 34.0, "null": 0.0}

var game: PWGame
var models: PWModels
var camera: Camera3D
## Callable(unit_id) -> Node3D корень модели юнита или null.
var unit_root: Callable

var _effects: Array[Dictionary] = []  # {node, unit, target, pos, kind}
var _buff_fx := {}  # "id:name" -> эффект баффа
const CROSS_TRAIL_MS := 200.0  # effect_trail active_time
const CROSS_TRAIL_W := 0.5      # полуширина ленты, тайлов (свободный параметр)
var _bullets := {}  # id снаряда -> {view, last, trail: [{pos, t}], node}
var _beams := {}  # id луча -> {mesh, mat, scroll, start_fx, end_fx}
var _points := {}  # "id:имя" -> Node3D служебной точки модели
var _info_cache := {}  # имя эффекта -> словарь effect_list


## Проигрыватель movieplayer или null, если его нет.
func _movie(name: String) -> MovieView:
	var v := MovieView.new()
	if not v.init(models, name):
		v.free()
		return null
	return v


func setup(g: PWGame, m: PWModels, cam: Camera3D, root_of: Callable) -> void:
	game = g
	models = m
	camera = cam
	unit_root = root_of


func _to3d(x: float, y: float, z: float = 0.0) -> Vector3:
	return Vector3(x / TILE, z / TILE, y / TILE)


func _effect_info(name: String) -> Dictionary:
	if not _info_cache.has(name):
		_info_cache[name] = game.get_effect(name)
	return _info_cache[name]


## GameEffect::Update: точка привязки — damage / attack / info модели, null — позиция юнита.
func point_of(unit_id: int, target: String) -> Variant:
	var root: Node3D = unit_root.call(unit_id)
	if root == null or not is_instance_valid(root):
		return null
	if target == "null" or target == "":
		return root.global_position
	var key := "%d:%s" % [unit_id, target]
	var p: Node3D = _points.get(key)
	if p == null or not is_instance_valid(p):
		p = root.find_child(target, true, false) as Node3D
		if p:
			_points[key] = p
	if p:
		return p.global_position
	return root.global_position + Vector3(0, POINT_HEIGHT.get(target, 0.0) / TILE, 0)


## Эффект по имени из effect_list: на юните (unit >= 0) или в точке карты.
func spawn(name: String, unit_id: int, x: float, y: float, z: float = -1.0) -> void:
	var info := _effect_info(name)
	if info.is_empty():
		return
	var target: String = info.target
	var node: Node3D = null
	var kind: String = info.type
	match kind:
		"movie":
			var v := _movie(info.resource)
			if v == null:
				return  # effect_shield, effect_flame2 — нет и в оригинале
			node = v
		"model":
			if not models.has(info.resource):
				return
			node = models.instantiate(info.resource)
			node.scale = Vector3.ONE / TILE
			var ap := node.get_node_or_null("AnimationPlayer") as AnimationPlayer
			if ap and ap.has_animation("default"):
				ap.play("default")
		_:
			return  # trail / beam / after_image рисуются вместе со снарядами
	add_child(node)
	var pos := _to3d(x, y, z if z >= 0.0 else POINT_HEIGHT.get(target, 0.0))
	var e := {"node": node, "unit": unit_id, "target": target, "pos": pos, "kind": kind}
	_place(e)
	_effects.append(e)


func _place(e: Dictionary) -> bool:
	var node: Node3D = e.node
	if int(e.unit) >= 0:
		var p: Variant = point_of(int(e.unit), e.target)
		if p == null:
			return false
		e.pos = p
	node.global_position = e.pos
	return true


func on_event(e: Dictionary) -> void:
	match e.type:
		"hit":
			spawn(str(e.name), int(e.unit), e.x, e.y)
		"crit":
			spawn("critical", int(e.unit), e.x, e.y)
		"level_up":
			spawn("levelup", int(e.unit), e.x, e.y)
		"effect":
			spawn(str(e.name), int(e.unit), e.x, e.y)


func update(delta: float, units: Array, projectiles: Array, beams: Array) -> void:
	_update_effects(delta)
	_update_buff_effects(delta, units)
	_update_bullets(delta, projectiles)
	_update_beams(delta, beams)


func _update_effects(delta: float) -> void:
	var keep: Array[Dictionary] = []
	for e in _effects:
		var node: Node3D = e.node
		var alive := _place(e) or int(e.unit) < 0
		if e.kind == "movie":
			var v := node as MovieView
			v.advance(delta)
			# GameEffect::Update: неповторяемый — до последнего кадра; повторяемый живёт, пока жив юнит.
			alive = alive and not v.finished and not (v.repeat and int(e.unit) < 0 and v.tick >= v.length - 1)
			if alive:
				v.draw_frame(camera)
		else:
			var ap := node.get_node_or_null("AnimationPlayer") as AnimationPlayer
			alive = alive and ap != null and ap.is_playing()
		if alive:
			keep.append(e)
		else:
			node.queue_free()
	_effects = keep


func _update_buff_effects(delta: float, units: Array) -> void:
	var seen := {}
	for u in units:
		var names: PackedStringArray = u.get("effects", PackedStringArray())
		for n in names:
			var key := "%d:%s" % [u.id, n]
			seen[key] = true
			var e: Dictionary = _buff_fx.get(key, {})
			if e.is_empty():
				var info := _effect_info(n)
				if info.is_empty():
					continue
				var node: Node3D = null
				if info.type == "movie":
					node = _movie(info.resource)
				elif info.type == "model" and models.has(info.resource):
					node = models.instantiate(info.resource)
					node.scale = Vector3.ONE / TILE
					var ap := node.get_node_or_null("AnimationPlayer") as AnimationPlayer
					if ap and ap.has_animation("default"):
						ap.play("default")
				if node == null:
					_buff_fx[key] = {"node": null}
					continue
				add_child(node)
				e = {"node": node, "unit": int(u.id), "target": info.target, "pos": Vector3.ZERO, "kind": info.type}
				_buff_fx[key] = e
			if e.node == null:
				continue
			_place(e)
			if e.node is MovieView:
				var v: MovieView = e.node
				v.advance(delta)
				if v.finished:  # неповторяемый эффект баффа держит последний кадр
					v.finished = false
				v.draw_frame(camera)
	for key in _buff_fx.keys():
		if not seen.has(key):
			var node: Node3D = _buff_fx[key].node
			if node:
				node.queue_free()
			_buff_fx.erase(key)


## Снаряд: movieplayer по resource оружия (Weapon::InitWeapon), effect_bullet — эффект по имени
## (after_image: ролик со шлейфом копий, AfterImageParticle).
func _make_bullet(p: Dictionary) -> Dictionary:
	var res: String = p.resource
	var b := {"view": null, "trail": [], "create_time": 100.0, "active_time": 0.0, "copies": []}
	var player := res
	if p.type == "effect_bullet":
		var info := _effect_info(res)
		var node: Dictionary = models.effect_node(info.get("resource", ""))
		if node.get("type", "") == "after_image":
			player = node.resource
			b.create_time = float(node.create_time)
			b.active_time = float(node.active_time)
	var v := _movie(player)
	if v == null:
		v = _movie("bullet_seed")
	if v:
		v.oriented = true
		add_child(v)
		b.view = v
	# AfterImageParticle::Draw: копий active_time / create_time, старые прозрачнее.
	if b.active_time > 0.0 and v:
		for i in int(b.active_time / b.create_time):
			var c := _movie(player)
			c.oriented = true
			add_child(c)
			b.copies.append(c)
	return b


func _update_bullets(delta: float, projectiles: Array) -> void:
	var seen := {}
	for p in projectiles:
		seen[p.id] = true
		var b: Dictionary = _bullets.get(p.id, {})
		if b.is_empty():
			b = _make_bullet(p)
			_bullets[p.id] = b
		var pos := _to3d(p.x, p.y, p.z)
		var v: MovieView = b.view
		if v == null:
			continue
		var last: Variant = b.get("last")
		if last != null and (pos - last).length() > 1e-4:
			var d: Vector3 = pos - last
			v.heading = atan2(d.z, d.x)
		b.last = pos
		v.position = pos
		v.advance(delta)
		v.draw_frame(camera)
		if b.copies.size() > 0:
			_draw_after_images(b, pos, v, delta)
		if bool(p.get("trail", false)):
			_draw_cross_trail(b, pos, delta)
	for id in _bullets.keys():
		if not seen.has(id):
			var b: Dictionary = _bullets[id]
			if b.view:
				b.view.queue_free()
			if b.get("ribbon") != null:
				b.ribbon.queue_free()
			for c in b.copies:
				c.queue_free()
			_bullets.erase(id)


func _draw_after_images(b: Dictionary, pos: Vector3, head: MovieView, delta: float) -> void:
	var trail: Array = b.trail
	for t in trail:
		t.age += delta * 1000.0
	trail.push_front({"pos": pos, "age": 0.0})
	while trail.size() > 1 and float(trail.back().age) > b.active_time:
		trail.pop_back()
	var n: int = b.copies.size()
	for i in n:
		var c: MovieView = b.copies[i]
		var age: float = float(i + 1) * float(b.create_time)
		var p: Variant = _trail_at(trail, age)
		c.visible = p != null
		if p == null:
			continue
		c.position = p
		c.heading = head.heading
		c.tick = head.tick
		c.alpha = 1.0 - float(i + 1) / float(n + 1)
		c.draw_frame(camera)


## cross_trail (effect_trail, weapon trail="true"): лента за снарядом из двух пересекающихся полос, active_time 200 мс.
func _draw_cross_trail(b: Dictionary, pos: Vector3, delta: float) -> void:
	if b.get("ribbon") == null:
		var mi := MeshInstance3D.new()
		mi.mesh = ImmediateMesh.new()
		var mat := StandardMaterial3D.new()
		mat.albedo_texture = models.texture("Image/Effect/trail.png")
		mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
		mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
		mat.cull_mode = BaseMaterial3D.CULL_DISABLED
		mat.vertex_color_use_as_albedo = true
		mi.material_override = mat
		mi.top_level = true
		add_child(mi)
		b["ribbon"] = mi
		b["rib"] = []
	var rib: Array = b.rib
	for t in rib:
		t.age += delta * 1000.0
	rib.push_front({"pos": pos, "age": 0.0})
	while rib.size() > 2 and float(rib.back().age) > CROSS_TRAIL_MS:
		rib.pop_back()
	var im: ImmediateMesh = (b.ribbon as MeshInstance3D).mesh
	im.clear_surfaces()
	if rib.size() < 2:
		return
	var head: Vector3 = rib[0].pos
	var dir: Vector3 = head - (rib.back().pos as Vector3)
	if dir.length() < 1e-4:
		return
	dir = dir.normalized()
	var side := dir.cross(Vector3.UP)
	if side.length() < 1e-3:
		side = Vector3.RIGHT
	side = side.normalized()
	var up := dir.cross(side).normalized()
	for axis in [side, up]:
		im.surface_begin(Mesh.PRIMITIVE_TRIANGLE_STRIP)
		for i in rib.size():
			var k := 1.0 - float(rib[i].age) / CROSS_TRAIL_MS
			var w: float = CROSS_TRAIL_W * clampf(k, 0.0, 1.0)
			var c := Color(1, 1, 1, clampf(k, 0.0, 1.0))
			var q: Vector3 = rib[i].pos
			var v := float(i) / float(rib.size() - 1)
			im.surface_set_color(c)
			im.surface_set_uv(Vector2(0, v))
			im.surface_add_vertex(q - axis * w)
			im.surface_set_color(c)
			im.surface_set_uv(Vector2(1, v))
			im.surface_add_vertex(q + axis * w)
		im.surface_end()


func _trail_at(trail: Array, age: float) -> Variant:
	for i in range(1, trail.size()):
		var a: Dictionary = trail[i - 1]
		var b: Dictionary = trail[i]
		if float(b.age) >= age:
			var span := maxf(1e-3, float(b.age) - float(a.age))
			return (a.pos as Vector3).lerp(b.pos, (age - float(a.age)) / span)
	return null


## BeamEffect: полоса шириной 2·radius, текстура повторяется через 2·radius·(h/w) px и бежит
## со скоростью speed·0.001 повтора за мс. Луч держит эффекты начала и конца (Weapon::SetStatus case 3).
func _make_beam(b: Dictionary) -> Dictionary:
	var info := _effect_info(str(b.resource))
	var node: Dictionary = models.effect_node(info.get("resource", "effect_beam"))
	var tex: Texture2D = node.get("texture")
	var mat := ShaderMaterial.new()
	mat.shader = preload("res://scripts/beam.gdshader")
	mat.set_shader_parameter("tex", tex)
	var mesh := MeshInstance3D.new()
	mesh.mesh = QuadMesh.new()
	mesh.material_override = mat
	add_child(mesh)
	var r := float(node.get("radius", 12.0))
	var aspect := 4.0
	if tex:
		aspect = float(int(tex.get_height()) / maxi(1, int(tex.get_width())))  # целочисленно, как в SetTexture
	var out := {"mesh": mesh, "mat": mat, "scroll": 0.0, "radius": r, "tile": 2.0 * r * aspect,
		"speed": float(node.get("speed", 10.0)), "fx": []}
	for pair in [[b.start_effect, b.owner], [b.end_effect, b.target]]:
		if str(pair[0]) == "":
			continue
		var fi := _effect_info(str(pair[0]))
		var v := _movie(fi.get("resource", "")) if not fi.is_empty() else null
		if v:
			add_child(v)
			out.fx.append({"node": v, "unit": int(pair[1]), "target": fi.target, "pos": Vector3.ZERO, "kind": "movie"})
	return out


func _update_beams(delta: float, beams: Array) -> void:
	var seen := {}
	for b in beams:
		seen[b.id] = true
		var e: Dictionary = _beams.get(b.id, {})
		if e.is_empty():
			e = _make_beam(b)
			_beams[b.id] = e
		var a: Variant = point_of(int(b.owner), "attack")
		var c: Variant = point_of(int(b.target), "damage")
		if a == null:
			a = _to3d(b.from.x, b.from.y, POINT_HEIGHT.attack)
		if c == null:
			c = _to3d(b.to.x, b.to.y, POINT_HEIGHT.damage)
		var len := (a as Vector3).distance_to(c)
		var mesh: MeshInstance3D = e.mesh
		mesh.visible = len > 0.01
		if mesh.visible:
			# Полоса вдоль луча, развёрнутая к камере (свободный параметр: в оригинале плоскость
			# задаётся поворотом от постоянного вектора, его координаты потеряны в декомпиляте).
			var dir: Vector3 = ((c as Vector3) - a) / len
			var to_cam: Vector3 = (camera.global_position - (a as Vector3).lerp(c, 0.5)).normalized()
			var side := dir.cross(to_cam).normalized()
			var normal := side.cross(dir)
			var w: float = e.radius * 2.0 / TILE
			mesh.global_transform = Transform3D(Basis(side * w, dir * len, normal), (a as Vector3).lerp(c, 0.5))
			e.scroll = fmod(e.scroll + e.speed * 0.001 * delta * 1000.0, 1.0)
			var mat: ShaderMaterial = e.mat
			mat.set_shader_parameter("repeat", len * TILE / e.tile)
			mat.set_shader_parameter("scroll", e.scroll)
		for f in e.fx:
			_place(f)
			var v: MovieView = f.node
			v.advance(delta)
			v.draw_frame(camera)
	for id in _beams.keys():
		if not seen.has(id):
			_beams[id].mesh.queue_free()
			for f in _beams[id].fx:
				f.node.queue_free()
			_beams.erase(id)
