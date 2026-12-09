extends Node2D
## On-screen d-pad and buttons with procedurally generated dark textures (rusted iron and
## scratched bakelite), laid out like the web build's controls. Everything is drawn in
## "CSS pixels" and scaled so the controls keep a comfortable physical size on any phone.

var state := {"l": 0, "r": 0, "u": 0, "d": 0, "a": 0, "b": 0, "p": 0, "tap": 0}
var tap_allowed: Callable = func(_pos: Vector2) -> bool: return false
var on_touch: Callable = func() -> void: pass

var iron: Texture2D
var bake: Texture2D
var font: Font
var k := 0.4                 # logical units per CSS pixel
var sw := 800.0; var sh := 450.0
var fingers := {}            # index -> {"on": "dpad"|"a"|"b"|"p"|"screen", "pos": Vector2}

func _ready() -> void:
	iron = _make(1337, Color8(24, 19, 20), Color(70 / 255.0, 28 / 255.0, 14 / 255.0, 0.35))
	bake = _make(4242, Color8(20, 14, 15), Color(60 / 255.0, 10 / 255.0, 10 / 255.0, 0.3))
	font = load("res://fonts/LiberationMono-Bold.ttf")
	texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR
	visible = DisplayServer.is_touchscreen_available() or OS.has_feature("mobile")
	get_viewport().size_changed.connect(_layout)
	_layout()

func _layout() -> void:
	var vs := get_viewport().get_visible_rect().size
	var win := Vector2(DisplayServer.window_get_size())
	var density := 1.0
	if OS.has_feature("mobile"): density = maxf(1.0, DisplayServer.screen_get_dpi() / 160.0)
	var css_h := win.y / density
	k = clampf(vs.y / css_h, 0.22, 0.7)
	scale = Vector2(k, k)
	sw = vs.x / k; sh = vs.y / k
	queue_redraw()

# ---------- layout (CSS px, as in style.css) ----------
func _dpad_rect() -> Rect2: return Rect2(14, sh - 18 - 150, 150, 150)
func _btn_box() -> Vector2: return Vector2(sw - 14 - 170, sh - 22 - 130)
func _a_center() -> Vector2: return _btn_box() + Vector2(170 - 33, 8 + 33)
func _b_center() -> Vector2: return _btn_box() + Vector2(6 + 33, 56 + 33)
func _p_rect() -> Rect2: return Rect2(sw - 12 - 40, 10, 40, 30)

# ---------- input ----------
func _input(e: InputEvent) -> void:
	if not visible: return
	if e is InputEventScreenTouch:
		var p: Vector2 = to_local(e.position)
		if e.pressed:
			on_touch.call()
			var on := "screen"
			if _dpad_rect().has_point(p): on = "dpad"
			elif p.distance_to(_a_center()) <= 36: on = "a"
			elif p.distance_to(_b_center()) <= 36: on = "b"
			elif _p_rect().grow(6).has_point(p): on = "p"
			fingers[e.index] = {"on": on, "pos": p}
			if on == "screen" and tap_allowed.call(e.position): state.tap = 1
		else:
			fingers.erase(e.index)
		_refresh()
	elif e is InputEventScreenDrag and fingers.has(e.index):
		fingers[e.index].pos = to_local(e.position)
		_refresh()

# Event positions reach _input already in viewport units (the stretch transform is undone by
# Godot), so only this node's own CSS-pixel scale needs removing: to_local does exactly that.

func _refresh() -> void:
	for key in ["l", "r", "u", "d", "a", "b", "p"]: state[key] = 0
	var any_screen := false
	var c := _dpad_rect().get_center()
	for f in fingers.values():
		match f.on:
			"a", "b", "p": state[f.on] = 1
			"screen": any_screen = true
			"dpad":
				var dx: float = f.pos.x - c.x; var dy: float = f.pos.y - c.y
				if absf(dx) < 10 and absf(dy) < 10: continue
				if absf(dx) > absf(dy) * 0.6: state["l" if dx < 0 else "r"] = 1
				if absf(dy) > absf(dx) * 0.6: state["u" if dy < 0 else "d"] = 1
	if not any_screen: state.tap = 0
	queue_redraw()

# ---------- drawing ----------
func _draw() -> void:
	var d := _dpad_rect(); var cw := d.size.x / 3.0
	var cells := {"u": Vector2(1, 0), "l": Vector2(0, 1), "r": Vector2(2, 1), "d": Vector2(1, 2)}
	var arrows := {"u": "▲", "l": "◄", "r": "►", "d": "▼"}
	var op := 0.82
	# centre cell
	var mid := Rect2(d.position + Vector2(cw, cw), Vector2(cw, cw))
	draw_texture_rect(iron, mid, true, Color(1, 1, 1, op))
	_inset(mid, 14, op)
	for key in cells:
		var r := Rect2(d.position + cells[key] * cw, Vector2(cw, cw))
		var on: bool = state[key] == 1
		var m := 1.7 if on else 1.0
		draw_texture_rect(iron, r, true, Color(m, m, m, op))
		_inset(r, 10, op)
		draw_rect(r, Color8(42, 34, 36, int(255 * op)), false, 1.0)
		_label(arrows[key], r.get_center() + Vector2(0, 5), 14, Color8(163, 51, 51) if on else Color8(109, 95, 88), op)
	_button(_b_center(), "B", "RUN / BACK", state.b == 1)
	_button(_a_center(), "A", "ACT", state.a == 1)
	var p := _p_rect(); var pm := 1.8 if state.p == 1 else 1.0
	draw_texture_rect(bake, p, true, Color(pm, pm, pm, 0.75))
	_inset(p, 8, 0.75)
	draw_rect(p, Color8(46, 36, 38, 190), false, 1.0)
	_label("II", p.get_center() + Vector2(0, 5), 13, Color8(109, 95, 88), 0.75)

