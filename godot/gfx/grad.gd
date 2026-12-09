class_name Grad
extends RefCounted
## Canvas-style gradient: stops are baked into a small texture; the geometry carries
## per-vertex UVs (linear) or positions relative to the end circle (radial).

var radial: bool
var p0: Vector2
var r0: float
var p1: Vector2
var r1: float
var stops: Array = []   # [offset, Color]
var _tex: Texture2D

static var _cache := {}

func _init(is_radial: bool, a: Vector2, ra: float, b: Vector2, rb: float) -> void:
	radial = is_radial; p0 = a; r0 = ra; p1 = b; r1 = rb

func addColorStop(o: float, c: Variant) -> void:
	stops.append([o, Ctx.parse(c) if c is String else c]); _tex = null

func sample(t: float) -> Color:
	if stops.is_empty(): return Color(0, 0, 0, 0)
	if t <= stops[0][0]: return stops[0][1]
	for i in range(1, stops.size()):
		if t <= stops[i][0]:
			var a = stops[i - 1]; var b = stops[i]
			var span: float = b[0] - a[0]
			return (a[1] as Color).lerp(b[1], 0.0 if span <= 0.0 else (t - a[0]) / span)
	return stops[stops.size() - 1][1]

func texture() -> Texture2D:
	if _tex: return _tex
	var key := str(stops)
	if _cache.has(key): _tex = _cache[key]; return _tex
	var im := Image.create(64, 1, false, Image.FORMAT_RGBAF)
	for x in 64: im.set_pixel(x, 0, sample((x + 0.5) / 64.0))
	_tex = ImageTexture.create_from_image(im)
	if _cache.size() > 800: _cache.clear()
	_cache[key] = _tex
	return _tex

func encode() -> Color:
	# alpha stays 1: the canvas item's modulate (Ctx.alpha) is multiplied into vertex colour,
	# so the shader reads the draw alpha from it. Linear mode is flagged through UV.y instead.
	if not radial: return Color(0.5, 0.5, 0, 1.0)
	var rr := maxf(r1, 0.0001); var cd := (p1 - p0) / rr
	return Color(cd.x * 0.25 + 0.5, cd.y * 0.25 + 0.5, r0 / rr, 1.0)

## The same mapping as uv() as an affine transform, so whole point arrays map natively.
func uv_xf() -> Transform2D:
	if radial:
		var k := 1.0 / maxf(r1, 0.0001)
		return Transform2D(Vector2(k, 0), Vector2(0, k), -p0 * k)
	var d := p1 - p0; var dd := d.dot(d)
	if dd == 0.0: return Transform2D(Vector2.ZERO, Vector2.ZERO, Vector2(0, 1e6))
	return Transform2D(Vector2(d.x / dd, 0), Vector2(d.y / dd, 0), Vector2(-p0.dot(d) / dd, 1e6))

func uv(p: Vector2) -> Vector2:
	if radial: return (p - p0) / maxf(r1, 0.0001)
	var d := p1 - p0; var dd := d.dot(d)
	return Vector2(0.0 if dd == 0.0 else (p - p0).dot(d) / dd, 1e6)
