class_name Ctx
extends RefCounted
## A small HTML-canvas-style 2D context drawn through Godot's RenderingServer.
## The game's art was written against Canvas2D; this keeps the ported drawing code
## close to the original (fillRect, paths with curves, gradients, alpha, blend modes)
## while every command ends up as GPU geometry.
##
## Usage per frame: ctx.begin(); ...draw...; (nothing to flush). Each blend/gradient
## change starts a new canvas item; items are pooled and reused frame to frame.

var parent: RID
var canvas: Canvas   # owner when drawing offscreen
var _frame := -1
var _clip: Variant = null   # Rect2 in device space while a clip is active (bounds)
var _clip_poly := PackedVector2Array()   # exact clip shape in device space
var _items: Array[RID] = []
var _n := 0
var _cur: RID
var _cur_kind := ""

var alpha := 1.0
var comp := "source-over"
var _fill: Variant = Color.BLACK
var _stroke: Variant = Color.BLACK
var line_width := 1.0
var line_cap := "butt"     # "round" adds discs at open ends
var line_join := "miter"   # "round" adds discs at corners
var font_size := 8
var font: Font
var text_align := "left"
var _xf := Transform2D.IDENTITY
var _stack: Array = []

var _paths: Array = []          # Array[PackedVector2Array] in user space
var _convex: Array = []         # per entry of _paths: known convex (rects, full ellipses)
var _closed: Array = []         # per entry of _paths: closed with closePath()
var _sub_convex := false
static var _fans := {}
var _sub := PackedVector2Array()
var _pen := Vector2.ZERO

static var _colors := {}
static var _mats := {}
static var _white: Texture2D
static var _custom := {}

## Registers a shader material that draw_mat() can use by name.
static func register(name: String, m: Material) -> void: _custom[name] = m

## Draws a texture (or a plain white quad when tex is null) through a registered material.
func draw_mat(name: String, r: Rect2, tex: Texture2D = null) -> void:
	_cur_kind = ""
	var it := _item("mat:" + name)
	RenderingServer.canvas_item_add_texture_rect(it, r, (tex if tex else _white).get_rid(), false, Color(1, 1, 1, alpha))
	_cur_kind = ""

func _init(parent_item: RID) -> void:
	parent = parent_item
	font = ThemeDB.fallback_font
	if _white == null:
		var im := Image.create(1, 1, false, Image.FORMAT_RGBA8); im.fill(Color.WHITE)
		_white = ImageTexture.create_from_image(im)

# ---------------- frame ----------------
func begin() -> void:
	_clear_items(); _frame = Engine.get_process_frames()
	alpha = 1.0; comp = "source-over"; _xf = Transform2D.IDENTITY; _stack.clear()

func _clear_items() -> void:
	for i in _n: RenderingServer.canvas_item_clear(_items[i])
	_n = 0; _cur_kind = ""

func _item(kind: String) -> RID:
	# a canvas redrawn on a later frame starts empty, like a cleared HTML canvas being repainted
	var f := Engine.get_process_frames()
	if f != _frame:
		_frame = f; _clear_items()
		if canvas: canvas.touched()
	if kind == _cur_kind and not kind.begins_with("grad"): return _cur
	var it: RID
	if _n < _items.size(): it = _items[_n]
	else:
		it = RenderingServer.canvas_item_create(); RenderingServer.canvas_item_set_parent(it, parent); _items.append(it)
	RenderingServer.canvas_item_set_draw_index(it, _n)
	if _clip != null:
		RenderingServer.canvas_item_set_custom_rect(it, true, _clip); RenderingServer.canvas_item_set_clip(it, true)
	else:
		RenderingServer.canvas_item_set_clip(it, false); RenderingServer.canvas_item_set_custom_rect(it, false)
	_n += 1; _cur = it; _cur_kind = kind
	RenderingServer.canvas_item_set_material(it, _material(kind).get_rid())
	RenderingServer.canvas_item_set_modulate(it, Color.WHITE)
	return it

