extends Node3D
## Бой на стадии: отрисовка состояния PWGame (C++), камера, ввод, HUD.
## 1 тайл = 1 единица Godot; игровые пиксели переводятся делением на TILE.

const TILE := 32.0
## PlayScene::SetCamera: глаз в (0, 70, 80)/zoom от точки взгляда, zoom по умолчанию 0.22.
const CAM_BACK := 70.0
const CAM_UP := 80.0

@export var stage := "stage_001"
@export var hero_unit_id := 1
@export var difficulty := 0

var game := PWGame.new()
var models := PWModels.new()
var views := {}  # id -> {root, parts: [Node3D], players: [AnimationPlayer], anim, kind}
var fx := preload("res://scripts/effects.gd").new()  # эффекты, снаряды, лучи (.wa2)
const UiView := preload("res://scripts/ui_view.gd")
## Масштаб HUD боя на ПК (свободный параметр): раскладка 320×480 делится на него — не телефонный размер.
const HUD_ZOOM := 1.6
const EDGE_PX := 4.0
const SHAKE_TIME := 0.45
const SHAKE_AMP := 0.45  # тайла
var ui_top: UiView  # раскладки оригинала (UI/*.xml)
var ui_bottom: UiView
var ui_wave: UiView
var ui_result: UiView  # итоги боя с карты мира: complete_ui (ClearUI) или failure_ui (GameoverUI)
var ui_regen: UiView  # полоса возрождения героя (hero_regen_ui) со свитком возрождения
var ui_popup: UiView  # сообщения и вопросы (popup_ui)
var inventory: Control  # окно предметов (scripts/inventory.gd)
var shop: Control       # магазин (scripts/shop.gd)
var items_info := {}
var _popup_ok := Callable()
var menu_pause := false  # пауза на время окна предметов/магазина
var squad := preload("res://scripts/squad.gd").new()  # выделение и приказы войскам (RTS)
var objective := preload("res://scripts/objective_hud.gd").new()  # цель миссии: полоса, точки, караван
var bar: Control  # полоса скиллов и предметов, окно прокачки (scripts/battle_hud.gd)
var ui_pause: UiView  # окно паузы (pause_ui): RESUME / RESTART / MAP
var show_debug := false
var ach_bar: Control  # плашка "Achievement Unlocked" (scripts/achievement_bar.gd)  # F1 — отладочный текст (скиллы, таймеры, стадо)
var outcome := {}
var paused := false
var zoom := 0.22
var cam_focus := Vector2.ZERO
var tutorial: Node  # scripts/tutorial.gd: подсказки обучающих стадий
var follow_hero := true
var shake_t := 0.0  # тряска камеры: weapon_list quake="true" (амплитуда и время — свободные параметры)
var minimap_on := false  # кнопки minimap_up/down верхней панели
var _map_wh := Vector2.ZERO  # размер карты, px
var hold_on := false  # кнопка HOLD: герой стоит на месте (Hero::SetCommand(5))
var _mouse_seen := false
var result_shown := false
var shot_path := ""  # --shot=путь.png --shot-at=сек: снимок экрана и выход (для проверок)
var shot_at := 0.0
var elapsed := 0.0
var _squad_demo := Vector2(-1, -1)
var _minimap_drag := false

@onready var camera: Camera3D = $Camera3D
@onready var hud: Control = $HUD
@onready var bars: Control = $HUD/Bars
@onready var info: Label = $HUD/Info
@onready var banner: Label = $HUD/Banner
@onready var music: AudioStreamPlayer = $Music
var quitting := false


