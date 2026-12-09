extends "res://art/art.gd"
## Hand-optimised versions of the hottest generated art routines (art.gd is regenerated
## from art.js by tools/js2gd, so overrides live here). Same look, far fewer draw calls.

var _bld_cache := {}

## Skyline: each building is rendered once into a small offscreen canvas and then blitted,
## instead of ~100 rectangles per building per frame. The antenna beacon still blinks live.
func city(g = null, off = null, base = null, col = null, seed_ = null, lights = null, t = null, _a7 = null):
	var o: float = off; var b: float = base; var sd: float = seed_; var tt: float = t if t != null else 0.0
	var lit := _truthy(lights)
	var hi = shade(col, 0.035); var lo = shade(col, -0.3)
	var first := floorf(o / 30.0); var fx := fmod(o, 30.0)
	for i in range(-1, 14):
		var bx := i * 30.0 - fx
		var id := i + first + sd
		var bh: float = 30.0 + hash_(id) * 60.0
		var bw: float = 22.0 + hash_(id + 9.0) * 12.0
		var top := b - bh
		var c: Canvas = _building(id, b, col, hi, lo, lit, bw, bh, top)
		g.drawImage(c, roundf(bx) - 2.0, floorf(top) - 20.0)
		if lit and floorf(hash_(id + 17.0) * 6.0) == 2.0 and sin(tt * 2.0 + id) > 0.6:
			R(g, bx + bw * 0.6, top - 19.0, 1.0, 1.0, "#c02020")

func _building(id: float, base: float, col, hi, lo, lit: bool, bw: float, bh: float, top_abs: float) -> Canvas:
	var key := "%s|%s|%s|%s" % [id, base, col, lit]
	var c: Canvas = _bld_cache.get(key)
	if c: return c
	c = Canvas.new(); c.width = int(bw) + 6; c.height = int(bh) + 26
	var g: Ctx = c.getContext("2d")
	var bx := 2.0
	var top := 20.0 + (top_abs - floorf(top_abs))   # keep the sub-pixel row phase of the original
	var lb := top + bh                                # local base line
	var rt := floorf(hash_(id + 17.0) * 6.0)
	R(g, bx, top, bw, bh + 2.0, col)
	R(g, bx + bw - 2.0, top, 2.0, bh + 2.0, lo)
	R(g, bx, top, 1.0, bh + 2.0, hi)
	var ly := top + 14.0
	while ly < lb - 6.0:
		R(g, bx, ly, bw, 1.0, hi)
		ly += 16.0 + floorf(hash_(id + 3.0) * 8.0)
	if rt == 0.0:
		R(g, bx - 1.0, top - 2.0, bw + 2.0, 2.0, hi)
	elif rt == 1.0:
		var wx0 := bx + bw * 0.3
		R(g, wx0, top - 4.0, 1.0, 4.0, col); R(g, wx0 + 7.0, top - 4.0, 1.0, 4.0, col); R(g, wx0 - 1.0, top - 12.0, 10.0, 8.0, col)
		g.fillStyle = col; g.beginPath(); g.moveTo(wx0 - 2.0, top - 12.0); g.lineTo(wx0 + 4.0, top - 17.0); g.lineTo(wx0 + 10.0, top - 12.0); g.fill()
		R(g, wx0 - 1.0, top - 9.0, 10.0, 1.0, hi)
	elif rt == 2.0:
		var ax := bx + bw * 0.6
		R(g, ax, top - 18.0, 1.0, 18.0, col); R(g, ax - 2.0, top - 12.0, 5.0, 1.0, col); R(g, ax - 3.0, top - 7.0, 7.0, 1.0, col)
	elif rt == 3.0:
		R(g, bx + 4.0, top - 8.0, bw - 8.0, 8.0, col); R(g, bx + 8.0, top - 13.0, bw - 16.0, 5.0, col); R(g, bx + 4.0, top - 8.0, bw - 8.0, 1.0, hi)
	elif rt == 4.0:
		g.fillStyle = col; g.beginPath(); g.moveTo(bx, top); g.lineTo(bx + bw / 2.0, top - 10.0); g.lineTo(bx + bw, top); g.fill()
	else:
		R(g, bx + 3.0, top - 5.0, 4.0, 5.0, col); R(g, bx + bw - 9.0, top - 3.0, 6.0, 3.0, col)
	if lit:
		var wy := top + 5.0
		while wy < lb - 4.0:
			var wx := bx + 3.0
			while wx < bx + bw - 3.0:
				var hv: float = hash_(wx * 3.1 + (wy - top) * 7.7 + id * 13.0)
				if hv > 0.86:
					R(g, wx, wy, 2.0, 3.0, "#7a6a32" if hv > 0.93 else "#3a4250")
					R(g, wx, wy + 2.0, 2.0, 1.0, "#5a4a22" if hv > 0.93 else "#2a3040")
				elif hv < 0.3:
					R(g, wx, wy, 2.0, 3.0, lo)
				wx += 5.0
			wy += 7.0
	_bld_cache[key] = c
	return c

