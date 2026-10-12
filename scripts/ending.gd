extends Control
## Комикс-концовка (порт; в оригинале сцена Ending пустая — ресурсов нет). 5 широких страниц 1280×720:
## косые панели с рамками, появление по клику, диагональная шторка между страницами. Страница со звездой — три готовые врезки
## «ночей» (звезда всё ярче, на третьей падает) и росчерк по панораме ночного озера; последняя страница — корабль в лесу.
## Картинки — data_ref/comic (tools/comic_pack.py); без них сцена сразу отдаёт меню.
## Клик/Enter/Space/→ — дальше, Esc — пропустить.

const COMIC_RES := "res://data_ref/comic/"


## Картинки комикса: в проекте или рядом с собранной игрой (data_ref/comic/).
func _comic_dir() -> String:
	var g := Session.game_dir()
	if g != "" and FileAccess.file_exists(g + "/data_ref/comic/layout.json"):
		return g + "/data_ref/comic/"
	return COMIC_RES
const PAPER := Color("262626")  # тёмный фон, как у окон игры (popup_bg)
const INK := Color("1b1f00")  # внешняя тёмная линия рамки
const LIME := Color("aabc00")  # кайма окон игры (popup_bg.png)
const LIME_HI := Color("e2ee5c")
const LIME_DARK := Color("6f7d00")
const VW := 1280.0
const VH := 720.0
## Врезки «ночей» кадра 10 собираются в коде: пустое небо (data_ref/comic/sky.png) и звёзды, рисуемые сценой.
const INSET_W := 148.0  # логических px; высота — по пропорции неба 225:180
const INSET_GAP := 30.0
const INSET_STAR := Vector2(0.5, 0.4)  # где звезда во врезке (доли врезки)
const NIGHT_SIZES := [7.0, 13.0, 22.0]  # размер свечения звезды во врезках
const MAIN_SIZES := [8.0, 15.0, 26.0]  # и в большом кадре — растёт синхронно
const FALL_TO := Vector2(0.95, 0.32)  # куда падает звезда в большом кадре (доли панели)

var layout := {}
var textures := {}  # файл -> ImageTexture
var stage_root: Node2D  # логическая сцена 1280×720 (масштаб — по меньшей стороне окна, по центру)
var page_idx := -1
var page_node: Node2D
var panels: Array = []  # {node, holder, poly, bbox, tex_size, zoom, age, shown, data}
var shown := 0  # сколько панелей текущей страницы уже показано
var busy := false  # идёт анимация: клики не засчитываются
var hint: Polygon2D
var wipe: Polygon2D
var fade: ColorRect
var glow_tex: GradientTexture2D
var leaf_tex: Texture2D
var vine_tex: Texture2D
var finished := false
var star_done := false
var sky_tex: Texture2D


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var f := FileAccess.open(_comic_dir() + "layout.json", FileAccess.READ)
	if f == null:
		push_warning("Нет data_ref/comic: python3 tools/comic_pack.py")
		_finish.call_deferred()
		return
	layout = JSON.parse_string(f.get_as_text())
	for page in layout.pages:
		for p in page.panels:
			if not textures.has(p.tex):
				textures[p.tex] = ImageTexture.create_from_image(Image.load_from_file(
					ProjectSettings.globalize_path(_comic_dir() + p.tex)))
	for nm in ["corner_leaf", "corner_vine"]:
		var path := ProjectSettings.globalize_path(_comic_dir() + nm + ".png")
		if FileAccess.file_exists(path):
			var tx := ImageTexture.create_from_image(Image.load_from_file(path))
			if nm == "corner_leaf":
				leaf_tex = tx
			else:
				vine_tex = tx
	var sky_path := ProjectSettings.globalize_path(_comic_dir() + "sky.png")
	if FileAccess.file_exists(sky_path):
		sky_tex = ImageTexture.create_from_image(Image.load_from_file(sky_path))
	glow_tex = GradientTexture2D.new()
	glow_tex.width = 128
	glow_tex.height = 128
	glow_tex.fill = GradientTexture2D.FILL_RADIAL
	glow_tex.fill_from = Vector2(0.5, 0.5)
	glow_tex.fill_to = Vector2(1.0, 0.5)
	var g := Gradient.new()
	g.colors = PackedColorArray([Color(1, 1, 1, 1), Color(1, 1, 1, 0.35), Color(1, 1, 1, 0)])
	g.offsets = PackedFloat32Array([0.0, 0.25, 1.0])
	glow_tex.gradient = g
	stage_root = Node2D.new()
	add_child(stage_root)
	hint = Polygon2D.new()
	hint.polygon = PackedVector2Array([Vector2(0, 0), Vector2(30, 15), Vector2(0, 30)])
	hint.color = INK
	hint.position = Vector2(VW - 64, VH - 56)
	hint.z_index = 50
	hint.visible = false
	stage_root.add_child(hint)
	wipe = Polygon2D.new()
	wipe.color = INK
	wipe.z_index = 100
	wipe.visible = false
	stage_root.add_child(wipe)
	fade = ColorRect.new()
	fade.color = Color.BLACK
	fade.set_anchors_preset(Control.PRESET_FULL_RECT)
	fade.mouse_filter = Control.MOUSE_FILTER_IGNORE
	fade.modulate.a = 0.0
	add_child(fade)
	resized.connect(_fit)
	_fit()
	Session.play_music(self, "intro.mp3")
	# Режим снимков (--scene-shot) сам вызывает debug_page, сюжет не запускаем.
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--scene-shot="):
			return
	_next_page.call_deferred()