func _ready() -> void:
	var dir := Session.data_dir()
	if not DirAccess.dir_exists_absolute(dir):
		_fatal("Нет ресурсов игры. Запусти: python3 tools/import_apk.py <путь к APK>")
		return
	if not game.load(dir) or not models.load(dir):
		_fatal("Не загрузились данные: " + game.error())
		return
	var args := _cmdline()
	stage = args.get("stage", stage)
	hero_unit_id = int(args.get("hero", hero_unit_id))
	if args.has("tutorial") and Session.tutorial == 0:  # проверка обучающей стадии: --tutorial=N
		Session.tutorial = int(args.tutorial)
	difficulty = int(args.get("difficulty", difficulty))
	if Session.from_map:
		# Бой с карты мира: стадия и сложность оттуда, герой и очки характеристик — из сохранения.
		if not game.load_progress(Session.save_path()):
			push_error("Сохранение не читается: " + game.error())
		stage = "stage_%03d" % Session.stage  # бесконечный режим — stage_000
		difficulty = Session.difficulty
		hero_unit_id = int(game.get_progress().hero)
	shot_path = args.get("shot", "")
	shot_at = float(args.get("shot-at", "3"))
	if args.has("zoom"):
		zoom = float(args.zoom)
	if args.has("speed"):
		Engine.time_scale = float(args.speed)
	var started := false
	if Session.tutorial > 0:
		# Обучающая стадия: тестовый бой без карты мира; предметы и герой — из сохранения.
		stage = "tutorial_%03d" % Session.tutorial
		game.load_progress(Session.save_path())
		hero_unit_id = int(game.get_progress().hero)
		if Session.tutorial == 4:  # подсказки 12–13: есть что использовать
			game.add_item(1, 3)
			game.add_quick(1)
		started = game.start(stage, hero_unit_id, 0)
	elif Session.infinity:
		started = game.start_infinity()
	elif Session.from_map:
		game.select_stage(Session.stage, Session.difficulty)
		started = game.start_from_progress()
	else:
		started = game.start(stage, hero_unit_id, difficulty)
	if not started:
		_fatal("Стадия не запустилась: " + game.error())
		return
	game.set_autoplay(args.get("auto", "0") == "1")
	var gm: Dictionary = game.get_map()
	_map_wh = Vector2(int(gm.w), int(gm.h)) * TILE
	add_child(models.build_ground(gm))
	add_child(fx)
	fx.setup(game, models, camera, func(id: int) -> Node3D:
		var v: Dictionary = views.get(id, {})
		return v.get("root") as Node3D if not v.is_empty() else null)
	bars.draw.connect(_draw_bars)
	_setup_ui()
	_play_music("bgm.mp3", true)
	var hero := _hero()
	if hero:
		cam_focus = Vector2(hero.x, hero.y)
	if args.has("look"):  # --look=x,y: камера на точку карты (для снимков базы)
		var xy := str(args.look).split(",")
		cam_focus = Vector2(float(xy[0]), float(xy[1]))
		follow_hero = false
	if args.has("squad-demo"):  # --squad-demo=x,y: через 4 с выделить всех своих и отправить в точку (проверка приказов)
		var sxy := str(args["squad-demo"]).split(",")
		_squad_demo = Vector2(float(sxy[0]), float(sxy[1]))
	_sync(0.0)
	# --open=inventory|shop|upgrade|pause: окно сразу (снимки для проверки).
	match str(args.get("open", "")):
		"inventory":
			_open_inventory()
		"shop":
			_open_inventory()
			shop.open("item")
		"upgrade":
			bar.open_upgrade()
		"guide":
			bar.open_upgrade()
			get_tree().create_timer(0.5).timeout.connect(bar.open_guide)
		"pause":
			_toggle_pause()
		"minimap":
			_on_ui_button("minimap_up")
		"hold":
			_on_ui_button("hold")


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
	if not paused:
		game.step(minf(delta, 0.1))
	_sync(delta)
	_handle_events()
	objective.update(delta)
	if tutorial:
		tutorial.update(delta)
	_update_camera(delta)
	_update_hud()
	if ach_bar:
		ach_bar.poll()
	bars.queue_redraw()
	elapsed += delta
	if _squad_demo.x >= 0 and elapsed >= 4.0:
		for u in game.get_units():
			if u.side == 0 and u.kind == "npc":
				squad.selected[u.id] = true
		squad.command_ground(_squad_demo, squad.Cmd.ATTACK_MOVE)
		_squad_demo = Vector2(-1, -1)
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
	fx.update(_delta, game.get_units(), game.get_projectiles(), game.get_beams())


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
		# Разовые ролики (end, attack) после конца сбрасывают current_animation в "" — сравнение с ним перезапускало
		# смерть каждый кадр (мерцание первых кадров); assigned_animation остаётся, поза последнего кадра держится.
		if ap.assigned_animation != name or restart:
			ap.play(name)
	v["last_t"] = u.state_time


# --- События: цифры урона, звуки, итог боя ---

func _handle_events() -> void:
	for e in game.take_events():
		fx.on_event(e)
		match e.type:
			"hit":
				_float_text(str(e.value), Vector2(e.x, e.y), Color(1, 0.9, 0.3))
			"sound":
				_play_sound(e.name)
			"level_up":
				_play_sound("effect_levelup")
			"quake":
				shake_t = SHAKE_TIME
			"big_wave":
				_show_wave()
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
	_play_music("bgm_stageclear.mp3" if win else "bgm_missionfail.mp3", false)
	print("result: %s t=%.1f" % ["win" if win else "lose", float(game.get_status().time)])
	if Session.tutorial > 0:
		await get_tree().create_timer(2.5).timeout
		Session.finish_tutorial_stage(win, game)
		return
	if Session.infinity:
		outcome = game.finish_infinity()
		if not game.save_progress(Session.save_path()):
			push_error(game.error())
		_show_infinity_result()
	elif Session.from_map:
		outcome = game.finish_stage(Session.stage, Session.difficulty)
		if not game.save_progress(Session.save_path()):
			push_error(game.error())
		_show_result(win)
	else:
		banner.text = "STAGE CLEAR!" if win else "MISSION FAILED"
		banner.text += "\n[R] — заново"
		banner.visible = true
	if game.get_autoplay() and DisplayServer.get_name() == "headless":
		_quit()


