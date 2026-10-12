extends SceneTree
## Аудит текстов раскладок UI: влезает ли каждая надпись в свою кнопку/плашку и не налезают ли надписи друг на друга.
## Запуск: godot --headless --path . -s tools/text_audit.gd [-- --verbose]
## Размер текста считается тем же шрифтом и по тем же правилам, что UiView._draw_text (кегль = round(size·s), s — масштаб
## раскладки: высота окна / 480 / zoom). Прямоугольники — в единицах раскладки (делим на s), проверка — для набора s.
##
## Доказательство «не вылезает»: для каждого поля берётся ХУДШАЯ строка из множества возможных (значение по умолчанию,
## литералы из scripts/, все строки string_table нужного класса, числа максимальной разрядности — цифры берутся
## самые широкие), и для неё проверяется вложенность в контейнер при каждом s. Ширина строки монотонна по числу цифр,
## поэтому по предельной разрядности N (печатается) гарантировано: значения < 10^N помещаются.

const UiView := preload("res://scripts/ui_view.gd")
const SCALES := [0.9375, 1.0, 1.40625, 1.5, 1.875, 2.25, 3.0, 4.5]  # 720p/1080p/1440p/2160p, с zoom 1.6 и без
const EPS := 0.5  # допуск, px раскладки (округление кегля)
const COL_HALF := 160.0

## «раскладка:поле» -> классы строк string_table (префикс id), которые код туда подставляет.
## Суффикс "+ x99" — к названию добавляется количество (complete_ui).
const POP := ["no_gold", "no_leaf", "no_stat", "hero_unlock", "unlock_success", "unit_unlock", "unit_point_full", "unit_tray_full",
	"skill_unlock", "skill_tray_full", "skill_alreay_mount", "error_skill_up", "error_use_item", "game_start", "unit_over",
	"out_map", "restart", "shop_", "starpoint_", "return_", "random_reward"]
const GUIDE := ["hero_comment", "char_comment", "skill_comment", "active_comment", "passive_comment", "item_comment",
	"active_skill_info", "passive_skill_info", "shop_sp", "shop_select_item"]
const POOLS := {
	"achievement_bar_ui:name_txt": ["ach_"], "achievement_list_ui:name_txt": ["ach_"], "achievement_list_ui:comment_txt": ["ach_info_"],
	"achievement_stats_ui:name_txt": ["ach_"],
	"complete_ui:comment_txt": ["no_reward", "item_name_+ x99"],
	"guide_cell_ui:txt": ["tip_", "skill_info_", "item_info_"],
	"hero_info_ui:name_txt": ["unit_name_"], "hero_info_ui:comment_txt": ["hero_info_", "unit_info_"],
	"hero_regen_ui:regen_txt": ["hero_die"], "hero_regen_ui:rebirth_txt": ["item_name_"],
	"hero_ui:name_txt": ["unit_name_"],
	"infinity_stage_ui:tip_txt": ["infinity_info"], "infinity_stage_ui:score_txt": ["infinity_title"],
	"inven_ui:guide_txt": ["inventory_comment"], "inven_ui:name_txt": ["item_name_"], "inven_ui:comment_txt": ["item_info_"],
	"loading_ui:tip": ["tip_"],
	"popup_ui:txt": POP,
	"setting_bottom_ui:guide_txt": GUIDE, "setting_bottom_ui:name_txt": ["unit_name_", "skill_name_", "item_name_"],
	"setting_bottom_ui:comment_txt": ["unit_info_", "skill_info_", "item_info_"],
	"setting_popup2_ui:name_txt": ["unit_name_"], "setting_popup2_ui:comment_txt": ["hero_info_", "unit_info_"],
	"setting_popup3_ui:name_txt": ["item_name_"], "setting_popup3_ui:comment_txt": ["item_info_"],
	"setting_popup4_ui:txt": ["plantspoint_this"], "setting_popup4_ui:txt2": ["plantspoint_all"], "setting_popup4_ui:info": ["plantspoint_info"],
	"setting_popup_ui:name": ["unit_name_", "skill_name_"], "setting_popup_ui:comment_txt": ["unit_info_", "skill_info_"],
	"shop_sel_ui:name_txt": ["item_name_"], "shop_sel_ui:comment_txt": ["item_info_", "leaf_shop_"],
	"skill_guide_ui:skill1_name": ["skill_name_"], "skill_guide_ui:skill2_name": ["skill_name_"],
	"skill_guide_ui:skill3_name": ["skill_name_"], "skill_guide_ui:skill4_name": ["skill_name_"],
	"skill_guide_ui:skill1_comment": ["skill_info_"], "skill_guide_ui:skill2_comment": ["skill_info_"],
	"skill_guide_ui:skill3_comment": ["skill_info_"], "skill_guide_ui:skill4_comment": ["skill_info_"],
	"tutorial_ui:txt": ["tutorial_"], "intro_bottom_ui:comment": ["intro_"],
	"wave_ui:txt": ["wave"],
}
## Числовые поля: шаблон ("D" — разряд). Для них печатается предельная разрядность.
const NUMERIC := {
	"gold_num": "D", "leaf_num": "D", "sp_num": "D", "slot_num": "D", "num": "D", "score_num": "D",
	"point_num": "D P", "item_num": "xD", "level_num": "LV D", "level": "LV D", "hp_num": "D/D", "mp_num": "D/D",
	"die_num": "D Die", "kill_num": "D Kill", "once_num": "D", "once_gold_num": "D", "infinity_num": "D",
	"infinity_leaf_num": "D", "slot_supply_num": "xD", "total_num": "D", "standby_num": "D / D+D",
	"regen_time": "D", "achievement_num": "D", "num_txt": "D", "area_num": "D", "total": "D / D", "page": "D/D",
}
## Сколько цифр поле обязано вмещать (по умолчанию 4): деньги/очки до 99 999 999, счётчики — 3 и т.д.
const REQ := {"gold_num": 8, "leaf_num": 8, "point_num": 8, "score_num": 8, "slot_num": 5, "sp_num": 3, "num": 3, "item_num": 3,
	"level_num": 3, "level": 3, "hp_num": 4, "mp_num": 4, "standby_num": 3, "once_num": 3, "infinity_num": 3, "total_num": 3,
	"area_num": 2, "regen_time": 3, "achievement_num": 2, "num_txt": 4, "once_gold_num": 4, "infinity_leaf_num": 4,
	"slot_supply_num": 2, "total": 3, "page": 3}
