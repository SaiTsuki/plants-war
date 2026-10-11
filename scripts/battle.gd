extends Node3D
## Бой на стадии: отрисовка состояния PWGame (C++), камера, ввод, HUD.
## 1 тайл = 1 единица Godot; игровые пиксели переводятся делением на TILE.

const TILE := 32.0
const DATA_DIR := "res://data"
## PlayScene::SetCamera: глаз в (0, 70, 80)/zoom от точки взгляда, zoom по умолчанию 0.22.
const CAM_BACK := 70.0
const CAM_UP := 80.0

@export var stage := "stage_001"
@export var hero_unit_id := 1
@export var difficulty := 0

var game := PWGame.new()
var models := PWModels.new()
var views := {}  # id -> {root, parts: [Node3D], players: [AnimationPlayer], anim, kind}
var bullets := {}  # id -> Sprite3D
var beams := {}  # id -> MeshInstance3D (временно цилиндр; спрайт луча из .wa2 — M2)
var zoom := 0.22
var cam_focus := Vector2.ZERO
var follow_hero := true
var sounds := {}
var result_shown := false
var shot_path := ""  # --shot=путь.png --shot-at=сек: снимок экрана и выход (для проверок)
var shot_at := 0.0
var elapsed := 0.0

@onready var camera: Camera3D = $Camera3D
@onready var hud: Control = $HUD
@onready var bars: Control = $HUD/Bars
@onready var info: Label = $HUD/Info
@onready var banner: Label = $HUD/Banner
@onready var music: AudioStreamPlayer = $Music
var quitting := false


func _ready() -> void:
	var dir := ProjectSettings.globalize_path(DATA_DIR)
	if not DirAccess.dir_exists_absolute(dir):
		_fatal("Нет ресурсов игры. Запусти: python3 tools/import_apk.py <путь к APK>")
		return
	if not game.load(dir) or not models.load(dir):
		_fatal("Не загрузились данные: " + game.error())
		return
	var args := _cmdline()
	stage = args.get("stage", stage)
	hero_unit_id = int(args.get("hero", hero_unit_id))
	difficulty = int(args.get("difficulty", difficulty))
	shot_path = args.get("shot", "")
	shot_at = float(args.get("shot-at", "3"))
	if args.has("zoom"):
		zoom = float(args.zoom)
	if args.has("speed"):
		Engine.time_scale = float(args.speed)
	if not game.start(stage, hero_unit_id, difficulty):
		_fatal("Стадия не запустилась: " + game.error())
		return
	game.set_autoplay(args.get("auto", "0") == "1")
	add_child(models.build_ground(game.get_map()))
	bars.draw.connect(_draw_bars)
	_play_music("bgm.mp3", true)
	var hero := _hero()
	if hero:
		cam_focus = Vector2(hero.x, hero.y)
	_sync(0.0)


func _cmdline() -> Dictionary:
	var out := {}
	for a in OS.get_cmdline_user_args():
		var kv := a.trim_prefix("--").split("=", true, 1)
		if kv.size() == 2:
			out[kv[0]] = kv[1]
	return out


func _fatal(msg: String) -> void:
	push_error(msg)
	banner.text = msg
	banner.visible = true
	set_process(false)


func _process(delta: float) -> void:
	game.step(minf(delta, 0.1))
	_sync(delta)
	_handle_events()
	_update_camera(delta)
	_update_hud()
	bars.queue_redraw()
	elapsed += delta
	if shot_path != "" and elapsed >= shot_at:
		var path := shot_path
		shot_path = ""
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(path)
		_quit()


# --- Модели юнитов ---

func _to3d(x: float, y: float, z: float = 0.0) -> Vector3:
	return Vector3(x / TILE, z / TILE, y / TILE)


func _hero() -> Dictionary:
	var hid: int = game.get_status().get("hero", -1)
	for u in game.get_units():
		if u.id == hid:
			return u
	return {}


func _make_view(u: Dictionary) -> Dictionary:
	var root := Node3D.new()
	root.name = "%s_%d" % [u.name, u.id]
	var players: Array[AnimationPlayer] = []
	for m in u.models:
		var inst: Node3D = models.instantiate(m)
		if inst == null:
			continue
		root.add_child(inst)
		var ap := inst.get_node_or_null("AnimationPlayer") as AnimationPlayer
		if ap:
			players.append(ap)
	root.scale = Vector3.ONE * float(u.scale) / TILE
	add_child(root)
	return {"root": root, "players": players, "anim": "", "kind": u.kind, "start": -1.0}