## Итоги бесконечного режима (раскладка infinity_ui): счёт, время, убитые боссы, смерти, золото.
func _show_infinity_result() -> void:
	ui_result = _make_ui("infinity_ui")
	if ui_result == null:
		return
	ui_result.pressed.connect(_on_result_button)
	for ui: UiView in [ui_top, ui_bottom]:
		if ui:
			ui.visible = false
	var t := int(outcome.time)
	ui_result.set_text("gold_num", str(int(outcome.gold)))
	ui_result.set_text("point_num", str(int(outcome.score)))
	ui_result.set_text("time_num", "%02d : %02d : %02d" % [t / 3600, t / 60 % 60, t % 60])
	ui_result.set_text("kill_num", "%d Kill" % int(outcome.boss_kills))
	ui_result.set_text("die_num", "%d Die" % int(outcome.deaths))


## ClearUI::Initialize / GameoverUI: время, убитые звери-герои, смерти, счёт, золото, звёзды, награда.
func _show_result(win: bool) -> void:
	ui_result = _make_ui("complete_ui" if win else "failure_ui")
	if ui_result == null:
		return
	ui_result.pressed.connect(_on_result_button)
	# Панели боя под итогами не нужны: нижняя закрывала бы кнопки MAP/NEXT.
	for ui: UiView in [ui_top, ui_bottom]:
		if ui:
			ui.visible = false
	ui_result.set_text("gold_num", str(int(outcome.get("gold", 0))))
	if not win:
		ui_result.set_text("retry_txt", "RETRY")
		ui_result.set_text("map_txt", "MAP")
		return
	var t := int(outcome.time)
	ui_result.set_text("time_num", "%02d : %02d : %02d" % [t / 3600, t / 60 % 60, t % 60])
	ui_result.set_text("kill_num", "%d Kill" % int(outcome.boss_kills))
	ui_result.set_text("die_num", "%d Die" % int(outcome.deaths))
	ui_result.set_text("point_num", str(int(outcome.score)))
	for i in 3:
		ui_result.show_item("star%d" % (i + 1), int(outcome.stars) > i)
	ui_result.set_text("reward_txt", "REWARD")
	var given := bool(outcome.reward_given)
	ui_result.show_item("reward_ani", given)
	ui_result.show_item("reward_x", not given)
	if given:
		var what := ""
		# ClearUI::SetReward: ролик reward_ani из раскладки — заглушка; в картинку ставится иконка награды из item_icon_ani
		# (gold / leaf / sp, у предмета — его иконка), без повтора.
		var icon := str(outcome.reward_type)
		match str(outcome.reward_type):
			"item":
				what = game.text("item_name_%d" % int(outcome.reward_item))
				icon = str(items_info.get(int(outcome.reward_item), {}).get("icon", ""))
			"sp":
				what = "Stat Point"
			var other:
				what = game.text(other)
		ui_result.set_icon("reward_ani", "item_icon_ani", icon)
		ui_result.by_name["reward_ani"].repeat = false
		ui_result.set_text("comment_txt", "%s x%d" % [what, int(outcome.reward_count)])
	else:
		ui_result.set_text("comment_txt", game.text("no_reward"))
	# Порт: гарантированные листья за первую победу на стадии и сложности.
	var bonus := int(outcome.get("bonus_leaf", 0))
	if bonus > 0:
		var comment: String = ui_result.by_name["comment_txt"].text
		ui_result.set_text("comment_txt", "%s\n+%d %s" % [comment, bonus, game.text("leaf")])
	ui_result.set_text("map_txt", "MAP")
	ui_result.set_text("next_txt", "NEXT")


func _on_result_button(name: String) -> void:
	_play_sound("interface_button")
	# Первая победа на стадии 100 (normal): сначала комикс-концовка, затем меню.
	if (name == "map" or name == "next") and not Session.infinity and Session.stage == 100 \
			and Session.difficulty == 0 and bool(outcome.get("win", false)) and bool(outcome.get("first_clear", false)):
		Session.to_ending()
		return
	match name:
		"map":
			if Session.infinity:
				Session.to_infinity()
			else:
				Session.to_worldmap()
		"retry":
			get_tree().reload_current_scene()
		"next":
			# После победы прогресс уже стоит на следующей стадии (normal): к её подготовке.
			var p: Dictionary = game.get_progress()
			Session.to_setting(int(p.stage), int(p.difficulty))


# Выход: сначала заглушить звук, иначе играющие потоки остаются в ObjectDB при закрытии.
func _quit() -> void:
	quitting = true
	for c in get_children():
		if c is AudioStreamPlayer and c != music:
			c.stop()
			c.stream = null
			c.queue_free()
	music.stop()
	music.stream = null
	# Аудиосервер отпускает воспроизведения только на следующих тактах микширования.
	set_process(false)
	await get_tree().create_timer(0.3, true, false, true).timeout
	get_tree().quit()


func _play_sound(name: String) -> void:
	if not quitting:
		Session.play_sound(self, name, -6.0)