func _blend_key() -> String:
	match comp:
		"lighter": return "add"
		"multiply": return "mul"
		"source-atop": return "atop"
		_: return "mix"

func _material(kind: String) -> Material:
	if _mats.has(kind): return _mats[kind]
	if kind.begins_with("mat:"): return _custom[kind.substr(4)]
	var m: Material
	var b := kind.split(":")[1] if kind.contains(":") else "mix"
	if kind.begins_with("grad"):
		var sm := ShaderMaterial.new(); var sh := Shader.new()
		sh.code = GRAD_SHADER.replace("BLEND", {"mix": "blend_mix", "add": "blend_add", "mul": "blend_mul", "atop": "blend_mix"}[b])
		if b == "atop": sh.code = sh.code.replace("varying vec4 P;", "varying vec4 P;\nuniform sampler2D st : hint_screen_texture, filter_nearest;").replace("COLOR = texture(TEXTURE, vec2(clamp(t, 0.0, 1.0), 0.5));", "COLOR = texture(TEXTURE, vec2(clamp(t, 0.0, 1.0), 0.5)); COLOR.a *= texture(st, SCREEN_UV).a;")
		sm.shader = sh; m = sm
	elif b == "atop":
		var sm := ShaderMaterial.new(); var sh := Shader.new()
		sh.code = "shader_type canvas_item;\nrender_mode blend_mix, unshaded;\nuniform sampler2D st : hint_screen_texture, filter_nearest;\nvoid fragment() { COLOR.a *= texture(st, SCREEN_UV).a; }\n"
		sm.shader = sh; m = sm
	else:
		var cm := CanvasItemMaterial.new()
		cm.blend_mode = {"mix": CanvasItemMaterial.BLEND_MODE_MIX, "add": CanvasItemMaterial.BLEND_MODE_ADD, "mul": CanvasItemMaterial.BLEND_MODE_MUL}[b]
		m = cm
	_mats[kind] = m
	return m

# ---------------- state ----------------
func save() -> void: _stack.append([alpha, comp, _fill, _stroke, line_width, _xf, font_size, text_align, _clip, _clip_poly, line_cap, line_join])
func restore() -> void:
	if _stack.is_empty(): return
	var s: Array = _stack.pop_back()
	alpha = s[0]; comp = s[1]; _fill = s[2]; _stroke = s[3]; line_width = s[4]; _xf = s[5]; font_size = s[6]; text_align = s[7]
	if s[8] != _clip: _clip = s[8]; _cur_kind = ""
	_clip_poly = s[9]; line_cap = s[10]; line_join = s[11]
func translate(x: float, y: float) -> void: _xf = _xf * Transform2D(0.0, Vector2(x, y))
func rotate(a: float) -> void: _xf = _xf * Transform2D(a, Vector2.ZERO)
func scale(x: float, y: float) -> void: _xf = _xf * Transform2D(Vector2(x, 0), Vector2(0, y), Vector2.ZERO)
func set_transform(a: float, b: float, c: float, d: float, e: float, f: float) -> void: _xf = Transform2D(Vector2(a, b), Vector2(c, d), Vector2(e, f))
func reset_transform() -> void: _xf = Transform2D.IDENTITY

var fillStyle: Variant:
	get: return _fill
	set(v): _fill = parse(v) if v is String else v
var strokeStyle: Variant:
	get: return _stroke
	set(v): _stroke = parse(v) if v is String else v

static func parse(s: String) -> Color:
	var c = _colors.get(s)
	if c != null: return c
	var col := Color.BLACK
	if s.begins_with("rgb"):
		var inner := s.substr(s.find("(") + 1); inner = inner.substr(0, inner.find(")"))
		var p := inner.split(",")
		col = Color(p[0].to_float() / 255.0, p[1].to_float() / 255.0, p[2].to_float() / 255.0, p[3].to_float() if p.size() > 3 else 1.0)
	elif s.begins_with("#"):
		col = Color.html(s)
	else:
		col = Color.from_string(s, Color.BLACK)
	if _colors.size() > 4000: _colors.clear()
	_colors[s] = col
	return col