func _sync(_delta: float) -> void:
	var seen := {}
	for u in game.get_units():
		seen[u.id] = true
		var v: Dictionary = views.get(u.id, {})
		if v.is_empty():
			v = _make_view(u)
			views[u.id] = v
		var root: Node3D = v.root
		root.position = _to3d(u.x, u.y)
		# Модели смотрят вдоль -Y игры ("от зрителя"); угол dir отсчитывается от +X.
		if u.kind != "prop" and u.kind != "holy":
			root.rotation.y = -float(u.dir) - PI / 2.0
		_animate(v, u)
	for id in views.keys():
		if not seen.has(id):
			views[id].root.queue_free()
			views.erase(id)
	_sync_bullets()
	_sync_beams()


func _animate(v: Dictionary, u: Dictionary) -> void:
	var want: String = u.state
	for ap: AnimationPlayer in v.players:
		var name := want
		if not ap.has_animation(name):
			name = "stop" if ap.has_animation("stop") else "default"
		if not ap.has_animation(name):
			continue
		# Новая атака — перезапуск анимации, даже если предыдущая была тоже атакой.
		var restart: bool = want == "attack" and float(u.state_time) < float(v.get("last_t", 0.0))
		if ap.current_animation != name or restart:
			ap.play(name)
		if want == "end" and not ap.is_playing():
			pass
	v["last_t"] = u.state_time
	if u.state == "end" and (u.kind == "tower" or u.kind == "holy"):
		v.root.scale.y = maxf(0.25, v.root.scale.y - 0.02 * v.root.scale.x)


func _sync_bullets() -> void:
	var seen := {}
	for p in game.get_projectiles():
		seen[p.id] = true
		var s: Sprite3D = bullets.get(p.id)
		if s == null:
			s = Sprite3D.new()
			s.billboard = BaseMaterial3D.BILLBOARD_ENABLED
			s.pixel_size = 1.0 / TILE
			s.texture = models.texture(_bullet_image(p.resource))
			s.shaded = false
			add_child(s)
			bullets[p.id] = s
		s.position = _to3d(p.x, p.y, p.z)
	for id in bullets.keys():
		if not seen.has(id):
			bullets[id].queue_free()
			bullets.erase(id)


func _sync_beams() -> void:
	var seen := {}
	for b in game.get_beams():
		seen[b.id] = true
		var m: MeshInstance3D = beams.get(b.id)
		if m == null:
			m = MeshInstance3D.new()
			var cyl := CylinderMesh.new()
			cyl.top_radius = 0.06
			cyl.bottom_radius = 0.06
			cyl.height = 1.0
			var mat := StandardMaterial3D.new()
			mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
			mat.albedo_color = Color(1.0, 0.95, 0.4) if int(b.side) == 0 else Color(1.0, 0.4, 0.3)
			cyl.material = mat
			m.mesh = cyl
			add_child(m)
			beams[b.id] = m
		var a: Vector3 = _to3d(b.from.x, b.from.y, 20)
		var c: Vector3 = _to3d(b.to.x, b.to.y, 12)
		var len := a.distance_to(c)
		if len < 0.01:
			continue
		m.position = (a + c) * 0.5
		m.basis = Basis(Quaternion(Vector3.UP, (c - a) / len)) * Basis.from_scale(Vector3(1, len, 1))
	for id in beams.keys():
		if not seen.has(id):
			beams[id].queue_free()
			beams.erase(id)


## Ресурс оружия -> кадр снаряда: "bullet_magicball" лежит как Image/Bullet/magicball.png.
func _bullet_image(resource: String) -> String:
	var dir := ProjectSettings.globalize_path(DATA_DIR) + "/Image/Bullet/"
	for n in [resource, resource.trim_prefix("bullet_")]:
		if n != "" and FileAccess.file_exists(dir + n + ".png"):
			return "Image/Bullet/%s.png" % n
	return "Image/Bullet/seed.png"


# --- События: цифры урона, звуки, итог боя ---

func _handle_events() -> void:
	for e in game.take_events():
		match e.type:
			"hit":
				_float_text(str(e.value), Vector2(e.x, e.y), Color(1, 0.9, 0.3))
			"crit":
				_float_text("CRITICAL", Vector2(e.x, e.y), Color(1, 0.4, 0.2))
			"sound":
				_play_sound(e.name)
			"level_up":
				_float_text("LEVEL UP!", Vector2(e.x, e.y), Color(0.5, 1, 0.5))
				_play_sound("effect_levelup")
			"big_wave":
				_announce(game.text("wave"))
				_play_sound("effect_warning")
			"win":
				_finish(true)
			"lose":
				_finish(false)