func _play_music(file: String, loop: bool) -> void:
	Session.play_music(self, file, loop, music)


# --- Камера и ввод ---

func _update_camera(delta: float) -> void:
	var hero := _hero()
	if follow_hero and not hero.is_empty():
		cam_focus = cam_focus.lerp(Vector2(hero.x, hero.y), minf(1.0, delta * 5.0))
	# Камера как в Dota (свободный параметр): WASD и стрелки, у края окна — рамка; Space — вернуть к герою.
	var pan := Vector2(
		float(Input.is_physical_key_pressed(KEY_D) or Input.is_physical_key_pressed(KEY_RIGHT)) - float(Input.is_physical_key_pressed(KEY_A) or Input.is_physical_key_pressed(KEY_LEFT)),
		float(Input.is_physical_key_pressed(KEY_S) or Input.is_physical_key_pressed(KEY_DOWN)) - float(Input.is_physical_key_pressed(KEY_W) or Input.is_physical_key_pressed(KEY_UP)))
	if menu_pause or paused or ui_result:
		pan = Vector2.ZERO
	pan = pan.normalized()
	if pan == Vector2.ZERO:
		pan = _edge_pan()
	if pan != Vector2.ZERO:
		follow_hero = false
		cam_focus += pan * 400.0 * maxf(1.0, sqrt(_map_wh.x * _map_wh.y / (32.0 * 32.0) / 900.0)) * delta
	cam_focus = cam_focus.clamp(Vector2.ZERO, _map_wh)  # камера не уходит за карту (на больших картах пан свободный)
	var focus := _to3d(cam_focus.x, cam_focus.y)
	camera.position = focus + Vector3(0, CAM_UP, CAM_BACK) / zoom / TILE
	if shake_t > 0.0:
		shake_t -= delta
		var k := clampf(shake_t / SHAKE_TIME, 0.0, 1.0) * SHAKE_AMP
		camera.position += Vector3(randf_range(-k, k), randf_range(-k, k), randf_range(-k, k))
	camera.look_at(focus)


## Рамка камеры (управление под ПК, свободный параметр): курсор у края окна двигает камеру.
## Работает после первого движения мыши — без неё (снимки, бот) курсор считается вне окна.
func _edge_pan() -> Vector2:
	if not _mouse_seen or menu_pause or paused or not DisplayServer.window_is_focused():
		return Vector2.ZERO
	var rect := get_viewport().get_visible_rect()
	var mp := get_viewport().get_mouse_position()
	if not rect.has_point(mp):
		return Vector2.ZERO
	var pan := Vector2.ZERO
	if mp.x < EDGE_PX:
		pan.x = -1.0
	elif mp.x > rect.size.x - EDGE_PX:
		pan.x = 1.0
	if mp.y < EDGE_PX:
		pan.y = -1.0
	elif mp.y > rect.size.y - EDGE_PX:
		pan.y = 1.0
	return pan.normalized()