## Литералы, которые scripts/ ставят в поля (set_text("поле", "литерал")).
const LITERALS := {
	"map_top_ui:normal": ["NORMAL : 100"], "map_top_ui:hard": ["HARD : 100"], "map_top_ui:hell": ["HELL : 100"],
	"map_bottom_ui:stage_name": ["STAGE 100"], "complete_ui:time_num": ["00 : 00 : 00"], "infinity_ui:time_num": ["00 : 00 : 00"],
	"skill_msg_ui:txt": ["TAP TO THE ENEMY OR TILE"], "achievement_bar_ui:title_txt": ["Achievement Unlocked"],
	"main_ui:version": ["Plants War — PC port"], "main_android_ui:version": ["Plants War — PC port"],
	"setting_popup_ui:info": ["ACTIVE", "PASSIVE"], "credit_ui:cscode": ["-"],
	"setting_bottom_ui:name_txt": ["Hero Resurrection Scroll  x99", "Berserker Master  (5)"],
}
## max_h, которые задают сцены (scripts/): единственный источник — эти же числа в коде сцен.
const SCENE_MAX_H := {"setting_bottom_ui:comment_txt": 29.0, "guide_cell_ui:txt": 60.0, "setting_popup_ui:comment_txt": 52.0}
const SCENE_POS := {"setting_popup_ui:comment_txt": Vector2(33, -2)}  # scripts/info_popups.gd: COMMENT_POS
const SCENE_WIDTH := {"setting_popup_ui:comment_txt": 190.0}  # COMMENT_WIDTH

var models := PWModels.new()
var game := PWGame.new()
var strings := {}  # id -> англ. текст
var verbose := false
var bad := 0
var _seen := {}
var warn := 0


func _init() -> void:
	verbose = "--verbose" in OS.get_cmdline_user_args()
	var dir := ProjectSettings.globalize_path("res://data")
	if not models.load(dir) or not game.load(dir):
		push_error("нет data/")
		quit(2)
		return
	_load_strings(dir + "/Data/string_table.xml")
	var names := _layout_names(dir)
	for n in names:
		_audit(n)
	print("\nИТОГО: ошибок %d, предупреждений %d, раскладок %d" % [bad, warn, names.size()])
	quit(1 if bad > 0 else 0)


func _load_strings(path: String) -> void:
	var p := XMLParser.new()
	p.open(path)
	while p.read() == OK:
		if p.get_node_type() == XMLParser.NODE_ELEMENT and p.get_node_name() == "string":
			strings[p.get_named_attribute_value_safe("id")] = p.get_named_attribute_value_safe("str_eng")


