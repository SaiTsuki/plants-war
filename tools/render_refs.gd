extends SceneTree
## Референсы для комикса: каждая 3D-модель игры в PNG с прозрачным фоном, два ракурса (спереди и три четверти).
##   godot --path . -s tools/render_refs.gd -- [--out=data_ref] [--only=leafy,lion] [--px=512]
## Нужно окно (не --headless). Результат в git не попадает.

var models := PWModels.new()
var vp: SubViewport
var pivot: Node3D
var camera: Camera3D


func _init() -> void:
	var out := "data_ref"
	var px := 512
	var only: PackedStringArray = []
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out = a.trim_prefix("--out=")
		elif a.begins_with("--px="):
			px = int(a.trim_prefix("--px="))
		elif a.begins_with("--only="):
			only = a.trim_prefix("--only=").split(",")
	if not models.load(ProjectSettings.globalize_path("res://data")):
		push_error("нет ресурсов")
		quit(1)
		return
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path("res://" + out))
	vp = SubViewport.new()
	vp.size = Vector2i(px, px)
	vp.transparent_bg = true
	vp.own_world_3d = true
	vp.msaa_3d = Viewport.MSAA_4X
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	root.add_child(vp)
	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_CLEAR_COLOR
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(0.75, 0.75, 0.75)
	vp.add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation = Vector3(-0.9, 0.6, 0)
	vp.add_child(sun)
	pivot = Node3D.new()
	vp.add_child(pivot)
	camera = Camera3D.new()
	camera.fov = 30
	vp.add_child(camera)
	_run.call_deferred(out, only)


func _names() -> Array:
	var res: Array = []
	for f in DirAccess.get_files_at(ProjectSettings.globalize_path("res://data/3d/Unit")):
		if f.ends_with("_model.xml"):
			res.append(f.trim_suffix("_model.xml"))
	return res


func _run(out: String, only: PackedStringArray) -> void:
	var count := 0
	for full: String in _names():
		var short := full.substr(full.find("_") + 1)
		if only.size() > 0 and not (short in only or full in only):
			continue
		var inst: Node3D = models.instantiate(short)
		if inst == null:
			inst = models.instantiate(full)
		if inst == null:
			print("нет модели: ", full)
			continue
		for c in pivot.get_children():
			c.free()
		pivot.add_child(inst)
		var ap := inst.get_node_or_null("AnimationPlayer") as AnimationPlayer
		if ap:
			for a in ["stop", "default"]:
				if ap.has_animation(a):
					ap.play(a)
					break
		await process_frame
		var box := AABB()
		var first := true
		for mi in inst.find_children("*", "MeshInstance3D", true, false):
			var m: MeshInstance3D = mi
			var b: AABB = m.global_transform * m.get_aabb()
			box = b if first else box.merge(b)
			first = false
		if first:
			continue
		var c := box.get_center()
		var r := maxf(box.size.length() * 0.5, 0.01)
		var dist := r / sin(deg_to_rad(camera.fov * 0.5)) * 1.05
		inst.position = Vector3(-c.x, 0, -c.z)
		c = Vector3(0, c.y, 0)
		camera.position = c + Vector3(0, r * 0.35, dist)
		camera.look_at(c)
		for view in [["front", PI], ["three_quarter", PI + 0.7]]:
			pivot.rotation.y = view[1]
			await process_frame
			await process_frame
			vp.get_texture().get_image().save_png(ProjectSettings.globalize_path("res://%s/%s_%s.png" % [out, short, view[0]]))
		count += 1
	print("готово: ", count, " моделей")
	quit()