# ---------------- gradients ----------------
func createLinearGradient(x0: float, y0: float, x1: float, y1: float) -> Grad:
	return Grad.new(false, Vector2(x0, y0), 0.0, Vector2(x1, y1), 0.0)
func createRadialGradient(x0: float, y0: float, r0: float, x1: float, y1: float, r1: float) -> Grad:
	return Grad.new(true, Vector2(x0, y0), r0, Vector2(x1, y1), r1)

# ---------------- rects ----------------
func fillRect(x: float, y: float, w: float, h: float) -> void:
	if w == 0 or h == 0: return
	if _fill is Canvas.Pattern:
		var it := _item("solid:" + _blend_key())
		RenderingServer.canvas_item_set_default_texture_repeat(it, RenderingServer.CANVAS_ITEM_TEXTURE_REPEAT_ENABLED)
		var plain := _xf == Transform2D.IDENTITY
		if not plain: RenderingServer.canvas_item_add_set_transform(it, _xf)
		RenderingServer.canvas_item_add_texture_rect(it, Rect2(x, y, w, h), (_fill as Canvas.Pattern).tex.get_rid(), true, Color(1, 1, 1, alpha))
		if not plain: RenderingServer.canvas_item_add_set_transform(it, Transform2D.IDENTITY)
		_cur_kind = ""
		return
	# fast path: solid colour, no rotation, no clip shape -> one rect command
	if _fill is Color and _clip_poly.is_empty() and _xf.x.y == 0.0 and _xf.y.x == 0.0:
		var col: Color = _fill
		if alpha != 1.0: col.a *= alpha
		if col.a <= 0.0: return
		var r := Rect2(_xf * Vector2(x, y), Vector2(w * _xf.x.x, h * _xf.y.y)).abs()
		RenderingServer.canvas_item_add_rect(_item("solid:mix" if comp == "source-over" else "solid:" + _blend_key()), r, col)
		return
	_fill_poly(PackedVector2Array([Vector2(x, y), Vector2(x + w, y), Vector2(x + w, y + h), Vector2(x, y + h)]), true)

func clearRect(x: float, y: float, w: float, h: float) -> void:
	# only whole-canvas clears are used by the art; they drop everything drawn so far
	if canvas == null or (x <= 0 and y <= 0 and x + w >= canvas.width and y + h >= canvas.height):
		_clear_items(); _frame = Engine.get_process_frames()
		if canvas: canvas.touched()

func set_font(css: String) -> void:
	var m := RegEx.create_from_string("([0-9.]+)px").search(css)
	if m: font_size = int(float(m.get_string(1)))

func createImageData(w: float, h: float) -> Canvas.ImgData: return Canvas.ImgData.new(int(w), int(h))
func putImageData(id: Canvas.ImgData, _x := 0.0, _y := 0.0) -> void:
	if canvas: canvas.set_image(id.to_image())
func createPattern(src: Variant, _rep := "repeat") -> Canvas.Pattern:
	return Canvas.Pattern.new(src.get_texture() if src is Canvas else src)

func strokeRect(x: float, y: float, w: float, h: float) -> void:
	beginPath(); rect(x, y, w, h); stroke()

# ---------------- paths ----------------
func beginPath() -> void: _paths.clear(); _convex.clear(); _closed.clear(); _sub = PackedVector2Array(); _sub_convex = false
func _push_sub(closed := false) -> void: _paths.append(_sub); _convex.append(_sub_convex); _closed.append(closed)
func moveTo(x: float, y: float) -> void:
	if _sub.size() > 1: _push_sub()
	_sub = PackedVector2Array([Vector2(x, y)]); _pen = Vector2(x, y); _sub_convex = false
func lineTo(x: float, y: float) -> void:
	_sub.append(Vector2(x, y)); _sub_convex = false
	_pen = Vector2(x, y)
func closePath() -> void:
	if _sub.size() > 1:
		_push_sub(true)
		var st := _sub[0]; _sub = PackedVector2Array([st]); _pen = st; _sub_convex = false
