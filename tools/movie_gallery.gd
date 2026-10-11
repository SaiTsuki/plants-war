extends SceneTree
# Галерея 2D-роликов .wa2: все movieplayer с префиксом сеткой, кадр — доля длины ролика.
#   godot --path . -s tools/movie_gallery.gd -- out.png [префикс=effect_] [доля=0.4] [колонок=10]
const MovieView := preload("res://scripts/movie_view.gd")
const TILE := 32.0

var frames := 0
var out := ""
var cam: Camera3D


func _init() -> void:
	var args := OS.get_cmdline_user_args()
	out = args[0] if args.size() > 0 else "gallery.png"
	var prefix: String = args[1] if args.size() > 1 else "effect_"
	var frac := float(args[2]) if args.size() > 2 else 0.4
	var cols := int(args[3]) if args.size() > 3 else 10
	var models := PWModels.new()
	models.load(ProjectSettings.globalize_path("res://data"))
	var world := Node3D.new()
	root.add_child(world)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color(0.35, 0.3, 0.25)
	world.add_child(env)
	var names: Array = []
	for n in models.movie_players():
		if n.begins_with(prefix):
			names.append(n)
	var step := 4.0  # 128 px игры
	var rows := int(ceil(names.size() / float(cols)))
	for i in names.size():
		var v := MovieView.new()
		if not v.init(models, names[i]):
			continue
		world.add_child(v)
		v.position = Vector3((i % cols) * step, 0, (i / cols) * step)
		v.set_tick_ms(frac * v.length * MovieView.TICK_MS)
		var l := Label3D.new()
		l.text = names[i].trim_prefix(prefix) + ("" if v.billboard else " (flat)")
		l.pixel_size = 0.006
		l.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		l.position = v.position + Vector3(0, -0.2, 1.6)
		l.modulate = Color(1, 1, 0.6)
		world.add_child(l)
	cam = Camera3D.new()
	world.add_child(cam)
	var center := Vector3((cols - 1) * step * 0.5, 0, (rows - 1) * step * 0.5)
	cam.look_at_from_position(center + Vector3(0, 80, 70).normalized() * maxf(cols, rows) * step * 0.62, center)
	cam.current = true
	_world = world
	process_frame.connect(_tick)


var _world: Node3D


func _tick() -> void:
	frames += 1
	if frames == 2:
		for v in _world.get_children():
			if v is MovieView:
				v.draw_frame(cam)
	if frames == 6:
		root.get_viewport().get_texture().get_image().save_png(out)
		quit()