func _float_text(text: String, at: Vector2, color: Color) -> void:
	var l := Label3D.new()
	l.text = text
	l.modulate = color
	l.outline_size = 6
	l.font_size = 48
	l.pixel_size = 0.004
	l.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	l.no_depth_test = true
	l.position = _to3d(at.x, at.y, 34)
	add_child(l)
	var tw := create_tween()
	tw.tween_property(l, "position:y", l.position.y + 0.8, 0.8)
	tw.parallel().tween_property(l, "modulate:a", 0.0, 0.8)
	tw.tween_callback(l.queue_free)


func _announce(text: String) -> void:
	banner.text = text
	banner.visible = true
	get_tree().create_timer(3.0).timeout.connect(func(): if not result_shown: banner.visible = false)


func _finish(win: bool) -> void:
	result_shown = true
	banner.text = "STAGE CLEAR!" if win else "MISSION FAILED"
	banner.text += "\n[R] — заново"
	banner.visible = true
	_play_music("bgm_stageclear.mp3" if win else "bgm_missionfail.mp3", false)
	print("result: %s t=%.1f" % ["win" if win else "lose", float(game.get_status().time)])
	if game.get_autoplay() and DisplayServer.get_name() == "headless":
		_quit()


# Выход: сначала заглушить звук, иначе играющие потоки остаются в ObjectDB при закрытии.
func _quit() -> void:
	quitting = true
	for c in get_children():
		if c is AudioStreamPlayer:
			c.stop()
			c.stream = null
	sounds.clear()
	music.stop()
	music.stream = null
	# Аудиосервер отпускает воспроизведения только на следующем такте микширования.
	await get_tree().create_timer(0.1, true, false, true).timeout
	get_tree().quit()


func _play_sound(name: String) -> void:
	if name == "" or quitting:
		return
	var stream: AudioStream = sounds.get(name)
	if stream == null and not sounds.has(name):
		var path := ProjectSettings.globalize_path(DATA_DIR) + "/Sound/" + name + ".wav"
		stream = AudioStreamWAV.load_from_file(path) if FileAccess.file_exists(path) else null
		sounds[name] = stream
	if stream == null:
		return
	var p := AudioStreamPlayer.new()
	p.stream = stream
	p.volume_db = -6.0
	add_child(p)
	p.play()
	p.finished.connect(p.queue_free)


func _play_music(file: String, loop: bool) -> void:
	var path := ProjectSettings.globalize_path(DATA_DIR) + "/Sound/" + file
	if not FileAccess.file_exists(path):
		return
	var s := AudioStreamMP3.load_from_file(path)
	s.loop = loop
	music.stream = s
	music.play()


# --- Камера и ввод ---

func _update_camera(delta: float) -> void:
	var hero := _hero()
	if follow_hero and not hero.is_empty():
		cam_focus = cam_focus.lerp(Vector2(hero.x, hero.y), minf(1.0, delta * 5.0))
	var pan := Input.get_vector("ui_left", "ui_right", "ui_up", "ui_down")
	if pan != Vector2.ZERO:
		follow_hero = false
		cam_focus += pan * 400.0 * delta
	var focus := _to3d(cam_focus.x, cam_focus.y)
	camera.position = focus + Vector3(0, CAM_UP, CAM_BACK) / zoom / TILE
	camera.look_at(focus)


func _ground_point(screen: Vector2) -> Vector2:
	var from := camera.project_ray_origin(screen)
	var dir := camera.project_ray_normal(screen)
	if absf(dir.y) < 1e-4:
		return Vector2(-1, -1)
	var t := -from.y / dir.y
	var p := from + dir * t
	return Vector2(p.x * TILE, p.z * TILE)