func _layout_names(dir: String) -> Array:
	var out := []
	var d := DirAccess.open(dir)
	for f in d.get_files():
		if not f.ends_with("_resourcelist.xml"):
			continue
		var p := XMLParser.new()
		p.open(dir + "/" + f)
		while p.read() == OK:
			if p.get_node_type() == XMLParser.NODE_ELEMENT and p.get_node_name() == "ui":
				var n := p.get_named_attribute_value_safe("name")
				if n != "" and n not in out:
					out.append(n)
	out.sort()
	return out


func _pool(key: String) -> Array:
	var out := []
	for pre: String in POOLS.get(key, []):
		var suffix := ""
		if "+" in pre:
			suffix = pre.get_slice("+", 1)
			pre = pre.get_slice("+", 0)
		for id in strings:
			if str(id).begins_with(pre) and (pre != "ach_" or not str(id).begins_with("ach_info")):
				out.append(str(strings[id]) + suffix)
	return out


func _candidates(layout: String, e: Dictionary) -> Array:
	var out := []
	var d := str(e.text)
	if d != "":
		out.append(d)
	out.append_array(LITERALS.get(layout + ":" + str(e.name), []))
	out.append_array(_pool(layout + ":" + str(e.name)))
	return out


## Размер надписи в px раскладки при масштабе s — то же, что делает UiView._draw_text, включая ужатие кегля
## переносимого текста до бюджета высоты (max_h сцены / fit_h контейнера) и не ниже UiView.MIN_FONT.
func _measure(ui: Control, e: Dictionary, text: String, s: float) -> Vector2:
	if bool(e.system_font) or ui.font.is_empty():
		var fnt: Font = ui._bold_font if bool(e.bold) else ThemeDB.fallback_font
		var fs := maxi(1, int(round(float(e.size) * UiView.TEXT_K * s)))
		var w := float(e.get("width", 0)) * s
		var sz := fnt.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs)
		if w > 0.0 and sz.x > w:
			sz = ui.fit_wrapped(e, text, s).size
		return sz / s
	var glyphs: PackedInt32Array = ui.font.glyphs
	var wd := 0.0
	for ch in text:
		var gi := ch.unicode_at(0) - 32
		if gi >= 0 and gi * 4 < glyphs.size():
			wd += glyphs[gi * 4 + 2] + int(ui.font.spacing)
	return Vector2(wd, float(ui.font.height))


func _rect_of(e: Dictionary, sz: Vector2) -> Rect2:
	var at: Vector2 = e.pos
	match str(e.align):
		"center":
			at.x -= sz.x * 0.5
		"right":
			at.x -= sz.x
	if str(e.valign) == "middle":
		at.y -= sz.y * 0.5
	return Rect2(at, sz)


## Прямоугольник ролика в координатах раскладки (объединение частей кадра 0).
func _movie_rect(ani: String, movie: String, pos: Vector2) -> Rect2:
	if movie == "":
		return Rect2()
	var info: Dictionary = models.ani_movie_info(ani, movie)
	if info.is_empty():
		return Rect2()
	var tex: Array = info.textures
	var f: PackedFloat32Array = models.ani_movie_frame(ani, movie, 0)
	var r := Rect2()
	var first := true
	for i in f.size() / 7:
		var k := i * 7
		var ti := int(f[k])
		if ti >= tex.size() or tex[ti] == null or f[k + 6] <= 0.01:
			continue
		var sz: Vector2 = tex[ti].get_size() * Vector2(f[k + 3], f[k + 4])
		var pr := Rect2(pos + Vector2(f[k + 1], f[k + 2]) - sz * 0.5, sz)
		r = pr if first else r.merge(pr)
		first = false
	return r


