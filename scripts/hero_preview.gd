extends TextureRect
## 3D-превью героя (hero_preview оригинала, SettingScene::DrawHero): модель в своём SubViewport с прозрачным
## фоном, медленно вращается, играет "stop". Кадр подгоняется под габариты модели.

var models: PWModels
var viewport: SubViewport
var pivot: Node3D
var camera: Camera3D
var current := ""
var spin := 0.6  # рад/с (свободный параметр)


func setup(m: PWModels, px := 256) -> void:
	models = m
	viewport = SubViewport.new()
	viewport.size = Vector2i(px, px)
	viewport.transparent_bg = true
	viewport.own_world_3d = true
	viewport.msaa_3d = Viewport.MSAA_4X
	viewport.render_target_update_mode = SubViewport.UPDATE_WHEN_VISIBLE
	add_child(viewport)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_CLEAR_COLOR
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.75, 0.75, 0.75)
	viewport.add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-0.9, 0.6, 0)
	viewport.add_child(sun)
	pivot = Node3D.new()
	viewport.add_child(pivot)
	camera = Camera3D.new()
	camera.fov = 30
	viewport.add_child(camera)
	texture = viewport.get_texture()
	expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	mouse_filter = Control.MOUSE_FILTER_IGNORE


func show_model(name: String) -> void:
	if name == current:
		return
	current = name
	for c in pivot.get_children():
		c.queue_free()
	var inst: Node3D = models.instantiate(name)
	if inst == null:
		return
	pivot.add_child(inst)
	var ap := inst.get_node_or_null("AnimationPlayer") as AnimationPlayer
	if ap:
		for a in ["stop", "default"]:
			if ap.has_animation(a):
				ap.play(a)
				break
	# Кадр: по габаритам мешей — камера спереди-сверху, модель целиком.
	var box := AABB()
	var first := true
	for mi in inst.find_children("*", "MeshInstance3D", true, false):
		var m: MeshInstance3D = mi
		var b: AABB = m.global_transform * m.get_aabb() if m.is_inside_tree() else m.get_aabb()
		box = b if first else box.merge(b)
		first = false
	if first:
		box = AABB(Vector3(-16, 0, -16), Vector3(32, 32, 32))
	var c := box.get_center()
	inst.position = Vector3(-c.x, 0, -c.z)  # вращать вокруг оси модели
	c = Vector3(0, c.y, 0)
	var r := maxf(box.size.length() * 0.5, 0.01)
	var dist := r / sin(deg_to_rad(camera.fov * 0.5)) * 1.05
	camera.position = c + Vector3(0, r * 0.35, dist)
	camera.look_at(c)
	pivot.rotation = Vector3.ZERO


func _process(delta: float) -> void:
	if pivot and is_visible_in_tree():
		pivot.rotation.y += spin * delta
