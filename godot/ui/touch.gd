extends Node2D
## On-screen d-pad and buttons with procedurally generated dark textures (rusted iron and
## scratched bakelite), laid out like the web build's controls. Everything is drawn in
## "CSS pixels" and scaled so the controls keep a comfortable physical size on any phone.

var state := {"l": 0, "r": 0, "u": 0, "d": 0, "a": 0, "b": 0, "p": 0, "f": 0, "tap": 0}
var torch_on := true          # the game tells us, so the LIGHT button can show it
var tap_allowed: Callable = func(_pos: Vector2) -> bool: return false
var on_touch: Callable = func() -> void: pass

var iron: Texture2D
var bake: Texture2D
var font: Font
var k := 0.4                 # logical units per CSS pixel
var sw := 800.0; var sh := 450.0
var fingers := {}            # index -> {"on": "dpad"|"a"|"b"|"p"|"screen", "pos": Vector2}
## Player's layout: size multiplier, opacity, left-handed mirror, vibration, and dragged
## positions (control name -> [x, y] as fractions of the screen; missing = default spot).
var cfg := {"size": 1.0, "alpha": 0.85, "swap": false, "haptic": true, "pos": {}}
var editing := false         # "move buttons" mode: drag controls around, DONE / RESET at the top
var on_edit_done: Callable = func() -> void: pass
var _drag := {}              # finger index -> [control name, grab offset]

func _ready() -> void:
	iron = _make(1337, Color8(24, 19, 20), Color(70 / 255.0, 28 / 255.0, 14 / 255.0, 0.35))
	bake = _make(4242, Color8(20, 14, 15), Color(60 / 255.0, 10 / 255.0, 10 / 255.0, 0.3))
	font = load("res://fonts/LiberationSans-Bold.ttf")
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
func _sz() -> float: return float(cfg.size)
## Centre of a control: the dragged spot if there is one, else the default (mirrored when left-handed).
func _center(n: String) -> Vector2:
	var s := _sz()
	if cfg.pos.has(n):
		var f: Array = cfg.pos[n]; return _keep_in(n, Vector2(float(f[0]) * sw, float(f[1]) * sh))
	var c: Vector2
	match n:
		"dpad": c = Vector2(14 + 75 * s, sh - 18 - 75 * s)
		"a": c = Vector2(sw - 14 - 33 * s, sh - 22 - 89 * s)
		"b": c = Vector2(sw - 14 - 131 * s, sh - 22 - 41 * s)
		"f": c = Vector2(sw - 14 - 131 * s, sh - 22 - 41 * s - 92 * s)   # LIGHT sits above B
		_: return Vector2(sw - 12 - 20 * s, 10 + 15 * s)
	if cfg.swap: c.x = sw - c.x
	return c
func _half(n: String) -> Vector2:
	var s := _sz()
	if n == "f": return Vector2(27, 27) * s
	return Vector2(75, 75) * s if n == "dpad" else (Vector2(20, 15) * s if n == "p" else Vector2(33, 33) * s)
func _keep_in(n: String, c: Vector2) -> Vector2:
	var h := _half(n); return Vector2(clampf(c.x, h.x, sw - h.x), clampf(c.y, h.y, sh - h.y))
func _dpad_rect() -> Rect2: var h := _half("dpad"); return Rect2(_center("dpad") - h, h * 2)
func _a_center() -> Vector2: return _center("a")
func _b_center() -> Vector2: return _center("b")
func _p_rect() -> Rect2: var h := _half("p"); return Rect2(_center("p") - h, h * 2)
func _hit(p: Vector2) -> String:
	if _dpad_rect().has_point(p): return "dpad"
	if p.distance_to(_a_center()) <= 36 * _sz(): return "a"
	if p.distance_to(_b_center()) <= 36 * _sz(): return "b"
	if p.distance_to(_center("f")) <= 30 * _sz(): return "f"
	if _p_rect().grow(6).has_point(p): return "p"
	return ""