## Страница 16:9 целиком по центру окна; на другом соотношении — поля.
func _fit() -> void:
	if stage_root == null:
		return
	var s := minf(size.x / VW, size.y / VH)
	stage_root.scale = Vector2(s, s)
	stage_root.position = Vector2((size.x - VW * s) * 0.5, (size.y - VH * s) * 0.5)


func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)


func _process(delta: float) -> void:
	# Медленный наезд камеры внутри показанных панелей (Ken Burns): uv чуть сжимается к центру (кораблю — на последней).
	for p in panels:
		if p.shown and p.zoom:
			p.age += delta
			_set_uv(p, 1.0 + minf(p.age, 16.0) * (0.012 if p.data.get("role", "") == "ship" else 0.004))


func _set_uv(p: Dictionary, k: float) -> void:
	var poly: PackedVector2Array = p.poly
	var bb: Rect2 = p.bbox
	var ts: Vector2 = p.tex_size
	var c := bb.get_center()
	if p.data.has("focus"):
		c = bb.position + Vector2(p.data.focus[0], p.data.focus[1]) * bb.size
	var uv := PackedVector2Array()
	for v in poly:
		var u := c + (v - c) / k
		uv.append((u - bb.position) / bb.size * ts)
	p.node.uv = uv


# --- Страницы ---

func _next_page() -> void:
	if busy:
		return
	busy = true
	var first := page_idx < 0
	if not first:
		await _wipe(true)
	page_idx += 1
	if page_idx >= layout.pages.size():
		busy = false
		await _end()
		return
	_build_page(layout.pages[page_idx])
	if not first:
		await _wipe(false)
	busy = false
	await _show_next()