func _button(c: Vector2, big: String, small: String, on: bool) -> void:
	var op := 0.85; var rad := 33.0 * (0.95 if on else 1.0); var m := 1.8 if on else 1.0
	var pts := PackedVector2Array(); var uvs := PackedVector2Array()
	for i in 40:
		var a := TAU * i / 40.0; var v := c + Vector2(cos(a), sin(a)) * rad
		pts.append(v); uvs.append(v / 96.0)
	draw_circle(c + Vector2(0, 3), rad + 2, Color(0, 0, 0, 0.5 * op))
	draw_colored_polygon(pts, Color(m, m, m, op), uvs, bake)
	for i in 7: draw_arc(c, rad - i * 2, 0, TAU, 40, Color(0, 0, 0, 0.16 * op * (1.0 - i / 7.0)), 2.0)
	draw_arc(c, rad, 0, TAU, 40, Color8(46, 36, 38, int(255 * op)), 2.0)
	_label(big, c + Vector2(0, 4), 22, Color8(187, 51, 51) if on else Color8(123, 106, 98), op)
	_label(small, c + Vector2(0, 15), 8, Color8(77, 65, 60), op)

func _inset(r: Rect2, depth: float, op: float) -> void:
	var n := int(depth / 2)
	for i in n:
		draw_rect(r.grow(-i * 2 - 1), Color(0, 0, 0, 0.14 * op * (1.0 - float(i) / n)), false, 2.0)

func _label(s: String, at: Vector2, size: int, col: Color, op: float) -> void:
	col.a = op
	var w := font.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, size).x
	draw_string(font, at + Vector2(-w / 2.0, 1), s, HORIZONTAL_ALIGNMENT_LEFT, -1, size, Color(0, 0, 0, op))
	draw_string(font, at - Vector2(w / 2.0, 0), s, HORIZONTAL_ALIGNMENT_LEFT, -1, size, col)

# ---------- procedural textures (same recipe and seeds as textures.js) ----------
var _seed := 1
func _rnd() -> float:
	_seed = (_seed * 16807) % 2147483647
	return float(_seed - 1) / 2147483646.0

func _make(sd: int, base: Color, rust: Color) -> Texture2D:
	_seed = sd
	var im := Image.create(96, 96, false, Image.FORMAT_RGBA8)
	for i in 96 * 96:
		var n := _rnd() * 18.0 - 9.0; var x := i % 96; var y := i / 96
		var grain := sin(x * 0.35 + sin(y * 0.08) * 3.0) * 4.0
		im.set_pixel(x, y, Color(clampf(base.r8 + n + grain, 0, 255) / 255.0, clampf(base.g8 + n + grain * 0.8, 0, 255) / 255.0, clampf(base.b8 + n + grain * 0.7, 0, 255) / 255.0))
	for kk in 14:   # rust blotches
		var bx := _rnd() * 96; var by := _rnd() * 96; var br := 3 + _rnd() * 10
		for y in range(maxi(0, int(by - br)), mini(96, int(by + br) + 1)):
			for x in range(maxi(0, int(bx - br)), mini(96, int(bx + br) + 1)):
				var t := Vector2(x + 0.5 - bx, y + 0.5 - by).length() / br
				if t >= 1.0: continue
				var c := Color(rust.r * (1 - t), rust.g * (1 - t), rust.b * (1 - t), rust.a * (1 - t))
				im.set_pixel(x, y, im.get_pixel(x, y).blend(c))
	for kk in 18:   # scratches
		var sx := _rnd() * 96; var sy := _rnd() * 96; var a := _rnd() * 6.28; var l := 4 + _rnd() * 22
		for j in int(l):
			var x := int(sx + cos(a) * j); var y := int(sy + sin(a) * j)
			if x >= 0 and x < 96 and y >= 0 and y < 96: im.set_pixel(x, y, im.get_pixel(x, y).blend(Color(1, 240 / 255.0, 230 / 255.0, 0.05)))
	for kk in 6:    # dried blood specks
		var col := Color(90 / 255.0, 8 / 255.0, 8 / 255.0, 0.25 + _rnd() * 0.3)
		var x0 := int(_rnd() * 96); var y0 := int(_rnd() * 96); var w := 1 + int(_rnd() * 2); var h := 1 + int(_rnd() * 2)
		for y in range(y0, mini(96, y0 + h)):
			for x in range(x0, mini(96, x0 + w)): im.set_pixel(x, y, im.get_pixel(x, y).blend(col))
	return ImageTexture.create_from_image(im)