func _edit_btn(i: int) -> Rect2: return Rect2(sw / 2.0 - 125 + i * 140, 54, 110, 34)   # 0 RESET, 1 DONE

func apply(c: Dictionary) -> void:
	cfg = {"size": 1.0, "alpha": 0.85, "swap": false, "haptic": true, "pos": {}}
	cfg.merge(c, true); queue_redraw()
var _vis := false
func start_edit() -> void: _vis = visible; editing = true; fingers.clear(); _drag.clear(); _refresh(); visible = true
func finish_edit() -> void:
	editing = false; _drag.clear(); fingers.clear(); _refresh()
	visible = _vis
	on_edit_done.call()
func _buzz() -> void:
	if cfg.haptic and OS.has_feature("mobile"): Input.vibrate_handheld(12)

# ---------- input ----------
func _input(e: InputEvent) -> void:
	if not visible: return
	if editing: _edit_input(e); return
	if e is InputEventScreenTouch:
		var p: Vector2 = to_local(e.position)
		if e.pressed:
			on_touch.call()
			var on := _hit(p)
			if on == "": on = "screen"
			else: _buzz()
			fingers[e.index] = {"on": on, "pos": p}
			if on == "screen" and tap_allowed.call(e.position): state.tap = 1
		else:
			fingers.erase(e.index)
		_refresh()
	elif e is InputEventScreenDrag and fingers.has(e.index):
		fingers[e.index].pos = to_local(e.position)
		_refresh()

func _edit_input(e: InputEvent) -> void:
	if e is InputEventScreenTouch:
		var p: Vector2 = to_local(e.position)
		if e.pressed:
			if _edit_btn(0).has_point(p): cfg.pos = {}; _buzz(); queue_redraw(); return
			if _edit_btn(1).has_point(p): finish_edit(); return
			var n := _hit(p)
			if n != "": _drag[e.index] = [n, _center(n) - p]; _buzz()
		else: _drag.erase(e.index)
		queue_redraw()
	elif e is InputEventScreenDrag and _drag.has(e.index):
		var n: String = _drag[e.index][0]
		var c := _keep_in(n, to_local(e.position) + _drag[e.index][1])
		cfg.pos[n] = [c.x / sw, c.y / sh]; queue_redraw()

# Event positions reach _input already in viewport units (the stretch transform is undone by
# Godot), so only this node's own CSS-pixel scale needs removing: to_local does exactly that.

func _refresh() -> void:
	for key in ["l", "r", "u", "d", "a", "b", "p", "f"]: state[key] = 0
	var any_screen := false
	var c := _dpad_rect().get_center()
	for f in fingers.values():
		match f.on:
			"a", "b", "p", "f": state[f.on] = 1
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
	var al: float = cfg.alpha / 0.85
	if editing:
		draw_rect(Rect2(0, 0, sw, sh), Color(0, 0, 0, 0.55)); al = maxf(al, 1.0)
		_label("DRAG THE CONTROLS WHERE YOU WANT THEM", Vector2(sw / 2.0, 36), 13, Color8(224, 200, 144), 1.0)
		for i in 2:
			var r := _edit_btn(i); draw_rect(r, Color8(30, 14, 12, 230)); draw_rect(r, Color8(150, 90, 60), false, 2.0)
			_label(["RESET", "DONE"][i], r.get_center() + Vector2(0, 5), 14, Color8(232, 220, 200), 1.0)
		for n in ["dpad", "a", "b", "p", "f"]:
			var h := _half(n) + Vector2(6, 6); var held := false
			for v in _drag.values(): held = held or v[0] == n
			draw_rect(Rect2(_center(n) - h, h * 2), Color8(224, 160, 80) if held else Color8(140, 100, 60), false, 2.0)
	var d := _dpad_rect(); var cw := d.size.x / 3.0
	var cells := {"u": Vector2(1, 0), "l": Vector2(0, 1), "r": Vector2(2, 1), "d": Vector2(1, 2)}
	var arrows := {"u": "▲", "l": "◄", "r": "►", "d": "▼"}
	var op := minf(1.0, 0.82 * al)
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
		_label(arrows[key], r.get_center() + Vector2(0, 7 * _sz()), roundi(19 * _sz()), Color8(163, 51, 51) if on else Color8(109, 95, 88), op)
	_button(_b_center(), "B", "RUN / BACK", state.b == 1, al)
	_button(_a_center(), "A", "ACT", state.a == 1, al)
	_light_button(_center("f"), state.f == 1, al)
	var p := _p_rect(); var pm := 1.8 if state.p == 1 else 1.0; var pop := minf(1.0, 0.75 * al)
	draw_texture_rect(bake, p, true, Color(pm, pm, pm, pop))
	_inset(p, 8, pop)
	draw_rect(p, Color8(46, 36, 38, int(190 * pop / 0.75)), false, 1.0)
	_label("II", p.get_center() + Vector2(0, 6 * _sz()), roundi(17 * _sz()), Color8(140, 124, 116), pop)