func _audit(layout: String) -> void:
	var ui: Control = UiView.new()
	if not ui.setup(models, layout):
		ui.free()
		return
	for k: String in SCENE_POS:
		if k.begins_with(layout + ":") and ui.by_name.has(k.get_slice(":", 1)):
			ui.by_name[k.get_slice(":", 1)]["pos"] = SCENE_POS[k]
	for k: String in SCENE_WIDTH:
		if k.begins_with(layout + ":") and ui.by_name.has(k.get_slice(":", 1)):
			ui.by_name[k.get_slice(":", 1)]["width"] = SCENE_WIDTH[k]
	for k: String in SCENE_MAX_H:
		if k.begins_with(layout + ":") and ui.by_name.has(k.get_slice(":", 1)):
			ui.by_name[k.get_slice(":", 1)]["max_h"] = SCENE_MAX_H[k]
	var texts := []
	for e in ui.items:
		if e.kind == "text":
			texts.append(e)
	var lines := []
	var worst := {}  # имя поля -> {rect, text, s}
	for e in texts:
		var cands := _candidates(layout, e)
		var numeric: String = NUMERIC.get(str(e.name), "")
		if numeric != "":
			cands.clear()
		var nm := str(e.name)
		var anchor: Vector2 = e.pos
		var cont := _cont(ui, layout, e)
		for s: float in SCALES:
			var wr := Rect2()
			var wt := ""
			for t: String in cands:
				var r := _rect_of(e, _measure(ui, e, t, s))
				if wt == "" or r.size.x * r.size.y > wr.size.x * wr.size.y:
					wr = r
					wt = t
			if numeric != "":
				var nd := _max_digits(ui, e, numeric, s, cont)
				lines.append("  [%s] %-18s s=%.2f: поля влезают до %d цифр%s" % [layout, nm, s, nd, "" if not verbose else " (контейнер %s)" % [cont.get("name", "—")]])
				var need: int = REQ.get(nm, 4)
				if nd < need:
					_fail(lines, layout, nm, "числовое поле вмещает %d цифр при s=%.2f, нужно %d" % [nd, s, need], true)
				continue
			if wt == "":
				continue
			if not worst.has(nm) or wr.size.x > worst[nm].rect.size.x:
				worst[nm] = {"rect": wr, "text": wt, "s": s}
			# 1) внутри контейнера
			if not cont.is_empty():
				var cr: Rect2 = cont.rect
				if not _inside(wr, cr):
					_fail(lines, layout, nm, "«%s» s=%.2f: %s не влезает в %s «%s» %s" % [wt.left(40).replace("\n", "⏎"), s, wr, cont.kind, cont.name, cr], _hard(e, wr, cr))
			# 2) колонка 320
			if wr.position.x < -COL_HALF - EPS or wr.end.x > COL_HALF + EPS:
				if not ui.edge_x:
					_fail(lines, layout, nm, "«%s» s=%.2f: выходит за колонку 320 px: %s" % [wt.left(40).replace("\n", "⏎"), s, wr], false)
	# 3) попарные пересечения худших прямоугольников
	var keys := worst.keys()
	for i in keys.size():
		for j in range(i + 1, keys.size()):
			var a: Dictionary = _find(texts, keys[i])
			var b: Dictionary = _find(texts, keys[j])
			if (a.pos - b.pos).length() < 0.5:
				continue  # запасной вариант того же поля (normal_txt / normal2_txt)
			if str(a.align) == "" or not (bool(a.enable) and bool(b.enable)):
				pass
			if _exclusive(layout, keys[i], keys[j]):
				continue
			var ra: Rect2 = _ink(worst[keys[i]].rect)
			var rb: Rect2 = _ink(worst[keys[j]].rect)
			var inter := ra.intersection(rb)
			if inter.has_area() and inter.size.x > 1.0 and inter.size.y > 1.0:
				_fail(lines, layout, "%s × %s" % [keys[i], keys[j]], "пересечение %s: «%s» %s и «%s» %s" % [inter.size, str(worst[keys[i]].text).left(30), ra, str(worst[keys[j]].text).left(30), rb], false)
	if verbose:
		for l in lines:
			print(l)
	elif lines.size() > 0:
		for l in lines:
			if l.begins_with("!") or l.begins_with("?"):
				print(l)
	ui.free()


## Чернила занимают ~70 % высоты строки (подъём/спуск шрифта): рамки строк, стоящих вплотную, не считаются наложением.
func _ink(r: Rect2) -> Rect2:
	return r.grow_individual(0, -r.size.y * 0.15, 0, -r.size.y * 0.15) if r.size.y > 0.0 else r


## Поля, которые сцена никогда не показывает вместе (режимы окна): код scripts/ — show_item/visible.
const EXCLUSIVE := {
	"inven_ui": [["guide_txt", "name_txt"], ["guide_txt", "comment_txt"], ["use_txt", "use_off_txt"]],
	"setting_bottom_ui": [["guide_txt", "name_txt"], ["guide_txt", "comment_txt"], ["next_txt", "start_txt"]],
	"setting_popup_ui": [["close_txt", "ok_txt"], ["close_txt", "cancel_txt"]],
	"hero_regen_ui": [["rebirth_txt", "buy"]],
	"popup_ui": [["ok_txt", "ok2_txt"], ["cancel_txt", "ok2_txt"]],
	"credit_ui": [["txt4_1", "txt4_1_kr"], ["txt4_2", "txt4_1_kr"], ["txt4_2", "txt4_2_kr"], ["txt_cscode", "txt_cscode_kr"],
		["txt_cscode", "cscode_kr"], ["txt5_1", "txt_cscode_kr"], ["txt5_2", "cscode_kr"], ["txt_cscode_kr", "cscode_kr"],
		["txt4_1", "txt4_2_kr"], ["txt_cscode", "cscode"]],
}