func _input(event: InputEvent) -> void:
	if event is InputEventMouseMotion:
		_mouse_seen = true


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
	if (event is InputEventMouseButton or event is InputEventMouseMotion) and not (ui_popup and ui_popup.visible) \
			and not ui_result and not (bar and bar.is_modal()) and not (ui_pause and ui_pause.visible):
		if _minimap_input(event):
			return
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT:
		var hit := false
		if ui_popup and ui_popup.visible:
			if event.pressed:
				ui_popup.press(event.position)
			else:
				ui_popup.release(event.position)
			return
		var views: Array = [ui_result, ui_regen] + (bar.views() if bar and not ui_result else []) + [ui_bottom, ui_top]
		if bar and bar.is_modal():
			views = bar.views()
		if ui_pause and ui_pause.visible:
			views = [ui_pause]
		for ui in views:
			if ui and ui.visible and (ui.press(event.position) if event.pressed else ui.release(event.position)):
				hit = true
				break
		if hit or ui_result or (bar and bar.is_modal()) or (ui_pause and ui_pause.visible):
			if not event.pressed:
				squad.cancel_drag()
			return
		if not event.pressed:
			squad.release(event.position, Input.is_key_pressed(KEY_SHIFT))
			return
		# Скилл ждёт цель: касание — зверь или точка (PlayScene::TouchEndMain в режиме скилла).
		if bar and bar.aiming >= 0:
			game.use_skill(bar.aiming, _unit_at(event.position), _ground_point(event.position))
			bar.cancel_aim()
			return
		# ЛКМ — выделение (клик, рамка, двойной клик); приказы — ПКМ (RTS).
		squad.press(event.position)
		return
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_RIGHT:
				# ПКМ: по зверю — фокус; по земле — встать там в оборону, в бой не лезть (Ctrl — атака-движение).
				var target := _unit_at(event.position)
				hold_on = false
				squad.mode = ""
				if target >= 0:
					squad.command_enemy(target)
				else:
					squad.command_ground(_ground_point(event.position),
							squad.Cmd.ATTACK_MOVE if Input.is_key_pressed(KEY_CTRL) else squad.Cmd.MOVE)
				if squad.count() == 0:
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
			KEY_5, KEY_6, KEY_7:
				_use_quick(event.keycode - KEY_5)
			KEY_I:
				_open_inventory()
			KEY_U:
				bar.open_upgrade()
			KEY_F1:
				show_debug = not show_debug
			KEY_F2, KEY_F3, KEY_F4, KEY_F5:
				var g: int = event.keycode - KEY_F2
				if event.ctrl_pressed:
					squad.save_group(g)
				else:
					squad.recall_group(g)
			KEY_Q:
				squad.command_stance(squad.Cmd.AUTO)  # атаковать базу
			KEY_E:
				squad.command_stance(squad.Cmd.HOLD)
			KEY_X:
				squad.command_stance(squad.Cmd.STAND)
			KEY_C:
				squad.command_stance(squad.Cmd.STAND)  # держать оборону на месте
			KEY_B:
				if event.shift_pressed:
					squad.clear_rally()
				else:
					squad.set_mode("rally")
			KEY_H:
				game.train_hero(true)
			KEY_J:
				game.train_hero(false)
			KEY_P:
				_toggle_pause()
			KEY_SPACE:
				follow_hero = true
			KEY_T:
				game.set_autoplay(not game.get_autoplay())
				follow_hero = true
			KEY_R:
				get_tree().reload_current_scene()
			KEY_ENTER, KEY_KP_ENTER:
				if ui_result:
					_on_result_button("next" if ui_result.by_name.has("next") else "retry")
			KEY_ESCAPE:
				if squad.mode != "":
					squad.mode = ""
					return
				if ui_popup and ui_popup.visible:
					_on_popup("cancel")
					return
				if bar.guide.visible:
					bar.guide.visible = false
					return
				if bar.is_modal():
					bar.close_upgrade()
					return
				if bar.aiming >= 0:
					bar.cancel_aim()
					return
				# С карты мира — назад на карту (бой не засчитывается, как "out_map" оригинала).
				if Session.infinity:
					Session.to_infinity()
				elif Session.from_map:
					Session.to_worldmap()
				else:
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
	_update_ui(st, hero)
	_update_regen_ui(st)
	if bar:
		bar.update(not hero.is_empty() and str(hero.state) != "end" and float(st.get("hero_respawn", 0.0)) <= 0.0)
	info.visible = show_debug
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
	# Быстрые ячейки предметов (5–7) и действующие эликсиры.
	var quick: Array = game.get_progress().get("quick", [0, 0, 0])
	var qline := PackedStringArray()
	for i in 3:
		var id := int(quick[i])
		if id <= 0:
			continue
		var t := "%d %s x%d" % [i + 5, str(items_info.get(id, {}).get("title", "?")), _item_count(id)]
		var cd: float = game.item_cooldown(id)
		if cd > 0.0:
			t += " %.0fс" % cd
		qline.append(t)
	var timers: Dictionary = game.get_item_timers()
	for k in timers:
		if float(timers[k]) > 0.0:
			qline.append("%s %.0fс" % [k, timers[k]])
	if qline.size() > 0:
		lines.append("   ".join(qline) + "   (I — предметы)")
	if game.get_autoplay():
		lines.append("АВТОБОЙ (A — выключить)")
	if paused:
		lines.append("ПАУЗА")
	lines.append("Время %d:%02d   Стадо %d   Убито %d" % [
		int(st.time) / 60, int(st.time) % 60, st.wave, st.kills])
	info.text = "\n".join(lines)


# --- Раскладки оригинала: ingame_top / ingame_bottom / wave ---

func _setup_ui() -> void:
	ui_top = _make_ui("ingame_top_ui")
	if ui_top:
		ui_top.edge_x = true
	ui_bottom = _make_ui("ingame_bottom_ui")
	ui_wave = _make_ui("wave_ui")
	if ui_wave:
		ui_wave.visible = false
	for ui in [ui_top, ui_bottom]:
		if ui:
			ui.pressed.connect(_on_ui_button)
	ui_regen = _make_ui("hero_regen_ui")
	if ui_regen:
		ui_regen.visible = false
		ui_regen.pressed.connect(_on_regen_button)
	ui_popup = _make_ui("popup_ui")
	if ui_popup:
		ui_popup.visible = false
		ui_popup.pressed.connect(_on_popup)
		hud.move_child(ui_popup, -1)  # окно — над панелями боя
	for it in game.get_items():
		items_info[int(it.id)] = it
	squad.setup(self)
	objective.setup(self)
	bar = preload("res://scripts/battle_hud.gd").new()
	bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	hud.add_child(bar)
	bar.setup(game, models, hud)
	bar.use_skill.connect(func(slot: int): game.use_skill(slot, -1, Vector2(-1, -1)))
	bar.use_quick.connect(_use_quick)
	bar.modal_changed.connect(func(open: bool):
		if open and not menu_pause:
			menu_pause = true
			paused = true
		elif not open:
			_close_menu())
	ui_pause = _make_ui("pause_ui")
	if ui_pause:
		ui_pause.visible = false
		ui_pause.pressed.connect(_on_pause_button)
		hud.move_child(ui_pause, -1)
	hud.move_child(ui_popup, -1)
	if Session.tutorial > 0:
		tutorial = preload("res://scripts/tutorial.gd").new()
		add_child(tutorial)
		tutorial.setup(self, Session.tutorial)
	ach_bar = preload("res://scripts/achievement_bar.gd").new()
	hud.add_child(ach_bar)
	ach_bar.setup(game, models)
	# Окна предметов поверх HUD: магазин — над инвентарём.
	inventory = preload("res://scripts/inventory.gd").new()
	shop = preload("res://scripts/shop.gd").new()
	hud.add_child(inventory)
	hud.add_child(shop)
	inventory.setup(game, models, shop)
	shop.setup(game, models, Session.save_path())
	inventory.used.connect(func(_id: int): _save_items())
	inventory.closed.connect(_close_menu)
	shop.closed.connect(func():
		if inventory.visible:
			inventory.refresh()
		else:
			_close_menu())