## Brick facades: the wall and its ~230 mortar joints are cached per size; the windows,
## awning and flickering sign are drawn live exactly as in art.gd.
var _brick_cache := {}
func facade(g = null, o = null, style = null, t = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	if not _eq(style, "brick"): return super(g, o, style, t)
	var ox: float = _g(o, "x"); var cx := ox + 11.0
	var w: float = _or(_g(o, "fw"), 96.0)
	var x0 := roundf(cx - w / 2.0)
	var top: float = _or(_g(o, "ftop"), 26.0)
	g.drawImage(_brick_wall(w, top), x0, top)
	R(g, x0 - 3.0, top - 5.0, w + 6.0, 6.0, "#160e0b")
	R(g, x0 - 3.0, top - 5.0, w + 6.0, 1.0, "#3a2a22")
	R(g, x0 - 2.0, top + 30.0, w + 4.0, 2.0, "#1a100d")
	var rows := [top + 8.0, top + 38.0]
	for r in 2:
		var wy: float = rows[r]
		for k in 4:
			var wx := x0 + 8.0 + k * ((w - 24.0) / 3.0)
			if r == 1 and absf(wx + 6.0 - cx) < 16.0: continue
			var lit: bool = hash_(ox * 3.0 + k + r * 7.0) > 0.55
			R(g, wx - 1.0, wy - 1.0, 14.0, 20.0, "#120b09")
			R(g, wx, wy, 12.0, 18.0, "#6a5424" if lit else "#0b0f18")
			if lit: R(g, wx, wy, 12.0, 6.0, "#7a6430")
			R(g, wx + 5.0, wy, 2.0, 18.0, "#120b09")
			R(g, wx, wy + 8.0, 12.0, 2.0, "#120b09")
			R(g, wx - 2.0, wy + 18.0, 16.0, 2.0, "#3a2a22")
	g.fillStyle = "#1a0d0d"; g.beginPath(); g.moveTo(cx - 17.0, 86.0); g.lineTo(cx + 17.0, 86.0); g.lineTo(cx + 20.0, 92.0); g.lineTo(cx - 20.0, 92.0); g.fill()
	var sign = _g(o, "sign")
	for i in 8: R(g, cx - 18.0 + i * 5.0, 88.0, 2.0, 4.0, "#1e4a4a" if sign else "#4a1616")
	R(g, cx - 16.0, 72.0, 32.0, 9.0, "#0c0c0c")
	R(g, cx - 15.0, 73.0, 30.0, 7.0, _or(sign, "#7a2020"))
	if sin(float(t) * 7.0 + ox) > -0.85: R(g, cx - 12.0, 75.0, 24.0, 3.0, shade(_or(sign, "#7a2020"), 0.5))
	R(g, cx - 16.0, WALLB, 32.0, 2.0, "#2a2626")
	R(g, cx - 14.0, WALLB + 2.0, 28.0, 2.0, "#222")
	R(g, cx - 1.0, 80.0, 3.0, 4.0, "#222")
	R(g, cx - 2.0, 84.0, 5.0, 3.0, "#ffe6a0")

func _brick_wall(w: float, top: float) -> Canvas:
	var key := "%s|%s" % [w, top]
	var c: Canvas = _brick_cache.get(key)
	if c: return c
	c = Canvas.new(); c.width = int(ceilf(w)); c.height = int(ceilf(WALLB - top))
	var g: Ctx = c.getContext("2d")
	R(g, 0.0, 0.0, w, WALLB - top, "#2a1915")
	for y in range(int(top + 2.0), int(ceilf(WALLB)), 5):
		R(g, 0.0, y - top, w, 1.0, "#1e120f")
		var i := int(fmod(y / 5.0, 2.0) * 5.0)
		while i < ceilf(w):
			R(g, i, y - top - 4.0, 1.0, 4.0, "#1e120f"); i += 10
	_brick_cache[key] = c
	return c

## Indoor walls: the patterned wall (stripes, panels, tiles, bricks, foam, curtains and the
## dark streaks) depends only on world x, so each room's wall is rendered once and scrolled.
## Ceiling, trims, floor perspective lines and room details stay live as in art.gd.
var _wall_cache := {}
func drawRoomBG(g = null, room = null, cam = null, t = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var th = _or(_at(TH, _g(room, "theme")), _g(TH, "apartment"))
	if _g(th, "out"): return super(g, room, cam, t)
	var c: float = cam
	g.drawImage(_wall_layer(room, th), -roundf(c) - 32.0, 0.0)
	R(g, 0.0, 0.0, W, 18.0, _g(th, "ceil"))
	R(g, 0.0, 17.0, W, 2.0, _g(th, "trim"))
	R(g, 0.0, WALLB - 8.0, W, 8.0, _g(th, "trim"))
	R(g, 0.0, WALLB, W, H - WALLB, _g(th, "floor"))
	g.save(); g.translate(-roundf(c), 0.0)
	var x0 := floorf(c / 16.0) * 16.0 - 16.0; var x1 := c + W + 16.0
	g.fillStyle = _g(th, "fl")
	for x in range(int(x0), int(ceilf(x1)), 20):
		var sk := (x - c - 160.0) * 0.35
		g.beginPath(); g.moveTo(x, WALLB); g.lineTo(x + 1.0, WALLB); g.lineTo(x + 1.0 + sk, H); g.lineTo(x + sk, H); g.fill()
	g.restore()
	roomDetail(g, room, cam, t, th)

func _wall_layer(room, th) -> Canvas:
	var rw: float = _or(_g(room, "w"), W)
	var key := "%s|%s" % [_g(room, "theme"), rw]
	var cv: Canvas = _wall_cache.get(key)
	if cv: return cv
	cv = Canvas.new(); cv.width = int(rw) + 64; cv.height = int(WALLB)
	var g: Ctx = cv.getContext("2d")
	g.translate(32.0, 0.0)
	var x0 := -32.0; var x1 := rw + 32.0
	R(g, x0, 0.0, x1 - x0, WALLB, _g(th, "wall"))
	var pat = _g(th, "pat"); var pc = _g(th, "pc")
	# the original grid starts at a multiple of 16 left of the view: keep the same phase
	var s10 := -16.0 - 10.0 * 2.0; var s12 := -16.0 - 12.0 * 2.0
	match pat:
		"stripes":
			for x in range(int(s12), int(x1), 12): R(g, x, 18.0, 4.0, WALLB - 18.0, pc)
		"panels":
			for x in range(int(x0), int(x1), 32):
				R(g, x, 18.0, 1.0, WALLB - 18.0, pc); R(g, x + 4.0, 30.0, 24.0, 50.0, pc); R(g, x + 5.0, 31.0, 22.0, 48.0, _g(th, "wall"))
			R(g, x0, 96.0, x1 - x0, 2.0, _g(th, "trim"))
		"tiles":
			for x in range(int(s10), int(x1), 10):
				R(g, x, 18.0, 1.0, WALLB - 18.0, pc)
				for y in range(18, int(ceilf(WALLB)), 10): R(g, x, y, 10.0, 1.0, pc)
		"bricks":
			for y in range(18, int(ceilf(WALLB)), 8):
				for x in range(int(x0 + fmod(y / 8.0, 2.0) * 8.0), int(x1), 16):
					R(g, x, y, 15.0, 7.0, pc)
					if hash_(x * 1.3 + y) > 0.9: R(g, x + 2.0, y + 2.0, 4.0, 3.0, "#0e0c0a")
		"foam":
			for x in range(int(x0), int(x1), 8):
				for y in range(20, int(ceilf(WALLB - 10.0)), 8): R(g, x + fmod(y / 8.0, 2.0) * 4.0, y, 4.0, 4.0, pc)
		"curtain":
			for x in range(int(s10), int(x1), 10):
				R(g, x, 18.0, 5.0, WALLB - 18.0, pc); R(g, x + 5.0, 18.0, 1.0, WALLB - 18.0, "#1e0a0b")
	g.fillStyle = "rgba(0,0,0,0.25)"
	for x in range(int(x0), int(x1), 16):
		if hash_(x * 0.37 + 5.0) > 0.82: g.fillRect(x, 18.0, 6.0 + hash_(x) * 8.0, 20.0 + hash_(x + 1.0) * 60.0)
	_wall_cache[key] = cv
	return cv

## Lakeside: same scene as art.gd, but grass blades and reeds are batched into a few
## multiline commands and per-frame colours are built as Color values, not parsed strings.
func _quad_seg(out: PackedVector2Array, p0: Vector2, c: Vector2, p1: Vector2) -> void:
	var prev := p0
	for i in range(1, 4):
		var u := i / 3.0; var v := 1.0 - u
		var p := p0 * v * v + c * 2.0 * v * u + p1 * u * u
		out.append(prev); out.append(p); prev = p

func lakeside(g = null, room = null, cam = null, t = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c: float = cam; var tt: float = t; var lhz: float = LHZ
	if not LSKY:
		LSKY = Canvas.new(); LSKY.width = W; LSKY.height = lhz; LSG = LSKY.getContext("2d")
	lakeSky(LSG, cam, t)
	g.drawImage(LSKY, 0.0, 0.0)
	var wg: Grad = g.createLinearGradient(0.0, lhz, 0.0, H)
	wg.addColorStop(0.0, "#0e1626"); wg.addColorStop(1.0, "#04070c")
	g.fillStyle = wg; g.fillRect(0.0, lhz, W, H - lhz)
	var depth := H - lhz
	for y in range(int(lhz + 1.0), int(ceilf(H))):
		var k := (y - lhz) / depth
		var sy := lhz - 2.0 - (y - lhz) * 2.6
		if sy < 0.0: break
		var dx := sin(tt * 1.4 + y * 0.55) * (0.4 + k * 2.6) + sin(tt * 7.0 + y * 2.1) * 0.5 * k
		g.alpha = 0.6 * (1.0 - k * 0.5)
		g.drawImage(LSKY, 0.0, floorf(sy), W, 1.0, roundf(dx), y, W, 1.0)
	g.alpha = 1.0
	g.fillStyle = "rgba(8,16,32,0.32)"; g.fillRect(0.0, lhz, W, H - lhz)
	var mx := 236.0 - c * 0.03
	var msp: Canvas = halfMoonSprite(10.0)
	var mry := lhz + (lhz - 2.0 - 30.0) / 2.6
	g.comp = "lighter"
	for r2 in range(-9, 10):
		var srow := 11.0 - r2
		var yy := roundf(mry + r2 * 0.75 * 1.6)
		var wob := sin(tt * 2.2 + r2 * 1.3) * 1.6 + sin(tt * 6.0 + r2 * 3.1) * 0.7
		if sin(tt * 4.0 + r2 * 2.7) < -0.75: continue
		g.alpha = 0.55 - absf(r2) * 0.025
		g.drawImage(msp, 0.0, srow, msp.width, 1.0, roundf(mx - msp.width / 2.0 + wob), yy, msp.width + 1.0, 1.0)
	g.alpha = 1.0; g.comp = "source-over"
	var rg2: Grad = g.createRadialGradient(mx, mry, 2.0, mx, mry, 30.0)
	rg2.addColorStop(0.0, "rgba(170,185,210,0.14)"); rg2.addColorStop(1.0, "rgba(0,0,0,0)")
	g.save(); g.translate(mx, mry); g.scale(1.6, 0.4); g.translate(-mx, -mry)
	g.fillStyle = rg2; g.fillRect(mx - 30.0, mry - 30.0, 60.0, 60.0); g.restore()
	for j in 60:   # glints in the moon path
		var tf := floorf(tt * 6.0 + hash_(j) * 6.0)
		var gy := lhz + 2.0 + floorf(hash_(j * 3.1) * (H - lhz - 2.0))
		var kk := (gy - lhz) / (H - lhz)
		var gw: float = 1.0 + hash_(j * 7.0 + tf) * (2.0 + kk * 8.0)
		var ga: float = (0.55 - kk * 0.4) * hash_(j * 11.0 + tf)
		if ga > 0.08:
			g.fillStyle = Color(225 / 255.0, 228 / 255.0, 210 / 255.0, ga)
			g.fillRect(roundf(mx + (hash_(j * 5.0 + tf) - 0.5) * (4.0 + kk * 26.0) + sin(tt * 1.4 + gy * 0.55) * 2.0), gy, maxf(1.0, roundf(gw)), 1.0)
	g.line_width = 1.0
	for j in 26:   # rain rings
		var cyc: float = tt * 0.8 + hash_(j * 7.0)
		var ph := fmod(cyc, 1.0); var gen := floorf(cyc)
		var rx: float = hash_(j * 13.0 + gen * 3.3) * W
		var ry: float = lhz + 3.0 + hash_(j * 5.0 + gen * 1.7) * (H - lhz - 4.0)
		var rr := 1.0 + ph * (3.0 + (ry - lhz) * 0.09)
		g.strokeStyle = Color(170 / 255.0, 185 / 255.0, 210 / 255.0, (1.0 - ph) * 0.45)
		g.beginPath(); g.ellipse(rx, ry, rr, rr * 0.28, 0.0, 0.0, 6.2832); g.stroke()
		if ph < 0.12: R(g, rx, ry - 2.0, 1.0, 2.0, "rgba(200,210,230,0.6)")
	var shore: float = 1e9 if _g(room, "shore") == null else float(_g(room, "shore"))
	g.save(); g.translate(-roundf(c), 0.0)
	var bx1 := minf(c + W + 10.0, shore)
	if bx1 > c - 10.0:
		g.fillStyle = "#121a10"; g.beginPath(); g.moveTo(c - 10.0, 141.0)
		for x in range(int(c - 10.0), int(floorf(bx1)) + 1, 4): g.lineTo(x, 140.0 + sin(x * 0.11) * 1.2)
		g.lineTo(bx1 + 6.0, 150.0); g.lineTo(bx1 + 10.0, H); g.lineTo(c - 10.0, H); g.closePath(); g.fill()
		var bg2: Grad = g.createLinearGradient(0.0, 140.0, 0.0, H)
		bg2.addColorStop(0.0, "rgba(30,44,28,0.6)"); bg2.addColorStop(1.0, "rgba(0,0,0,0.5)")
		g.fillStyle = bg2; g.fillRect(c - 10.0, 140.0, bx1 - c + 20.0, H - 140.0)
		R(g, c - 10.0, 141.0, bx1 - c + 10.0, 1.0, "#1e2a1c")
		var blades := [PackedVector2Array(), PackedVector2Array(), PackedVector2Array()]   # lit, dark A, dark B
		var x0 := floorf((c - 10.0) / 3.0) * 3.0
		for x in range(int(x0), int(ceilf(bx1)), 3):
			var n2 := 2 if hash_(x * 0.37) > 0.5 else 1
			for b in n2:
				var gx: float = x + hash_(x + b * 7.0) * 3.0
				var gyb: float = 141.0 + hash_(x * 1.9 + b) * 37.0
				var gh: float = 3.0 + hash_(x * 2.3 + b) * (9.0 if gyb < 150.0 else 6.0)
				var sw := sin(tt * 1.6 + gx * 0.2) * 1.2 + sin(tt * 4.0 + gx) * 0.3
				var which := 0 if hash_(x + b * 3.0) > 0.6 else (1 if hash_(gx) > 0.5 else 2)
				_quad_seg(blades[which], Vector2(gx, gyb), Vector2(gx + sw * 0.3, gyb - gh * 0.6), Vector2(gx + sw, gyb - gh))
		g.multiline(blades[0], Color("#3a4c36")); g.multiline(blades[1], Color("#1c2a1a")); g.multiline(blades[2], Color("#24321e"))
		var stems := PackedVector2Array(); var leaves := PackedVector2Array()
		for x in range(int(floorf((c - 20.0) / 37.0) * 37.0), int(ceilf(bx1 - 6.0)), 37):
			if hash_(x * 0.7) < 0.35: continue
			for b in 4:
				var rxx: float = x + b * 3.0 + hash_(x + b) * 2.0
				var rh: float = 16.0 + hash_(x * 3.0 + b) * 12.0
				var rs := sin(tt * 1.2 + rxx * 0.15) * 2.2
				_quad_seg(stems, Vector2(rxx, 145.0), Vector2(rxx + rs * 0.4, 145.0 - rh * 0.6), Vector2(rxx + rs, 145.0 - rh))
				if b % 2 == 0:
					g.fillStyle = "#2a1c12"; g.save(); g.translate(rxx + rs * 0.92, 145.0 - rh * 0.92); g.rotate(rs * 0.06); g.fillRect(-1.0, -3.0, 2.5, 6.0); g.restore()
				_quad_seg(leaves, Vector2(rxx, 145.0), Vector2(rxx - 3.0, 140.0), Vector2(rxx - 5.0 + rs * 0.5, 132.0 + b))
		g.multiline(stems, Color("#1a2416")); g.multiline(leaves, Color("#223020"))
	g.restore()

## Static noise frames, generated natively (the per-pixel script loop took ~0.4 s): random grey
## values at half width, stretched with nearest filtering so pixels come in pairs as before.
func makeNoise(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	NZ = []
	var cr := Crypto.new()
	for k in 4:
		var im := Image.create_from_data(int(W / 2), int(H), false, Image.FORMAT_L8, cr.generate_random_bytes(int(W / 2 * H)))
		im.resize(int(W), int(H), Image.INTERPOLATE_NEAREST)
		im.convert(Image.FORMAT_RGBA8)
		var c := Canvas.new(); c.width = W; c.height = H; c.set_image(im)
		NZ.append(c)
