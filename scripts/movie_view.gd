extends Node3D
## Проигрыватель 2D-ролика .wa2 (MoviePlayer оригинала) в 3D-мире.
## Кадр — 17 мс (MoviePlayer::Update). billboard — лицом к камере (DrawManager::BillboardMatrix),
## иначе ролик лежит на земле в плоскости XY игры и поворачивается по heading.
## Координаты ролика — пиксели игры, Y вниз; 1 пиксель = 1/TILE единицы Godot (GameEffect: масштаб 1).

const TILE := 32.0
const TICK_MS := 17.0

var models: PWModels
var player := ""
var repeat := false
var billboard := false
var length := 0
var textures: Array = []
var tick := 0
var finished := false
var heading := 0.0  # угол в плоскости карты от +X игры к +Y, для лежачих роликов
## Снаряд (Weapon::Draw): лежачий ролик смотрит вдоль -Y игры, как модели юнитов, и поворачивается
## по курсу; у эффектов (GameEffect) поворота нет.
var oriented := false
var alpha := 1.0
var scale_px := 1.0
var _acc := 0.0
var _frame_root: Node3D
var _sprites: Array[Sprite3D] = []


## Настроить на movieplayer; false, если такого нет.
func init(m: PWModels, name: String) -> bool:
	var info: Dictionary = m.movie_info(name)
	if info.is_empty() or int(info.length) <= 0:
		return false
	models = m
	player = name
	repeat = info.repeat
	billboard = info.billboard
	length = info.length
	textures = info.textures
	_frame_root = Node3D.new()
	add_child(_frame_root)
	return true


## MoviePlayer::Update: на последнем кадре неповторяемый ролик останавливается, повторяемый — с начала.
func advance(delta: float) -> void:
	_acc += delta * 1000.0
	while _acc >= TICK_MS:
		_acc -= TICK_MS
		if tick >= length - 1:
			if repeat:
				tick = 0
			else:
				finished = true
				return
		else:
			tick += 1


func set_tick_ms(ms: float) -> void:
	tick = int(ms / TICK_MS)
	if repeat and length > 0:
		tick %= length
	else:
		tick = mini(tick, length - 1)


func draw_frame(camera: Camera3D) -> void:
	if billboard and camera:
		var b := camera.global_basis.orthonormalized()
		_frame_root.global_basis = b.scaled(Vector3.ONE * scale_px / TILE)
	else:
		var yaw := -heading - PI / 2.0 if oriented else 0.0
		_frame_root.basis = Basis(Vector3.UP, yaw) * Basis(Vector3.RIGHT, -PI / 2.0) \
			* Basis.from_scale(Vector3.ONE * scale_px / TILE)
	var f: PackedFloat32Array = models.movie_frame(player, tick)
	var n := f.size() / 7
	while _sprites.size() < n:
		var s := Sprite3D.new()
		s.shaded = false
		s.double_sided = true
		s.pixel_size = 1.0
		s.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR
		_frame_root.add_child(s)
		_sprites.append(s)
	for i in _sprites.size():
		var s := _sprites[i]
		if i >= n:
			s.visible = false
			continue
		var k := i * 7
		var tex_i := int(f[k])
		s.visible = tex_i < textures.size() and textures[tex_i] != null
		if not s.visible:
			continue
		s.texture = textures[tex_i]
		# Экранные оси ролика (Y вниз, поворот по часовой) -> локальные оси узла (Y вверх).
		s.position = Vector3(f[k + 1], -f[k + 2], 0.0)
		s.rotation = Vector3(0, 0, -deg_to_rad(f[k + 5]))
		s.scale = Vector3(f[k + 3], f[k + 4], 1.0)
		s.modulate = Color(1, 1, 1, clampf(f[k + 6], 0.0, 1.0) * alpha)
		# Порядок слоёв: последний рисуется первым (Movie::DrawMovie).
		s.render_priority = clampi(i, 0, 100)