func quadraticCurveTo(cx: float, cy: float, x: float, y: float) -> void:
	if _sub.is_empty(): _sub.append(_pen)
	_sub_convex = false
	var p0 := _pen; var c := Vector2(cx, cy); var p1 := Vector2(x, y)
	var n := clampi(int((p0.distance_to(c) + c.distance_to(p1)) / 3.0), 3, 16)
	for i in range(1, n + 1):
		var t := float(i) / n; var u := 1.0 - t
		_sub.append(p0 * u * u + c * 2.0 * u * t + p1 * t * t)
	_pen = p1
func bezierCurveTo(c1x: float, c1y: float, c2x: float, c2y: float, x: float, y: float) -> void:
	if _sub.is_empty(): _sub.append(_pen)
	_sub_convex = false
	var p0 := _pen; var c1 := Vector2(c1x, c1y); var c2 := Vector2(c2x, c2y); var p1 := Vector2(x, y)
	var n := clampi(int((p0.distance_to(c1) + c1.distance_to(c2) + c2.distance_to(p1)) / 3.0), 4, 24)
	for i in range(1, n + 1):
		var t := float(i) / n; var u := 1.0 - t
		_sub.append(p0 * u * u * u + c1 * 3.0 * u * u * t + c2 * 3.0 * u * t * t + p1 * t * t * t)
	_pen = p1
func arc(x: float, y: float, r: float, a0: float, a1: float, ccw := false) -> void:
	ellipse(x, y, r, r, 0.0, a0, a1, ccw)
func ellipse(x: float, y: float, rx: float, ry: float, rot: float, a0: float, a1: float, ccw := false) -> void:
	var sweep := a1 - a0
	if not ccw and sweep < 0: sweep = fmod(sweep, TAU) + TAU
	if ccw and sweep > 0: sweep = fmod(sweep, TAU) - TAU
	if absf(a1 - a0) >= TAU - 0.0001: sweep = TAU if not ccw else -TAU
	var n := clampi(int(absf(sweep) * maxf(rx, ry) / 2.0), 6, 64)
	var fresh := _sub.size() <= 1 and absf(sweep) >= TAU - 0.0001
	if fresh: _sub = PackedVector2Array()
	var cr := cos(rot); var sr := sin(rot)
	for i in n + 1:
		var a := a0 + sweep * float(i) / n
		var px := cos(a) * rx; var py := sin(a) * ry
		var p := Vector2(x + px * cr - py * sr, y + px * sr + py * cr)
		_sub.append(p)
	_pen = _sub[_sub.size() - 1]
	_sub_convex = fresh
func rect(x: float, y: float, w: float, h: float) -> void:
	moveTo(x, y); lineTo(x + w, y); lineTo(x + w, y + h); lineTo(x, y + h); _sub_convex = true; closePath()

## Clipping: fills and strokes are cut to the path's shape (polygon intersection);
## images and text are cut to its bounding box.
func clip() -> void:
	var all := _paths.duplicate(); if _sub.size() > 1: all.append(_sub)
	var r: Variant = null
	var poly := PackedVector2Array()
	for p in all:
		for v in p:
			var d: Vector2 = _xf * v
			r = Rect2(d, Vector2.ZERO) if r == null else (r as Rect2).expand(d)
			if all.size() == 1: poly.append(d)
	if r == null: return
	# an axis-aligned rectangle is clipped exactly by the canvas item's clip rect alone
	if poly.size() == 4 and _is_axis_rect(poly) and _clip_poly.is_empty(): poly = PackedVector2Array()
	if poly.size() > 2:
		if _clip_poly.is_empty(): _clip_poly = poly
		else:
			var ix := Geometry2D.intersect_polygons(_clip_poly, poly)
			_clip_poly = ix[0] if ix.size() > 0 else PackedVector2Array([Vector2.ZERO, Vector2.ZERO, Vector2.ZERO])
	_clip = r if _clip == null else (_clip as Rect2).intersection(r)
	_cur_kind = ""