func _build_page(page: Dictionary) -> void:
	if page_node:
		page_node.queue_free()
	panels.clear()
	shown = 0
	star_done = false
	page_node = Node2D.new()
	stage_root.add_child(page_node)
	stage_root.move_child(page_node, 0)
	var paper := Polygon2D.new()
	paper.polygon = PackedVector2Array([Vector2(0, 0), Vector2(VW, 0), Vector2(VW, VH), Vector2(0, VH)])
	paper.color = PAPER
	if page.kind == "panels":
		paper.color = PAPER
	if page.kind == "star":
		paper.color = Color("0a1020")
	elif page.kind == "ship":
		paper.color = Color("0b0b0e")
	page_node.add_child(paper)
	hint.color = LIME
	for pd in page.panels:
		var poly := PackedVector2Array()
		for v in pd.poly:
			poly.append(Vector2(v[0], v[1]))
		var bb := Rect2(pd.bbox[0], pd.bbox[1], pd.bbox[2], pd.bbox[3])
		var holder := Node2D.new()
		holder.modulate.a = 0.0
		page_node.add_child(holder)
		# Мягкая тень, текстура и рамка в стиле окон игры: тёмный кант, лаймовая кайма, светлая и тёмная линии, листья в углах.
		for k in 3:
			var sh := Polygon2D.new()
			sh.polygon = poly
			sh.color = Color(0, 0, 0, 0.2)
			sh.position = Vector2(6 + k * 5, 8 + k * 5)
			holder.add_child(sh)
		var tex: Texture2D = textures[pd.tex]
		var img := Polygon2D.new()
		img.polygon = poly
		img.texture = tex
		holder.add_child(img)
		var entry := {"node": img, "holder": holder, "poly": poly, "bbox": bb, "tex_size": Vector2(tex.get_size()),
			"zoom": pd.get("role", "") != "night", "age": 0.0, "shown": false, "data": pd}
		_set_uv(entry, 1.0)
		_frame(holder, poly, page.panels.find(pd) == 0 and page.kind == "panels")
		panels.append(entry)


## Рамка панели: тёмный кант, лаймовая кайма окон игры, светлая подсветка, тёмная внутренняя линия и угловые листья.
func _frame(holder: Node2D, poly: PackedVector2Array, with_vine: bool, thin := false) -> void:
	# [сдвиг внутрь, толщина, цвет]
	var layers := [[0.0, 17.0, INK], [0.0, 12.0, LIME], [2.5, 2.5, LIME_HI], [6.5, 3.0, LIME_DARK], [9.0, 2.0, Color(0, 0, 0, 0.55)]]
	if thin:  # врезки: рамка вдвое тоньше
		layers = [[0.0, 9.0, INK], [0.0, 6.0, LIME], [1.5, 1.5, LIME_HI]]
	for l in layers:
		var ln := Line2D.new()
		ln.points = _inset_poly(poly, l[0]) if l[0] > 0.0 else poly
		ln.closed = true
		ln.width = l[1]
		ln.default_color = l[2]
		ln.joint_mode = Line2D.LINE_JOINT_SHARP
		holder.add_child(ln)
	if leaf_tex == null or thin:
		return
	var n := poly.size()
	var c := Vector2.ZERO
	for v in poly:
		c += v
	c /= n
	# верхний левый угол — лиана с цветком, остальные — лист; вращение по биссектрисе угла
	var tl := 0
	for i in n:
		if poly[i].x + poly[i].y < poly[tl].x + poly[tl].y:
			tl = i
	for i in n:
		var v: Vector2 = poly[i]
		var e1 := (poly[(i + 1) % n] - v).normalized()
		var e2 := (poly[(i + n - 1) % n] - v).normalized()
		var bis := (e1 + e2).normalized()
		var spr := Sprite2D.new()
		var vine := with_vine and i == tl and vine_tex != null
		spr.texture = vine_tex if vine else leaf_tex
		spr.scale = Vector2.ONE * (0.85 if vine else 0.72)
		var rest := Vector2(1, 1).normalized() if vine else Vector2(-1, -1).normalized()
		spr.rotation = bis.angle() - rest.angle()
		spr.position = v + bis * (17.0 if not vine else 28.0)
		spr.z_index = 1
		holder.add_child(spr)


## Многоугольник, сдвинутый внутрь на d — светлая линия внутри чёрной рамки.
func _inset_poly(poly: PackedVector2Array, d: float) -> PackedVector2Array:
	var c := Vector2.ZERO
	for v in poly:
		c += v
	c /= poly.size()
	var out := PackedVector2Array()
	for v in poly:
		out.append(v + (c - v).normalized() * d)
	return out