func _exclusive(layout: String, a: String, b: String) -> bool:
	for pr: Array in EXCLUSIVE.get(layout, []):
		if (pr[0] == a and pr[1] == b) or (pr[0] == b and pr[1] == a):
			return true
	return false


func _find(texts: Array, name: String) -> Dictionary:
	for e in texts:
		if str(e.name) == name:
			return e
	return {}


func _fail(lines: Array, layout: String, what: String, msg: String, hard: bool) -> void:
	# Один и тот же отказ на разных масштабах печатаем один раз (ключ — без «s=…»).
	var key := layout + what + (msg.substr(0, msg.find("s=")) if "s=" in msg else msg).left(60)
	if _seen.has(key):
		return
	_seen[key] = true
	if hard:
		bad += 1
		lines.append("! [%s] %s: %s" % [layout, what, msg])
	else:
		warn += 1
		lines.append("? [%s] %s: %s" % [layout, what, msg])


## Нарушение «жёсткое», если надпись однострочная (её ширина не управляется переносом) — это кнопки и заголовки.
func _hard(e: Dictionary, wr: Rect2, cr: Rect2) -> bool:
	return float(e.get("width", 0)) <= 0.0 or wr.size.y > cr.size.y + EPS


func _inside(r: Rect2, c: Rect2) -> bool:
	return r.position.x >= c.position.x - EPS and r.end.x <= c.end.x + EPS \
		and r.position.y >= c.position.y - EPS and r.end.y <= c.end.y + EPS


## Ячейки-повторы (IconSlideBar): надпись не должна заходить в соседнюю ячейку — шаг в px раскладки (по setting.gd/hero.gd).
const CELLS := {"setting_sel_ui": 50.0, "hero_sel_ui": 50.0}
## Задуманное оригиналом: надпись у края области нажатия (область — только для касаний, рисунок кнопки шире).
const EXEMPT := {"ingame_bottom_ui:attack_txt": "центр надписи сдвинут на 12 px от центра области нажатия, рисунок кнопки шире (пиксели оригинала)"}


## Где надпись обязана уместиться. Центрированная однострочная подпись — в плашку/кнопку, в чьём центре она стоит;
## подпись слева/справа (цена под слотом, счётчик в углу) — в ячейку-повтор или колонку 320 px.
func _cont(ui: Control, layout: String, e: Dictionary) -> Dictionary:
	if EXEMPT.has(layout + ":" + str(e.name)):
		return {}
	if float(e.get("width", 0)) > 0.0:
		return {}  # абзац: бюджет высоты (fit_h/max_h) в fit_wrapped
	if CELLS.has(layout):
		var pitch: float = CELLS[layout]
		return {"rect": Rect2(-21.0, -1000.0, pitch, 2000.0), "kind": "ячейка", "name": "шаг %d" % int(pitch)}
	if str(e.align) != "center":
		return {}
	var r: Rect2 = ui.container_of(e)
	if not r.has_area():
		return {}
	var c := r.get_center()
	if absf(e.pos.x - c.x) > 0.2 * r.size.x + 2.0 or absf(e.pos.y - c.y) > 0.35 * r.size.y + 2.0:
		return {}  # подпись у края/над плашкой — плашка ей не контейнер
	return {"rect": r, "kind": "плашка", "name": "%s" % r}


## Наибольшее число цифр, при котором надпись по шаблону ещё внутри контейнера (или колонки 320).
func _max_digits(ui: Control, e: Dictionary, tpl: String, s: float, cont: Dictionary) -> int:
	var digit := "0"
	var fnt: Font = ui._bold_font if bool(e.bold) else ThemeDB.fallback_font
	var fs := maxi(1, int(round(float(e.size) * UiView.TEXT_K * s)))
	var wide := 0.0
	for ch in "0123456789":
		var w := fnt.get_string_size(ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x
		if w > wide:
			wide = w
			digit = ch
	var lim: Rect2 = cont.rect if not cont.is_empty() else Rect2(-COL_HALF, -1000, COL_HALF * 2, 2000)
	var n := 0
	for k in range(1, 16):
		var t := tpl.replace("D", digit.repeat(k))
		var r := _rect_of(e, _measure(ui, e, t, s))
		if r.position.x < lim.position.x - EPS or r.end.x > lim.end.x + EPS:
			break
		n = k
	return n
