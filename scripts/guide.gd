extends Control
## Справка (GuideScene): карточки guide_cell_ui с картинками обучения Image/Tutorial/imgN.wa2 и подписями
## tutorial_N, листаются по одной (IconSlideBar, ячейка 320 px) свайпом и стрелками; BACK — в меню.

const UiView := preload("res://scripts/ui_view.gd")
const VW := 320.0
const VH := 480.0
## GuideScene::GuideScene: номера картинок. 17 («[Caution]») — только для части платформ, не переносится.
const PAGES := [2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16]

var game := PWGame.new()
var models := PWModels.new()
var ui: UiView
var clip: Control
var cells: Array[UiView] = []
var page := 0
var scroll := 0.0  # px оригинала: page · 320 в покое
var _dragging := false
var _drag := 0.0


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var dir := Session.data_dir()
	if not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры: " + game.error())
		return
	var bg := UiView.new()
	bg.setup_movie(models, "main_ani", "bg_default")
	add_child(bg)
	ui = UiView.new()
	ui.setup(models, "guide_ui")
	add_child(ui)
	clip = Control.new()
	clip.clip_contents = true
	clip.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(clip)
	for n in PAGES:
		models.add_ani("guide_img%d" % n, "Image/Tutorial/img%d.wa2" % n)
		var c := UiView.new()
		c.setup(models, "guide_cell_ui")
		c.set_anchors_preset(Control.PRESET_TOP_LEFT)  # размер и сдвиг задаёт _layout
		c.set_icon("img", "guide_img%d" % n, "#0")
		c.set_text("txt", game.text("tutorial_%d" % n))
		c.by_name.txt["max_h"] = 60.0  # до стрелок страниц (y 157)
		clip.add_child(c)
		cells.append(c)
	ui.pressed.connect(_on_button)
	ui.set_text("guide_txt", "GUIDE")
	ui.set_text("back_txt", "BACK")
	resized.connect(_layout)
	Session.play_music(self, "menu.mp3")
	_set_page(0)
	scroll = 0.0
	_layout()


## Полоса карточек — 320 px по центру экрана (за её краями соседние карточки не видны).
func _layout() -> void:
	if clip == null:
		return
	var s := size.y / VH
	clip.position = Vector2(size.x * 0.5 - VW * 0.5 * s, 0)
	clip.size = Vector2(VW * s, size.y)
	for i in cells.size():
		cells[i].position = -clip.position
		cells[i].size = size
		cells[i].offset = Vector2(i * VW - scroll, 0)
		cells[i].visible = absf(i * VW - scroll) < VW


func _set_page(p: int) -> void:
	page = clampi(p, 0, PAGES.size() - 1)
	ui.set_text("page", "%d/%d" % [page + 1, PAGES.size()])
	ui.show_item("arrow_left", page > 0)
	ui.show_item("arrow_right", page < PAGES.size() - 1)


func _process(delta: float) -> void:
	if not _dragging and cells.size() > 0:
		var target := page * VW
		if absf(scroll - target) > 0.5:
			scroll = lerpf(scroll, target, minf(1.0, delta * 12.0))
			_layout()


func _on_button(name: String) -> void:
	Session.play_sound(self, "interface_button")
	match name:
		"back":
			Session.to_menu()
		"arrow_left":
			_set_page(page - 1)
		"arrow_right":
			_set_page(page + 1)


func _gui_input(event: InputEvent) -> void:
	if ui == null:
		return
	if event is InputEventMouseButton:
		if event.pressed and event.button_index in [MOUSE_BUTTON_WHEEL_UP, MOUSE_BUTTON_WHEEL_LEFT]:
			_set_page(page - 1)
		elif event.pressed and event.button_index in [MOUSE_BUTTON_WHEEL_DOWN, MOUSE_BUTTON_WHEEL_RIGHT]:
			_set_page(page + 1)
		elif event.button_index == MOUSE_BUTTON_LEFT:
			if event.pressed:
				_dragging = not ui.press(event.position)
				_drag = 0.0
			elif _dragging:
				_dragging = false
				# Свайп дальше трети карточки — на соседнюю.
				var d := scroll - page * VW
				_set_page(page + (1 if d > VW / 3.0 else -1 if d < -VW / 3.0 else 0))
			else:
				ui.release(event.position)
	elif event is InputEventMouseMotion and _dragging:
		var d: float = event.relative.x / (size.y / VH)
		scroll = clampf(scroll - d, -VW * 0.3, (PAGES.size() - 1 + 0.3) * VW)
		_layout()


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and ui:
		match event.keycode:
			KEY_LEFT:
				_set_page(page - 1)
			KEY_RIGHT:
				_set_page(page + 1)
			KEY_ESCAPE, KEY_BACKSPACE:
				Session.to_menu()


func _draw() -> void:
	SideFill.draw(self, size, 320.0 * size.y / 480.0)
