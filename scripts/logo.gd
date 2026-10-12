extends Control
## Заставки (LogoScene): Gamevil 5 с со звуком логотипа, KOCCA 1 с, Ideabox 2 с, затем меню
## (LogoScene::SetStep/Update). Касание — пропустить заставку (в оригинале ждать; решение порта).

const UiView := preload("res://scripts/ui_view.gd")
const STEPS := [["Default", 5.0], ["logo_kocca", 1.0], ["logo_ideabox", 2.0]]

var models := PWModels.new()
var view: UiView
var step := -1
var left := 0.0


func _ready() -> void:
	if not Session.has_data():
		get_tree().change_scene_to_file.call_deferred("res://scenes/import.tscn")
		return
	set_anchors_preset(Control.PRESET_FULL_RECT)
	# Запуски для проверок (кроме снимка экрана) разбирает меню.
	var own := ["--save=", "--scene-shot=", "--shot-at=", "--call="]
	var args := Array(OS.get_cmdline_user_args())
	if args.any(func(a: String) -> bool: return not own.any(func(k: String) -> bool: return a.begins_with(k))) \
			or not models.load(Session.data_dir()):
		Session.to_menu.call_deferred()
		return
	Session.play_music(self, "gamevil_logo.mp3", false)
	_next()


func _next() -> void:
	step += 1
	if view:
		view.queue_free()
		view = null
	if step >= STEPS.size():
		Session.to_menu()
		return
	view = UiView.new()
	if not view.setup_movie(models, "logo_ani", STEPS[step][0]):
		view.free()
		view = null
	else:
		add_child(view)
	left = STEPS[step][1]


func _process(delta: float) -> void:
	left -= delta
	if left <= 0.0 and step < STEPS.size():
		_next()


func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color.BLACK)


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		_next()


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey and event.pressed and not event.echo:
		_next()
