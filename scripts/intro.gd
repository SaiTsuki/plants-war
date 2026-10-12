extends Control
## Сюжетное интро новой игры (IntroScene): 7 картинок intro…intro7 с подписями intro_1…intro_7,
## NEXT — дальше, CLOSE — пропустить. В конце вопрос tutorial_start (IntroScene::PopupMethod):
## да — обучение, нет — стартовые предметы и карта мира.

const UiView := preload("res://scripts/ui_view.gd")
const PAGES := 7

var game := PWGame.new()
var models := PWModels.new()
var top: UiView
var bottom: UiView
var popup: UiView
var page := 0


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var dir := Session.data_dir()
	if not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры: " + game.error())
		return
	game.load_progress(Session.save_path())
	bottom = _make("intro_bottom_ui")
	top = _make("intro_top_ui")
	popup = _make("popup_ui")
	popup.visible = false
	for v in [top, bottom]:
		v.pressed.connect(_on_button)
	popup.pressed.connect(_on_popup)
	Session.play_music(self, "intro.mp3")
	_set_page(1)


func _make(layout: String) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	add_child(v)
	return v


## IntroScene::SetStep: картинка "intro" / "intro%d" и подпись intro_%d.
func _set_page(n: int) -> void:
	page = n
	bottom.set_movie("intro", "intro" if n == 1 else "intro%d" % n)
	bottom.set_text("comment", game.text("intro_%d" % n))


func _on_button(name: String) -> void:
	Session.play_sound(self, "interface_button")
	match name:
		"next":
			if page < PAGES:
				_set_page(page + 1)
			else:
				_ask_tutorial()
		"close":
			_ask_tutorial()


func _ask_tutorial() -> void:
	popup.show_popup(game.text("tutorial_start"), true)


func _on_popup(name: String) -> void:
	popup.visible = false
	Session.play_sound(self, "interface_button")
	if name == "ok":
		Session.start_tutorial(game)
	else:
		# Отказ от обучения: стартовые предметы.
		for it in [[1, 2], [2, 2], [3, 3], [5, 5]]:
			game.add_item(it[0], it[1])
		game.save_progress(Session.save_path())
		Session.to_worldmap()


func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT and bottom:
		var views: Array = [popup] if popup.visible else [top, bottom]
		for v: UiView in views:
			if (v.press(event.position) if event.pressed else v.release(event.position)):
				break


func _unhandled_input(event: InputEvent) -> void:
	if not (event is InputEventKey and event.pressed and not event.echo) or bottom == null:
		return
	match event.keycode:
		KEY_ENTER, KEY_KP_ENTER, KEY_SPACE, KEY_RIGHT:
			_on_popup("ok") if popup.visible else _on_button("next")
		KEY_ESCAPE:
			_on_popup("cancel") if popup.visible else _on_button("close")