func _make_ui(layout: String) -> UiView:
	var v := UiView.new()
	if not v.setup(models, layout):
		v.free()
		return null
	v.zoom = HUD_ZOOM
	v.anchor_y = layout in ["ingame_top_ui", "ingame_bottom_ui", "hero_regen_ui"]
	hud.add_child(v)
	hud.move_child(v, bars.get_index() + 1)
	return v


func _on_ui_button(name: String) -> void:
	for ui: UiView in [ui_top, ui_bottom]:
		if ui and ui.by_name.has(name):
			_play_sound(str(ui.by_name[name].get("sound", "")))
	match name:
		"player":
			follow_hero = true
		"pause":
			_toggle_pause()
		"item":
			_open_inventory()
		"skill":
			bar.open_upgrade()
		"minimap_up", "minimap_down":
			minimap_on = name == "minimap_up"
			ui_top.show_item("minimap_up", not minimap_on)
			ui_top.show_item("minimap_down", minimap_on)
		"hold":
			hold_on = true
			game.order_hold()
		"attack":
			# ChangeMode(6) оригинала не разобран (свободный параметр): ближайший зверь — цель.
			hold_on = false
			var hero := _hero()
			var best := -1
			var best_d := INF
			for u in game.get_units():
				if u.side != 1 or u.state == "end" or int(u.max_hp) <= 0 or hero.is_empty():
					continue
				var d := Vector2(u.x - hero.x, u.y - hero.y).length()
				if d < best_d:
					best_d = d
					best = u.id
			if best >= 0:
				game.order_attack(best)


## Пауза (pause_ui): продолжить, заново, на карту (с карты мира) или выход.
func _toggle_pause() -> void:
	if ui_pause == null or result_shown or menu_pause:
		return
	ui_pause.visible = not ui_pause.visible
	paused = ui_pause.visible
	ui_pause.set_text("resume_txt", "RESUME")
	ui_pause.set_text("restart_txt", "RESTART")
	ui_pause.set_text("map_txt", "MAP")
	ui_pause.set_text("quit_txt", "QUIT")
	ui_pause.show_item("map", Session.from_map)
	ui_pause.show_item("map_txt", Session.from_map)
	ui_pause.show_item("quit", not Session.from_map)
	ui_pause.show_item("quit_txt", not Session.from_map)


func _on_pause_button(name: String) -> void:
	_play_sound("interface_button")
	match name:
		"resume":
			_toggle_pause()
		"restart":
			get_tree().reload_current_scene()
		"map":
			Session.to_worldmap()
		"quit":
			_quit()


# --- Предметы: окно инвентаря, быстрые ячейки, возрождение свитком ---

func _open_inventory() -> void:
	if inventory == null or result_shown:
		return
	if not menu_pause:
		menu_pause = true
		paused = true
	inventory.open()


func _close_menu() -> void:
	if menu_pause:
		menu_pause = false
		paused = false


## Расход предметов и быстрые ячейки — сразу в сохранение (бой с карты), чтобы выход не возвращал предметы.
func _save_items() -> void:
	if Session.from_map:
		game.save_progress(Session.save_path())


## Быстрая ячейка 0..2 (в оригинале — ячейки 4–6 нижней полосы, PlayScene::TouchEndMain "slot").
func _use_quick(slot: int) -> void:
	var quick: Array = game.get_progress().get("quick", [0, 0, 0])
	if int(quick[slot]) > 0:
		_use_item(int(quick[slot]))


func _ask(text: String, on_ok := Callable()) -> void:
	if ui_popup == null:
		_announce(text)
		return
	ui_popup.show_popup(text, on_ok.is_valid())
	_popup_ok = on_ok


func _on_popup(name: String) -> void:
	ui_popup.visible = false
	var cb := _popup_ok
	_popup_ok = Callable()
	if name == "ok" and cb.is_valid():
		cb.call()