## Диагональная шторка между страницами: чёрная полоса наезжает слева направо (cover) и уезжает (reveal).
func _wipe(cover: bool) -> void:
	wipe.visible = true
	var band := 240.0
	var t := create_tween()
	t.set_trans(Tween.TRANS_SINE).set_ease(Tween.EASE_IN_OUT)
	t.tween_method(func(x: float) -> void:
		var edge := lerpf(-band, VW + band * 2, x)
		if cover:
			wipe.polygon = PackedVector2Array([Vector2(-600, 0), Vector2(edge, 0), Vector2(edge - 240, VH), Vector2(-600, VH)])
		else:
			wipe.polygon = PackedVector2Array([Vector2(edge, 0), Vector2(VW + 600, 0), Vector2(VW + 600, VH), Vector2(edge - 240, VH)])
	, 0.0, 1.0, 0.5)
	await t.finished
	if not cover:
		wipe.visible = false


# --- Панели ---

func _show_next() -> void:
	var page: Dictionary = layout.pages[page_idx]
	if page.kind == "star":
		await _play_star()
		return
	if shown >= panels.size():
		return
	await _reveal(shown)
	shown += 1
	hint.visible = true


## Появление панели: выезд вдоль наклона рамки, проявление.
func _reveal(i: int, from := Vector2.ZERO) -> void:
	busy = true
	hint.visible = false
	var p: Dictionary = panels[i]
	var holder: Node2D = p.holder
	var dir := 1.0 if i % 2 == 0 else -1.0
	holder.position = from if from != Vector2.ZERO else Vector2(dir * 260.0, -dir * 50.0)
	holder.modulate.a = 0.0
	p.shown = true
	var t := create_tween().set_parallel(true)
	t.tween_property(holder, "position", Vector2.ZERO, 0.5).set_trans(Tween.TRANS_BACK).set_ease(Tween.EASE_OUT)
	t.tween_property(holder, "modulate:a", 1.0, 0.3)
	await t.finished
	busy = false


func _unhandled_input(event: InputEvent) -> void:
	if finished:
		return
	var go := false
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		go = true
	elif event is InputEventKey and event.pressed and not event.echo:
		match event.keycode:
			KEY_ENTER, KEY_KP_ENTER, KEY_SPACE, KEY_RIGHT:
				go = true
			KEY_ESCAPE:
				_finish()
				return
	if go:
		_advance()


func _advance() -> void:
	if busy or finished or layout.is_empty() or page_idx < 0 or page_idx >= layout.pages.size():
		return
	var page: Dictionary = layout.pages[page_idx]
	if page.kind == "star":
		if star_done:
			await _next_page()
		return
	if shown < panels.size():
		await _show_next()
	else:
		await _next_page()


# --- Страница со звездой ---

func _additive() -> CanvasItemMaterial:
	var m := CanvasItemMaterial.new()
	m.blend_mode = CanvasItemMaterial.BLEND_MODE_ADD
	return m


## Звезда: мягкое свечение, четырёхлучевой крест и яркое ядро. size_px — радиус свечения; размер меняется через set_star_size.
func _make_star(parent: Node, pos: Vector2, size_px: float, rays := true) -> Node2D:
	var root := Node2D.new()
	root.position = pos
	var glow := Sprite2D.new()
	glow.texture = glow_tex
	glow.material = _additive()
	glow.name = "glow"
	root.add_child(glow)
	if rays:
		for ang in [0.0, PI * 0.5]:
			var ray := Line2D.new()
			ray.points = PackedVector2Array([Vector2(-1, 0), Vector2(1, 0)])
			ray.rotation = ang
			ray.material = _additive()
			ray.default_color = Color(0.85, 0.92, 1.0, 0.9)
			ray.name = "ray%d" % int(ang * 10)
			root.add_child(ray)
	var core := Sprite2D.new()
	core.texture = glow_tex
	core.material = _additive()
	core.name = "core"
	root.add_child(core)
	parent.add_child(root)
	_set_star_size(root, size_px)
	return root


func _set_star_size(star: Node2D, size_px: float) -> void:
	star.get_node("glow").scale = Vector2.ONE * size_px / 64.0
	star.get_node("core").scale = Vector2.ONE * size_px / 150.0
	for ang in [0, 15]:
		var ray := star.get_node_or_null("ray%d" % ang) as Line2D
		if ray:
			ray.scale = Vector2.ONE * size_px * 1.5
			ray.width = 0.06