static func _is_axis_rect(p: PackedVector2Array) -> bool:
	for i in 4:
		var a := p[i]; var b := p[(i + 1) % 4]
		if not (is_equal_approx(a.x, b.x) or is_equal_approx(a.y, b.y)): return false
	return true

func fill() -> void:
	if _sub.size() > 2: _push_sub(); _sub = PackedVector2Array([_sub[0]]); _sub_convex = false
	for i in _paths.size():
		var p: PackedVector2Array = _paths[i]
		if p.size() > 2: _fill_poly(p, _convex[i])
	# canvas keeps the path after fill; re-filling the same path is rare in the game
	_paths.clear(); _convex.clear(); _closed.clear()

func stroke() -> void:
	var all: Array = []
	for i in _paths.size():
		var pp: PackedVector2Array = _paths[i]
		if _closed[i]: pp = pp.duplicate(); pp.append(pp[0])
		all.append(pp)
	if _sub.size() > 1: all.append(_sub)
	var col: Color = _stroke if _stroke is Color else (_stroke as Grad).sample(0.5)
	col.a *= alpha
	var it := _item("solid:" + _blend_key())
	for p in all:
		var dp: PackedVector2Array = _xf * p
		var lines: Array = [dp] if _clip_poly.is_empty() else Geometry2D.intersect_polyline_with_polygon(dp, _clip_poly)
		var w := line_width * _xf.get_scale().x
		for l in lines:
			if l.size() < 2: continue
			RenderingServer.canvas_item_add_polyline(it, l, PackedColorArray([col]), w, false)
			if w > 1.0 and (line_cap == "round" or line_join == "round"):
				var r := w / 2.0; var n: int = l.size()
				var closed: bool = l[0].is_equal_approx(l[n - 1])
				for i in n:
					var end := (i == 0 or i == n - 1) and not closed
					if (end and line_cap == "round") or (not end and line_join == "round"):
						RenderingServer.canvas_item_add_circle(it, l[i], r, col)

## Many independent line segments (pairs of points, user space) in one draw command.
func multiline(pts: PackedVector2Array, col: Color, width := 1.0) -> void:
	if pts.size() < 2: return
	col.a *= alpha
	RenderingServer.canvas_item_add_multiline(_item("solid:" + _blend_key()), _xf * pts, PackedColorArray([col]), width * _xf.get_scale().x)

# ---------------- images ----------------
## drawImage(tex, dx, dy) / (tex, dx, dy, dw, dh) / (tex, sx, sy, sw, sh, dx, dy, dw, dh)
func drawImage(img: Variant, a: float, b: float, c := NAN, d := NAN, e := NAN, f := NAN, gg := NAN, h := NAN) -> void:
	var tex: Texture2D = img.get_texture() if img is Canvas else img
	if tex == null: return
	var src := Rect2(0, 0, img.width if img is Canvas else tex.get_width(), img.height if img is Canvas else tex.get_height())
	var dst: Rect2
	if is_nan(c): dst = Rect2(a, b, src.size.x, src.size.y)
	elif is_nan(e): dst = Rect2(a, b, c, d)
	else: src = Rect2(a, b, c, d); dst = Rect2(e, f, gg, h)
	if dst.size.x == 0 or dst.size.y == 0 or src.size.x <= 0 or src.size.y <= 0: return
	var it := _item("solid:" + _blend_key())
	var flip_h := dst.size.x < 0; var flip_v := dst.size.y < 0
	if flip_h: dst.position.x += dst.size.x; dst.size.x = -dst.size.x; src.position.x += src.size.x; src.size.x = -src.size.x
	if flip_v: dst.position.y += dst.size.y; dst.size.y = -dst.size.y; src.position.y += src.size.y; src.size.y = -src.size.y
	var plain := _xf == Transform2D.IDENTITY
	if not plain: RenderingServer.canvas_item_add_set_transform(it, _xf)
	RenderingServer.canvas_item_add_texture_rect_region(it, dst, tex.get_rid(), src, Color(1, 1, 1, alpha), false, false)
	if not plain: RenderingServer.canvas_item_add_set_transform(it, Transform2D.IDENTITY)

