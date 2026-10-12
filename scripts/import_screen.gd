extends Control
## Первый запуск без ресурсов: выбрать APK Plants War 1.5.0 → распаковать в user://data → логотип.

var label: Label
var button: Button
var dialog: FileDialog


func _ready() -> void:
	set_anchors_preset(Control.PRESET_FULL_RECT)
	var box := VBoxContainer.new()
	box.set_anchors_preset(Control.PRESET_CENTER)
	box.alignment = BoxContainer.ALIGNMENT_CENTER
	box.add_theme_constant_override("separation", 16)
	add_child(box)
	label = Label.new()
	label.text = "Plants War: нужны ресурсы оригинала.\nВыбери APK Plants War 1.5.0 (Android)."
	label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	box.add_child(label)
	button = Button.new()
	button.text = "Выбрать APK…"
	button.pressed.connect(func(): dialog.popup_centered_ratio(0.7))
	box.add_child(button)
	box.grow_horizontal = Control.GROW_DIRECTION_BOTH
	box.grow_vertical = Control.GROW_DIRECTION_BOTH
	dialog = FileDialog.new()
	dialog.file_mode = FileDialog.FILE_MODE_OPEN_FILE
	dialog.access = FileDialog.ACCESS_FILESYSTEM
	dialog.use_native_dialog = true
	dialog.filters = PackedStringArray(["*.apk ; APK"])
	dialog.file_selected.connect(_import)
	add_child(dialog)
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--apk="):
			_import.call_deferred(a.trim_prefix("--apk="))


func _draw() -> void:
	SideFill.draw(self, size, 0.0)


func _import(path: String) -> void:
	button.disabled = true
	label.text = "Распаковка…"
	var n: int = await ApkImport.run(path, get_tree(), func(done: int, total: int):
		label.text = "Распаковка… %d / %d" % [done, total])
	if n < 0:
		label.text = "Не удалось прочитать APK. Нужен Plants War 1.5.0 (Android).\nВыбери другой файл."
		button.disabled = false
		return
	Session.to_logo()