func _star_size_tween(star: Node2D, to: float, time: float) -> Tween:
	var cur: float = star.get_node("glow").scale.x * 64.0
	var t := create_tween()
	t.tween_method(func(v: float) -> void: _set_star_size(star, v), cur, to, time).set_trans(Tween.TRANS_SINE)
	return t


## Врезка «ночи»: рамка со скошенными боками, небо и звезда; возвращает {node, star}.
func _make_inset(parent: Node2D, x: float, y: float, w: float, h: float, night: int) -> Dictionary:
	var lean := 12.0
	var poly := PackedVector2Array([Vector2(x + lean, y), Vector2(x + w, y), Vector2(x + w - lean, y + h), Vector2(x, y + h)])
	var holder := Node2D.new()
	holder.modulate.a = 0.0
	parent.add_child(holder)
	var sh := Polygon2D.new()
	sh.polygon = poly
	sh.color = Color(0, 0, 0, 0.35)
	sh.position = Vector2(5, 6)
	holder.add_child(sh)
	var img := Polygon2D.new()
	img.polygon = poly
	img.texture = sky_tex
	var ts := Vector2(sky_tex.get_size())
	var uv := PackedVector2Array()
	for v in poly:
		uv.append(Vector2((v.x - x) / w, (v.y - y) / h) * ts)
	img.uv = uv
	holder.add_child(img)
	_frame(holder, poly, false, true)
	var at := Vector2(x + lean * 0.5 + (w - lean) * INSET_STAR.x, y + h * INSET_STAR.y)
	var star := _make_star(holder, at, NIGHT_SIZES[night] * 0.01, true)
	if night == 2:  # падающая: хвост к верхнему правому краю
		var tail := Line2D.new()
		tail.points = PackedVector2Array([Vector2.ZERO, Vector2(w * 0.4, -h * 0.22)])
		tail.width = 2.5
		tail.material = _additive()
		var g := Gradient.new()
		g.colors = PackedColorArray([Color(1, 1, 0.92, 0.95), Color(1, 1, 0.92, 0.0)])
		tail.gradient = g
		tail.begin_cap_mode = Line2D.LINE_CAP_ROUND
		star.add_child(tail)
	return {"node": holder, "star": star, "pos": holder.position}


func _play_star() -> void:
	busy = true
	hint.visible = false
	await _reveal(0, Vector2(0, -140))  # кадр целиком: мышь, спящие звери, озеро
	busy = true
	var main: Dictionary = panels[0]
	var bb: Rect2 = main.bbox
	var star := _make_star(main.holder, bb.position + Vector2(main.data.focus[0], main.data.focus[1]) * bb.size, 0.01)
	star.modulate.a = 0.0
	var f0 := create_tween()
	f0.tween_property(star, "modulate:a", 1.0, 0.9)
	_star_size_tween(star, MAIN_SIZES[0] * 0.6, 0.9)
	await get_tree().create_timer(1.3).timeout
	var ins_h := INSET_W * float(sky_tex.get_size().y) / float(sky_tex.get_size().x)
	var x0 := bb.end.x - 40.0 - 3.0 * INSET_W - 2.0 * INSET_GAP
	var y0 := bb.end.y - 28.0 - ins_h
	var insets: Array = []
	var arrows: Array = []
	for k in 3:
		var ix := x0 + k * (INSET_W + INSET_GAP)
		insets.append(_make_inset(main.holder, ix, y0, INSET_W, ins_h, k))
		if k < 2:
			var arrow := Polygon2D.new()
			arrow.polygon = PackedVector2Array([Vector2(0, 0), Vector2(16, 9), Vector2(0, 18)])
			arrow.color = Color(1, 1, 1, 0.9)
			arrow.position = Vector2(ix + INSET_W + INSET_GAP * 0.5 - 8.0, y0 + ins_h * 0.5 - 9.0)
			arrow.modulate.a = 0.0
			main.holder.add_child(arrow)
			arrows.append(arrow)
	# Три «ночи»: врезка выезжает снизу, звезда в ней и в большом кадре становится ярче.
	for k in 3:
		var ins: Dictionary = insets[k]
		var node: Node2D = ins.node
		var st := create_tween().set_parallel(true)
		node.position = Vector2(0, 90)
		st.tween_property(node, "position", Vector2.ZERO, 0.5).set_trans(Tween.TRANS_BACK).set_ease(Tween.EASE_OUT)
		st.tween_property(node, "modulate:a", 1.0, 0.35)
		if k > 0:
			create_tween().tween_property(arrows[k - 1], "modulate:a", 1.0, 0.3)
		_star_size_tween(ins.star, NIGHT_SIZES[k], 0.8)
		_star_size_tween(star, MAIN_SIZES[k], 0.9)
		await get_tree().create_timer(1.25).timeout
	await _star_fall(main, star, insets[2].star)
	star_done = true
	busy = false
	hint.visible = true