# ---------------- text ----------------
## "alphabetic" (canvas default: y is the baseline) or "top" (y is the top edge, used by the UI layer).
var text_baseline := "alphabetic"
func fillText(s: String, x: float, y: float) -> void:
	var col: Color = _fill if _fill is Color else Color.WHITE
	col.a *= alpha
	var it := _item("solid:" + _blend_key())
	var w := font.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x
	var ox := 0.0
	if text_align == "center": ox = -w / 2.0
	elif text_align == "right": ox = -w
	var plain := _xf == Transform2D.IDENTITY
	if not plain: RenderingServer.canvas_item_add_set_transform(it, _xf)
	font.draw_string(it, Vector2(x + ox, y + (font.get_ascent(font_size) if text_baseline == "top" else 0.0)), s, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, col)
	if not plain: RenderingServer.canvas_item_add_set_transform(it, Transform2D.IDENTITY)

func measureText(s: String) -> float:
	return font.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x

# ---------------- core fill ----------------
func _fill_poly(pts: PackedVector2Array, convex: bool) -> void:
	var idx: PackedInt32Array
	if convex or pts.size() == 3:
		idx = _fan(pts.size())
	else:
		idx = Geometry2D.triangulate_polygon(pts)
		if idx.is_empty(): # self-intersecting: fall back to a fan (close enough for the art's shapes)
			for i in range(1, pts.size() - 1): idx.append_array([0, i, i + 1])
	var dp: PackedVector2Array = _xf * pts
	if not _clip_poly.is_empty():
		var inv := _xf.affine_inverse()
		for piece in Geometry2D.intersect_polygons(dp, _clip_poly):
			var up: PackedVector2Array = inv * piece
			var save_clip := _clip_poly; _clip_poly = PackedVector2Array()
			_fill_poly(up, false)
			_clip_poly = save_clip
		return
	if _fill is Color:
		var col: Color = _fill; col.a *= alpha
		if col.a <= 0.0: return
		var it := _item("solid:" + _blend_key())
		var cols := PackedColorArray(); cols.resize(pts.size()); cols.fill(col)
		RenderingServer.canvas_item_add_triangle_array(it, idx, dp, cols)
	else:
		var gr: Grad = _fill
		var it := _item("grad:" + _blend_key())
		RenderingServer.canvas_item_set_modulate(it, Color(1, 1, 1, alpha))
		var uvs: PackedVector2Array = gr.uv_xf() * pts
		var cols := PackedColorArray(); cols.resize(pts.size())
		cols.fill(gr.encode())
		RenderingServer.canvas_item_add_triangle_array(it, idx, dp, cols, uvs, PackedInt32Array(), PackedFloat32Array(), gr.texture().get_rid())

static func _fan(n: int) -> PackedInt32Array:
	var f = _fans.get(n)
	if f == null:
		f = PackedInt32Array()
		for i in range(1, n - 1): f.append_array([0, i, i + 1])
		_fans[n] = f
	return f

const GRAD_SHADER := """
shader_type canvas_item;
render_mode BLEND, unshaded;
varying vec4 P;
void vertex() { P = COLOR; }
void fragment() {
	float t;
	if (UV.y > 1e5) {
		t = UV.x;
	} else {
		// two-circle (conical) gradient, normalised so the end circle has radius 1
		vec2 cd = (P.rg - 0.5) * 4.0; float r0 = P.b; float dr = 1.0 - r0;
		vec2 pd = UV;
		float a = dot(cd, cd) - dr * dr;
		float b = dot(pd, cd) + r0 * dr;
		float c = dot(pd, pd) - r0 * r0;
		if (abs(a) < 1e-5) { t = c / (2.0 * b); }
		else {
			float disc = b * b - a * c;
			if (disc < 0.0) { discard; }
			float sq = sqrt(disc);
			t = (b + sq) / a;
			if (r0 + dr * t < 0.0) t = (b - sq) / a;
		}
	}
	COLOR = texture(TEXTURE, vec2(clamp(t, 0.0, 1.0), 0.5));
	COLOR.a *= P.a;
}
"""