func _unit_at(screen: Vector2) -> int:
	var best := -1
	var best_d := 40.0
	for u in game.get_units():
		if u.side != 1 or u.state == "end" or int(u.max_hp) <= 0:
			continue
		var sp := camera.unproject_position(_to3d(u.x, u.y, 10))
		var d := sp.distance_to(screen)
		if d < best_d:
			best_d = d
			best = u.id
	return best


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_LEFT, MOUSE_BUTTON_RIGHT:
				var target := _unit_at(event.position)
				if target >= 0:
					game.order_attack(target)
				else:
					var p := _ground_point(event.position)
					if p.x >= 0:
						game.order_move(p)
						_spawn_marker(p)
				follow_hero = true
			MOUSE_BUTTON_WHEEL_UP:
				zoom = minf(zoom * 1.1, 0.6)
			MOUSE_BUTTON_WHEEL_DOWN:
				zoom = maxf(zoom / 1.1, 0.1)
	elif event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_1, KEY_2, KEY_3, KEY_4:
				var slot: int = event.keycode - KEY_1
				if event.shift_pressed:
					game.learn_skill(slot)
				else:
					# Скилл с целью — по зверю под курсором, иначе в точку под курсором.
					var mouse := get_viewport().get_mouse_position()
					game.use_skill(slot, _unit_at(mouse), _ground_point(mouse))
			KEY_H:
				game.train_hero(true)
			KEY_J:
				game.train_hero(false)
			KEY_SPACE:
				follow_hero = true
			KEY_A:
				game.set_autoplay(not game.get_autoplay())
				follow_hero = true
			KEY_R:
				get_tree().reload_current_scene()
			KEY_ESCAPE:
				_quit()


func _spawn_marker(p: Vector2) -> void:
	var m := MeshInstance3D.new()
	var torus := TorusMesh.new()
	torus.inner_radius = 0.25
	torus.outer_radius = 0.35
	m.mesh = torus
	var mat := StandardMaterial3D.new()
	mat.albedo_color = Color(0.4, 1, 0.4)
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	m.material_override = mat
	m.position = _to3d(p.x, p.y, 1)
	add_child(m)
	var tw := create_tween()
	tw.tween_property(m, "scale", Vector3.ONE * 0.2, 0.4)
	tw.tween_callback(m.queue_free)


# --- HUD ---

func _update_hud() -> void:
	var st := game.get_status()
	var hero := _hero()
	var lines := PackedStringArray()
	if not hero.is_empty():
		lines.append("%s  Lv %d   HP %d/%d   MP %d/%d   EXP %d/%d" % [
			game.text("unit_name_%d" % hero_unit_id), hero.level, hero.hp, hero.max_hp,
			hero.mp, hero.max_mp, st.hero_exp, st.hero_exp_next])
	if float(st.get("hero_respawn", 0.0)) > 0.0:
		lines.append("Возрождение через %.0f с" % st.hero_respawn)
	if str(st.get("boss_name", "")) != "":
		if int(st.boss_level) > 0:
			lines.append("Босс %s  Lv %d" % [st.boss_name, st.boss_level])
		else:
			lines.append("Босс %s через %.0f с" % [st.boss_name, st.boss_respawn])
	var skill_line := PackedStringArray()
	for k in game.get_skills():
		var t := "%d %s" % [int(k.slot) + 1, k.name]
		if int(k.level) == 0:
			t += " —"
		else:
			t += " L%d" % k.level
			if bool(k.active):
				t += " %dMP" % k.mp
				if float(k.cd) > 0.0:
					t += " %.0fс" % k.cd
				elif bool(k.ready):
					t += " ✓"
		if bool(k.can_learn):
			t += " [+]"
		skill_line.append(t)
	if skill_line.size() > 0:
		lines.append("   ".join(skill_line))
	var points := game.get_skill_points()
	if points > 0:
		lines.append("Очки навыка: %d (Shift+1..4 — скилл, H — +10 HP, J — +5 MP)" % points)
	if game.get_autoplay():
		lines.append("АВТОБОЙ (A — выключить)")
	lines.append("Время %d:%02d   Стадо %d   Убито %d" % [
		int(st.time) / 60, int(st.time) % 60, st.wave, st.kills])
	info.text = "\n".join(lines)


func _draw_bars() -> void:
	for u in game.get_units():
		if int(u.max_hp) <= 0 or u.state == "end" or u.kind == "prop":
			continue
		var height := 30.0
		match u.kind:
			"tower": height = 80.0
			"holy": height = 70.0
		var sp := camera.unproject_position(_to3d(u.x, u.y, height))
		if camera.is_position_behind(_to3d(u.x, u.y, height)):
			continue
		var w := 26.0 if u.kind in ["npc", "enemy", "hero", "mercenary"] else 48.0
		var r := Rect2(sp - Vector2(w / 2, 0), Vector2(w, 4))
		bars.draw_rect(r.grow(1), Color(0, 0, 0, 0.7))
		var frac := clampf(float(u.hp) / float(u.max_hp), 0, 1)
		var col := Color(0.3, 0.9, 0.3) if u.side == 0 else Color(0.95, 0.3, 0.25)
		bars.draw_rect(Rect2(r.position, Vector2(w * frac, 4)), col)