## Падение: вспышка в третьей врезке и в кадре, звезда уходит по небу вправо-вниз за дальние скалы с хвостом.
func _star_fall(main: Dictionary, star: Node2D, inset_star: Node2D) -> void:
	var bb: Rect2 = main.bbox
	var from := star.position
	var to := bb.position + FALL_TO * bb.size
	var trail := Line2D.new()
	trail.width = 8.0
	trail.material = _additive()
	var grad := Gradient.new()
	grad.colors = PackedColorArray([Color(1, 1, 0.9, 0.0), Color(1, 0.95, 0.8, 0.95)])
	trail.gradient = grad
	trail.begin_cap_mode = Line2D.LINE_CAP_ROUND
	trail.end_cap_mode = Line2D.LINE_CAP_ROUND
	main.holder.add_child(trail)
	_star_size_tween(inset_star, NIGHT_SIZES[2] * 1.9, 0.2)
	_star_size_tween(star, MAIN_SIZES[2] * 1.8, 0.25)
	await get_tree().create_timer(0.35).timeout
	_star_size_tween(inset_star, NIGHT_SIZES[2], 0.9)
	# при падении лучи-«плюс» гаснут, остаётся яркая точка с хвостом
	for ch in star.get_children():
		if ch is Line2D:
			create_tween().tween_property(ch, "modulate:a", 0.0, 0.5)
	_star_size_tween(star, MAIN_SIZES[2] * 0.8, 0.6)
	var t := create_tween()
	t.set_trans(Tween.TRANS_QUAD).set_ease(Tween.EASE_IN)
	t.tween_method(func(x: float) -> void:
		var pos := from.lerp(to, x)
		star.position = pos
		trail.points = PackedVector2Array([from.lerp(to, maxf(0.0, x - 0.5)), pos])
		var a := 1.0 - maxf(0.0, (x - 0.85) / 0.15)
		star.modulate.a = a
		trail.modulate.a = a
	, 0.0, 1.0, 1.5)
	await t.finished
	trail.queue_free()
	await get_tree().create_timer(0.8).timeout


# --- Финал ---

func _end() -> void:
	finished = true
	var t := create_tween()
	t.tween_property(fade, "modulate:a", 1.0, 1.2)
	await t.finished
	await get_tree().create_timer(0.6).timeout
	_finish()


func _finish() -> void:
	Session.to_menu()


## Проверка: сам «кликает» через каждые 1.6 с до конца (--call=debug_auto вместе с --scene-shot, сюжет запускается здесь).
func debug_auto() -> void:
	_next_page.call_deferred()
	while not finished:
		await get_tree().create_timer(1.6).timeout
		_advance()


## Для снимков (--call): страница сразу, без анимаций. "n/k" — номер страницы с 0 и сколько панелей открыть;
## "n/play" — для страницы со звездой проиграть анимацию вживую.
func debug_page(spec: String) -> void:
	var a := spec.split("/")
	var n := int(a[0])
	var k := int(a[1]) if a.size() > 1 and a[1].is_valid_int() else 9
	busy = true
	page_idx = n
	_build_page(layout.pages[n])
	if a.size() > 1 and a[1] == "play":
		busy = false
		_play_star()
		return
	for i in mini(k, panels.size()):
		panels[i].holder.modulate.a = 1.0
		panels[i].shown = true