func _item_count(id: int) -> int:
	for o in game.get_progress().get("items", []):
		if int(o.id) == id:
			return int(o.count)
	return 0


## PlayScene::TouchEndMain "use": свиток возрождения есть — применить, нет — предложить магазин.
func _on_regen_button(name: String) -> void:
	if name != "use":
		return
	var id := _regen_item()
	if _item_count(id) > 0:
		_use_item(id)
	else:
		var title := str(items_info.get(id, {}).get("title", ""))
		_ask(game.text("buy_rebirth_item").replace("[a]", title), func():
			menu_pause = true
			paused = true
			shop.open("item"))


func _use_item(id: int) -> void:
	var err: String = game.use_item(id)
	if err == "":
		_save_items()
	elif err != "no_item":
		_ask(game.text(err))


func _regen_item() -> int:
	for id in items_info:
		if str(items_info[id].name) == "regen hero":
			return int(id)
	return 3


## Полоса возрождения (ingame_hero_regen): пока герой мёртв — отсчёт, свиток и его количество.
func _update_regen_ui(st: Dictionary) -> void:
	if ui_regen == null:
		return
	var t := float(st.get("hero_respawn", 0.0))
	ui_regen.visible = t > 0.0 and not result_shown
	if not ui_regen.visible:
		return
	var id := _regen_item()
	var n := _item_count(id)
	ui_regen.set_text("regen_txt", game.text("hero_die"))
	ui_regen.set_text("regen_time", str(ceili(t)))
	ui_regen.set_text("rebirth_txt", str(items_info.get(id, {}).get("title", "")))
	ui_regen.set_text("item_num", "x%d" % n)
	ui_regen.set_text("use", "USE")
	ui_regen.set_text("buy", "BUY")
	ui_regen.show_item("buy", false)


## PlayScene::DrawMainUI: под рамкой gauge — подложка, HP, MP (59 px) и опыт (140 px), экран 320×480.
func _update_ui(st: Dictionary, hero: Dictionary) -> void:
	if ui_bottom == null:
		return
	var h := 480.0
	ui_bottom.set_fill("0_back", Rect2(74, h - 37, 140, 27), Color(0.26, 0.26, 0.26))
	var hp_w := 0.0
	var mp_w := 0.0
	var exp_w := 0.0
	if not hero.is_empty():
		hp_w = int(float(hero.hp) / maxf(1.0, float(hero.max_hp)) * 59.0 + 1.0) if int(hero.hp) > 0 else 0.0
		mp_w = int(float(hero.mp) / maxf(1.0, float(hero.max_mp)) * 59.0 + 1.0) if int(hero.mp) > 0 else 0.0
		exp_w = int(float(st.hero_exp) / maxf(1.0, float(st.hero_exp_next)) * 140.0)
		ui_bottom.set_text("level_num", "LV %d" % hero.level)
		ui_bottom.set_text("hp_num", "%d/%d" % [hero.hp, hero.max_hp])
		ui_bottom.set_text("mp_num", "%d/%d" % [hero.mp, hero.max_mp])
	ui_bottom.set_fill("1_hp", Rect2(74, h - 37, hp_w, 13), Color(0.96, 0.31, 0.29))
	ui_bottom.set_fill("2_mp", Rect2(154, h - 37, mp_w, 13), Color(0, 0.45, 0.66))
	ui_bottom.set_fill("3_exp", Rect2(74, h - 19, exp_w, 9), Color(0.96, 0.83, 0.45))
	ui_bottom.show_item("camera_on", follow_hero)
	ui_bottom.show_item("hold_on", hold_on)
	# PlayScene::DrawMainUI: кнопка прокачки — пока есть очки навыка.
	ui_bottom.show_item("skill", game.get_skill_points() > 0 and not result_shown)
	# Текст над раскладкой — ниже верхней панели.
	info.position.y = ui_bottom.ui_scale() * 60.0


func _show_wave() -> void:
	if ui_wave == null:
		_announce(game.text("wave"))
		return
	ui_wave.visible = true
	for n in ["bar", "warning"]:
		ui_wave.set_movie(n, ui_wave.by_name[n].movie)
		ui_wave.by_name[n].tick = 0
	get_tree().create_timer(3.0).timeout.connect(func(): ui_wave.visible = false)


## Миникарта (кнопка minimap_up/down; рисунок свободный параметр порта): кадр камеры, святилища и юниты точками.
## Прямоугольник миникарты на экране и масштаб (px карты → px экрана); пусто, если она скрыта.
func _minimap_geom() -> Dictionary:
	if not minimap_on or ui_top == null or _map_wh == Vector2.ZERO:
		return {}
	var s := ui_top.ui_scale()
	# Миникарта растёт с картой: арены оригинала (≈900 тайлов) — 170 px, большие карты порта — до 1.6 раза крупнее.
	var box := 170.0 * s * clampf(sqrt(_map_wh.x * _map_wh.y / (32.0 * 32.0) / 900.0), 1.0, 1.6)
	var k := minf(box / _map_wh.x, box / _map_wh.y)
	var sz := _map_wh * k
	var org := Vector2((bars.size.x - sz.x) * 0.5, 62.0 * s)
	return {"org": org, "k": k, "rect": Rect2(org, sz)}


