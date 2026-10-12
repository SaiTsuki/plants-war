extends Control
## Плашка "Achievement Unlocked" (Achievement::Update, achievement_bar_ui): выезжает сверху на 80 px за 1 с,
## держится 1 с и уезжает за 1 с; открытия идут очередью. Источник — PWGame.take_new_achievements().

const UiView := preload("res://scripts/ui_view.gd")

var game: PWGame
var ui: UiView
var queue: Array[int] = []
var t := -1.0  # мс с начала показа текущей; < 0 — ничего не показываем
var titles := {}


func setup(g: PWGame, m: PWModels) -> void:
	game = g
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	ui = UiView.new()
	if not ui.setup(m, "achievement_bar_ui"):
		ui.free()
		ui = null
		return
	add_child(ui)
	ui.visible = false
	ui.pressed.connect(func(_n: String): t = 2000.0)  # "close" — сразу уезжать
	for a in game.get_achievements():
		titles[int(a.id)] = str(a.title)


## Забрать новые открытия из прогресса.
func poll() -> void:
	for id in game.take_new_achievements():
		queue.append(int(id))


func _process(delta: float) -> void:
	if ui == null:
		return
	if t < 0.0:
		if queue.is_empty():
			ui.visible = false
			return
		var id: int = queue.pop_front()
		t = 0.0
		ui.visible = true
		ui.set_text("title_txt", "Achievement Unlocked")
		ui.set_text("name_txt", str(titles.get(id, "")).strip_edges())
	t += delta * 1000.0
	# Шаги 1–3: въезд 0–1000 мс, пауза до 2000, выезд до 3000.
	var y := 0.0
	if t < 1000.0:
		y = -80.0 + t * 0.08
	elif t < 2000.0:
		y = 0.0
	else:
		y = -(t - 2000.0) * 0.08
	ui.offset = Vector2(0, y)
	if t >= 3000.0:
		t = -1.0


func press(pos: Vector2) -> bool:
	return ui != null and ui.visible and ui.press(pos)


func release(pos: Vector2) -> bool:
	return ui != null and ui.visible and ui.release(pos)
