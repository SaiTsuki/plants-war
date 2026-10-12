extends Control
## Бесконечный режим (InfinityScene): описание infinity_info, лучший счёт, START — бой на stage_000
## (вопрос infinity_start), BACK — в меню. Онлайн-рейтинг (кнопка ranking) не переносится.

const UiView := preload("res://scripts/ui_view.gd")

var game := PWGame.new()
var models := PWModels.new()
var main: UiView
var top: UiView
var bottom: UiView
var popup: UiView


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var dir := Session.data_dir()
	if not game.load(dir) or not models.load(dir):
		push_error("Нет ресурсов игры: " + game.error())
		return
	game.load_progress(Session.save_path())
	main = _make("infinity_stage_ui")
	top = _make("infinity_stage_top_ui")
	bottom = _make("infinity_stage_bottom_ui")
	popup = _make("popup_ui")
	popup.visible = false
	for v in [main, bottom]:
		v.pressed.connect(_on_button)
	popup.pressed.connect(_on_popup)
	main.show_item("ranking", false)
	main.set_text("tip_txt", game.text("infinity_info"))
	main.set_text("score_txt", game.text("infinity_title"))
	main.set_text("score_num", str(int(game.get_progress().get("infinity_best", 0))))
	Session.play_music(self, "menu.mp3")


func _make(layout: String) -> UiView:
	var v := UiView.new()
	v.setup(models, layout)
	add_child(v)
	return v


func _on_button(name: String) -> void:
	Session.play_sound(self, "interface_button")
	match name:
		"start":
			popup.show_popup(game.text("infinity_start"), true)
		"back":
			Session.to_menu()


func _on_popup(name: String) -> void:
	popup.visible = false
	Session.play_sound(self, "interface_button")
	if name == "ok":
		Session.start_infinity()


func _draw() -> void:
	SideFill.draw(self, size, 320.0 * size.y / 480.0)


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.button_index == MOUSE_BUTTON_LEFT and bottom:
		var views: Array = [popup] if popup.visible else [main, bottom]
		for v: UiView in views:
			if (v.press(event.position) if event.pressed else v.release(event.position)):
				break


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo and event.keycode == KEY_ESCAPE:
		_on_popup("cancel") if popup.visible else _on_button("back")