func _button(c: Vector2, big: String, small: String, on: bool, al: float) -> void:
	var s := _sz(); var op := minf(1.0, 0.85 * al); var rad := 33.0 * s * (0.95 if on else 1.0); var m := 1.8 if on else 1.0
	var pts := PackedVector2Array(); var uvs := PackedVector2Array()
	for i in 40:
		var a := TAU * i / 40.0; var v := c + Vector2(cos(a), sin(a)) * rad
		pts.append(v); uvs.append(v / 96.0)
	draw_circle(c + Vector2(0, 3), rad + 2, Color(0, 0, 0, 0.5 * op))
	draw_colored_polygon(pts, Color(m, m, m, op), uvs, bake)
	for i in 7: draw_arc(c, rad - i * 2, 0, TAU, 40, Color(0, 0, 0, 0.16 * op * (1.0 - i / 7.0)), 2.0)
	draw_arc(c, rad, 0, TAU, 40, Color8(46, 36, 38, int(255 * op)), 2.0)
	_label(big, c + Vector2(0, 6 * s), roundi(28 * s), Color8(187, 51, 51) if on else Color8(123, 106, 98), op)
	_label(small, c + Vector2(0, 19 * s), roundi(9.5 * s), Color8(77, 65, 60), op)

## Flashlight toggle: a smaller round button with a torch icon that glows while the light is on.
func _light_button(c: Vector2, on: bool, al: float) -> void:
	var s := _sz(); var op := minf(1.0, 0.85 * al); var rad := 26.0 * s * (0.95 if on else 1.0); var m := 1.8 if on else 1.0
	var pts := PackedVector2Array(); var uvs := PackedVector2Array()
	for i in 32:
		var a := TAU * i / 32.0; var v := c + Vector2(cos(a), sin(a)) * rad
		pts.append(v); uvs.append(v / 96.0)
	draw_circle(c + Vector2(0, 3), rad + 2, Color(0, 0, 0, 0.5 * op))
	draw_colored_polygon(pts, Color(m, m, m, op), uvs, bake)
	draw_arc(c, rad, 0, TAU, 32, Color8(46, 36, 38, int(255 * op)), 2.0)
	var lit := torch_on
	var body := Color8(230, 190, 110) if lit else Color8(123, 106, 98); body.a = op
	var ic := c + Vector2(-9, -5) * s   # torch body, then head, then beam
	draw_rect(Rect2(ic + Vector2(0, -2.5) * s, Vector2(9, 5) * s), body)
	draw_rect(Rect2(ic + Vector2(9, -4) * s, Vector2(4, 8) * s), body)
	if lit:
		var beam := PackedVector2Array([ic + Vector2(13, -4) * s, ic + Vector2(24, -8) * s, ic + Vector2(24, 8) * s, ic + Vector2(13, 4) * s])
		draw_colored_polygon(beam, Color(1, 0.86, 0.55, 0.45 * op))
	_label("LIGHT", c + Vector2(0, 15 * s), roundi(9.5 * s), Color8(150, 130, 120) if not lit else Color8(220, 190, 140), op)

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