## Ввод по миникарте (RTS): ЛКМ/перетаскивание — камера, ПКМ — приказ (по врагу — фокус, Ctrl — идти без боя),
## в режимах Q/B — точка под курсором. true — событие съедено.
func _minimap_input(event: InputEvent) -> bool:
	var g := _minimap_geom()
	if g.is_empty():
		_minimap_drag = false
		return false
	var rect: Rect2 = g.rect
	if event is InputEventMouseMotion:
		if _minimap_drag:
			_minimap_look(event.position, g)
			return true
		return rect.grow(3).has_point(event.position)
	if not (event is InputEventMouseButton):
		return false
	if event.button_index == MOUSE_BUTTON_LEFT and not event.pressed:
		var was := _minimap_drag
		_minimap_drag = false
		return was
	if not rect.grow(3).has_point(event.position) or not event.pressed:
		return false
	var world: Vector2 = ((event.position - g.org) / g.k).clamp(Vector2.ZERO, _map_wh)
	if event.button_index == MOUSE_BUTTON_LEFT:
		if squad.mode != "":
			squad.apply_point(world)
		else:
			_minimap_drag = true
			_minimap_look(event.position, g)
	elif event.button_index == MOUSE_BUTTON_RIGHT:
		squad.mode = ""
		var foe := _minimap_enemy_at(world, 12.0 / g.k)
		if foe >= 0:
			squad.command_enemy(foe)
		else:
			squad.command_ground(world, squad.Cmd.ATTACK_MOVE if Input.is_key_pressed(KEY_CTRL) else squad.Cmd.MOVE)
	return true


func _minimap_look(pos: Vector2, g: Dictionary) -> void:
	cam_focus = ((pos - g.org) / g.k).clamp(Vector2.ZERO, _map_wh)
	follow_hero = false


func _minimap_enemy_at(world: Vector2, radius: float) -> int:
	var best := -1
	var best_d := radius
	for u in game.get_units():
		if u.side != 1 or u.state == "end" or u.kind == "prop" or int(u.max_hp) <= 0:
			continue
		var d := Vector2(u.x, u.y).distance_to(world)
		if d < best_d:
			best_d = d
			best = u.id
	return best


func _draw_minimap() -> void:
	var mm := _minimap_geom()
	if mm.is_empty():
		return
	var s := ui_top.ui_scale()
	var k: float = mm.k
	var org: Vector2 = mm.org
	var sz: Vector2 = _map_wh * k
	bars.draw_rect(Rect2(org, sz).grow(3), Color(0.12, 0.08, 0.03, 0.85))
	bars.draw_rect(Rect2(org, sz), Color(0.16, 0.3, 0.12, 0.9))
	for u in game.get_units():
		if u.state == "end" or u.kind == "prop" or int(u.max_hp) <= 0:
			continue
		var col := Color(0.4, 1.0, 0.4) if u.side == 0 else Color(1.0, 0.35, 0.3)
		var r := 2.0 * s
		if u.kind in ["holy", "tower"]:
			r = 3.5 * s
		elif u.kind == "hero":
			col = Color(1, 0.95, 0.3)
			r = 3.0 * s
		bars.draw_circle(org + Vector2(u.x, u.y) * k, r, col)
		if squad.selected.has(u.id):
			bars.draw_arc(org + Vector2(u.x, u.y) * k, r + 2.0 * s, 0, TAU, 12, Color(1, 1, 1), 1.0)
	for m in objective.markers():
		var mp: Vector2 = org + Vector2(m.x, m.y) * k
		if m.ring > 0.0:
			bars.draw_arc(mp, maxf(4.0, m.ring * k), 0, TAU, 16, m.color, 1.5)
		else:
			bars.draw_circle(mp, 3.5 * s, m.color)
	# Кадр камеры: углы экрана на земле.
	var vp := bars.size
	var pts := PackedVector2Array()
	for c in [Vector2(0, 0), Vector2(vp.x, 0), Vector2(vp.x, vp.y), Vector2(0, vp.y), Vector2(0, 0)]:
		var g := _ground_point(c)
		var tries := 0
		while g == Vector2(-1, -1) and tries < 40 and c.y < vp.y * 0.5:  # верх кадра выше горизонта — опустить
			c.y += vp.y * 0.02
			g = _ground_point(c)
			tries += 1
		pts.append(org + g.clamp(Vector2.ZERO, _map_wh) * k)
	bars.draw_polyline(pts, Color(1, 1, 1, 0.9), 1.0)


func _draw_bars() -> void:
	_draw_minimap()
	squad.draw(bars, ui_top.ui_scale())
	objective.draw(bars, ui_top.ui_scale())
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
