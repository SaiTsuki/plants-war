class_name SideFill
## Фон боковых полей портретных экранов (оригинал 320×480, на широком мониторе по бокам пусто — свободный параметр порта):
## тёмная лесная заливка с виньеткой и тенью у краёв колонны вместо чёрных полос.

const COL_EDGE := Color(0.03, 0.06, 0.04)
const COL_FAR := Color(0.07, 0.12, 0.07)
const SHADOW_PX := 28.0


## c — рисующий узел; col_w — ширина колонны раскладки на экране (VW * масштаб).
static func draw(c: CanvasItem, size: Vector2, col_w: float) -> void:
	c.draw_rect(Rect2(Vector2.ZERO, size), COL_FAR)
	var side := (size.x - col_w) * 0.5
	if side < 1.0:
		return
	# Градиент: темнее у колонны, светлее к краю окна; полоса из вертикальных линий по 4 px.
	var step := 4.0
	var x := 0.0
	while x < side:
		var k := 1.0 - x / side
		var col := COL_FAR.lerp(COL_EDGE, k * k)
		c.draw_rect(Rect2(x, 0, step, size.y), col)
		c.draw_rect(Rect2(size.x - x - step, 0, step, size.y), col)
		x += step
	# Тень колонны на поля.
	var n := 7
	for i in n:
		var a := 0.28 * (1.0 - float(i) / n)
		var w := SHADOW_PX / n
		c.draw_rect(Rect2(side - SHADOW_PX + i * w, 0, w, size.y), Color(0, 0, 0, a * float(i + 1) / n))
		c.draw_rect(Rect2(size.x - side + SHADOW_PX - (i + 1) * w, 0, w, size.y), Color(0, 0, 0, a * float(i + 1) / n))
