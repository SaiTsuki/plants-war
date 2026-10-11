extends SceneTree
# Отладка: печатает иерархию собранной модели и габариты частей.
#   godot --headless --path . -s tools/dump_model.gd -- leafy
func _init() -> void:
	var m := PWModels.new()
	m.load(ProjectSettings.globalize_path("res://data"))
	for name in OS.get_cmdline_user_args():
		var n: Node3D = m.instantiate(name)
		if n == null:
			print(name, ": нет модели")
			continue
		_dump(n, 0)
		n.free()
	quit()

func _dump(n: Node, depth: int) -> void:
	var s := "  ".repeat(depth) + n.name
	if n is Node3D:
		s += " pos=%s rot=%s scl=%s" % [n.position, n.rotation_degrees, n.scale]
	if n is MeshInstance3D:
		s += " aabb=%s" % [n.get_aabb()]
	if n is AnimationPlayer:
		s += " anims=%s" % [n.get_animation_list()]
	print(s)
	for c in n.get_children():
		_dump(c, depth + 1)
