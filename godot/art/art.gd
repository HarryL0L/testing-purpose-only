extends Node
## Generated from art.js by tools/js2gd (then hand-fixed where noted). Procedural pixel art for Dead Air.
# gdlint: disable
const W = 320.0
const H = 180.0
const FLOOR = 150.0
const WALLB = 140.0
var lightning: Variant = null
var player: Variant = null
var TH: Variant = null
var MOONC: Variant = null
var TREEC: Variant = null
var NZ: Variant = null
var HMOON: Variant = null
var CLOUDS: Variant = null
var LSKY: Variant = null
var LSG: Variant = null
var LHZ: Variant = null
var GRAIN: Variant = null
var SC: Variant = null
var ELIAS: Variant = null
var REYES: Variant = null
var HALLOWAY: Variant = null
var CAPTAIN: Variant = null
var AMES: Variant = null
var LOU: Variant = null
var COP: Variant = null
var CLARA: Variant = null
var P: Variant = null
var L: Variant = null
var SHW: Variant = null
var FACADE: Variant = null
var S: Variant = null
var HC: Variant = null
var HG: Variant = null
var cam: Variant = null

func R(g = null, x = null, y = null, w = null, h = null, c = null, _a6 = null, _a7 = null):
	g.fillStyle = c
	g.fillRect(roundf(x), roundf(y), roundf(w), roundf(h))

func hash_(n = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	n = (sin(((n * 127.1) + 311.7)) * 43758.5453)
	return (n - floorf(n))

func E(g = null, cx = null, cy = null, rx = null, ry = null, c = null, _a6 = null, _a7 = null):
	g.fillStyle = c
	g.beginPath()
	g.ellipse(roundf(cx), roundf(cy), rx, ry, 0.0, 0.0, 6.2832)
	g.fill()

func Q(g = null, c = null, pts = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	g.fillStyle = c
	g.beginPath()
	g.moveTo(pts[0], pts[1])
	for i in range(2, int(ceilf(_len(pts))), 2):
		g.lineTo(pts[i], _at(pts, (i + 1.0)))
	g.closePath()
	g.fill()

func sky(g = null, c1 = null, c2 = null, y0 = null, y1 = null, _a5 = null, _a6 = null, _a7 = null):
	var gr
	gr = g.createLinearGradient(0.0, y0, 0.0, y1)
	gr.addColorStop(0.0, c1)
	gr.addColorStop(1.0, c2)
	g.fillStyle = gr
	g.fillRect(0.0, y0, W, (y1 - y0))

func moonSprite(r = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var n; var c; var cg; var id; var d; var cr; var u; var v; var dd; var b; var mare; var dx; var dy; var q; var a; var o
	if _at(MOONC, r):
		return _at(MOONC, r)
	n = ((r * 2.0) + 2.0)
	c = Canvas.new()
	c.height = n
	c.width = c.height
	cg = c.getContext("2d")
	id = cg.createImageData(n, n)
	d = id.data
	cr = [[-0.35, -0.2, 0.32], [0.3, 0.25, 0.22], [0.1, -0.45, 0.16], [-0.15, 0.4, 0.2], [0.45, -0.2, 0.12]]
	for py in range(0, int(ceilf(n))):
		for px in range(0, int(ceilf(n))):
			u = (((px + 0.5) - (n / 2.0)) / float(r))
			v = (((py + 0.5) - (n / 2.0)) / float(r))
			dd = ((u * u) + (v * v))
			if (dd > 1.0):
				continue
			b = (((0.92 - (dd * 0.28)) + (u * -0.06)) + (v * -0.04))
			mare = ((sin(((u * 3.1) + 1.3)) * cos(((v * 2.7) - 0.4))) + (sin(((u * 5.3) - (v * 4.1))) * 0.4))
			if (mare > 0.45):
				b -= 0.16
			elif (mare > 0.25):
				b -= 0.07
			for k in range(0, int(ceilf(_len(cr)))):
				dx = (u - cr[k][0])
				dy = (v - cr[k][1])
				q = (sqrt(((dx * dx) + (dy * dy))) / float(cr[k][2]))
				if (q < 0.75):
					b -= 0.1
				elif ((q < 1.0) and (_add(dx, dy) < 0.0)):
					b += 0.06
			b += ((hash_(((px * 13.0) + (py * 7.0))) - 0.5) * 0.05)
			a = (200.0 if (dd > 0.86) else 255.0)
			o = (((py * n) + px) * 4.0)
			d[_ix(o)] = (215.0 * b)
			d[_ix((o + 1.0))] = (210.0 * b)
			d[_ix((o + 2.0))] = (188.0 * b)
			d[_ix((o + 3.0))] = a
	cg.putImageData(id, 0.0, 0.0)
	MOONC[_ix(r)] = c
	return MOONC[_ix(r)]

func moon(g = null, x = null, y = null, r = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var gr; var sp
	gr = g.createRadialGradient(x, y, (r * 0.8), x, y, (r * 6.0))
	gr.addColorStop(0.0, "rgba(200,200,180,0.22)")
	gr.addColorStop(0.4, "rgba(150,160,170,0.07)")
	gr.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = gr
	g.fillRect((x - (r * 6.0)), (y - (r * 6.0)), (r * 12.0), (r * 12.0))
	sp = moonSprite(r)
	g.drawImage(sp, roundf((x - (_g(sp, "width") / 2.0))), roundf((y - (_g(sp, "height") / 2.0))))

func city(g = null, off = null, base = null, col = null, seed_ = null, lights = null, t = null, _a7 = null):
	var hi; var lo; var bx; var id; var bh; var bw; var top; var rt; var ly; var wx0; var ax; var hv
	hi = shade(col, 0.035)
	lo = shade(col, -0.3)
	for i in range(int(-1.0), 14):
		bx = ((i * 30.0) - fmod(off, 30.0))
		id = ((i + floorf((off / 30.0))) + seed_)
		bh = (30.0 + (hash_(id) * 60.0))
		bw = (22.0 + (hash_((id + 9.0)) * 12.0))
		top = (base - bh)
		rt = floorf((hash_((id + 17.0)) * 6.0))
		R(g, bx, top, bw, (bh + 2.0), col)
		R(g, (_add(bx, bw) - 2.0), top, 2.0, (bh + 2.0), lo)
		R(g, bx, top, 1.0, (bh + 2.0), hi)
		ly = (top + 14.0)
		while (ly < (base - 6.0)):
			R(g, bx, ly, bw, 1.0, hi)
			ly += (16.0 + floorf((hash_((id + 3.0)) * 8.0)))
		if (rt == 0.0):
			R(g, (bx - 1.0), (top - 2.0), (bw + 2.0), 2.0, hi)
		elif (rt == 1.0):
			wx0 = (bx + (bw * 0.3))
			R(g, wx0, (top - 4.0), 1.0, 4.0, col)
			R(g, (wx0 + 7.0), (top - 4.0), 1.0, 4.0, col)
			R(g, (wx0 - 1.0), (top - 12.0), 10.0, 8.0, col)
			g.fillStyle = col
			g.beginPath()
			g.moveTo((wx0 - 2.0), (top - 12.0))
			g.lineTo((wx0 + 4.0), (top - 17.0))
			g.lineTo((wx0 + 10.0), (top - 12.0))
			g.fill()
			R(g, (wx0 - 1.0), (top - 9.0), 10.0, 1.0, hi)
		elif (rt == 2.0):
			ax = (bx + (bw * 0.6))
			R(g, ax, (top - 18.0), 1.0, 18.0, col)
			R(g, (ax - 2.0), (top - 12.0), 5.0, 1.0, col)
			R(g, (ax - 3.0), (top - 7.0), 7.0, 1.0, col)
			if (lights and (sin(((t * 2.0) + id)) > 0.6)):
				R(g, ax, (top - 19.0), 1.0, 1.0, "#c02020")
		elif (rt == 3.0):
			R(g, (bx + 4.0), (top - 8.0), (bw - 8.0), 8.0, col)
			R(g, (bx + 8.0), (top - 13.0), (bw - 16.0), 5.0, col)
			R(g, (bx + 4.0), (top - 8.0), (bw - 8.0), 1.0, hi)
		elif (rt == 4.0):
			g.fillStyle = col
			g.beginPath()
			g.moveTo(bx, top)
			g.lineTo((bx + (bw / 2.0)), (top - 10.0))
			g.lineTo(_add(bx, bw), top)
			g.fill()
		else:
			R(g, (bx + 3.0), (top - 5.0), 4.0, 5.0, col)
			R(g, (_add(bx, bw) - 9.0), (top - 3.0), 6.0, 3.0, col)
		if lights:
			for wy in range(int((top + 5.0)), int(ceilf((base - 4.0))), 7):
				for wx in range(int((bx + 3.0)), int(ceilf((_add(bx, bw) - 3.0))), 5):
					hv = hash_((((wx * 3.1) + (wy * 7.7)) + id))
					if (hv > 0.86):
						R(g, wx, wy, 2.0, 3.0, ("#7a6a32" if (hv > 0.93) else "#3a4250"))
						R(g, wx, (wy + 2.0), 2.0, 1.0, ("#5a4a22" if (hv > 0.93) else "#2a3040"))
					elif (hv < 0.3):
						R(g, wx, wy, 2.0, 3.0, lo)

func limb(g = null, x = null, y = null, a = null, len_ = null, d = null, v = null, _a7 = null):
	var ex; var ey; var st; var th
	ex = (x + (cos(a) * len_))
	ey = (y + (sin(a) * len_))
	st = max(1.0, ceilf(len_))
	th = max(1.0, (d * 0.7))
	for i in range(0, int(floorf(st)) + 1):
		g.fillRect(roundf(((x + (((ex - x) * i) / float(st))) - (th / 2.0))), roundf((y + (((ey - y) * i) / float(st)))), roundf(th), (1.0 + (1.0 if (d > 2.0) else 0.0)))
	if (d > 1.0):
		limb(g, ex, ey, ((a - 0.35) - (hash_(_add((v + (d * 3.1)), len_)) * 0.4)), (len_ * 0.72), (d - 1.0), (v + 1.7))
		limb(g, ex, ey, ((a + 0.3) + (hash_(_add(((v * 2.0) + d), len_)) * 0.45)), (len_ * 0.68), (d - 1.0), (v + 3.1))
		if (hash_(_add(v, d)) > 0.5):
			limb(g, ex, ey, (a + ((hash_((v * 5.0)) - 0.5) * 0.3)), (len_ * 0.6), (d - 1.0), (v + 5.3))

func treeSprite(col = null, scale_ = null, v = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var key; var h; var w; var c; var g; var rim; var dk; var cx; var tw; var tiers; var trunkH; var ch; var lean; var k; var tier; var hw; var mid; var jl; var jr; var xl; var xr
	key = (_s(col) + "|" + _s(scale_) + "|" + _s(v))
	if _at(TREEC, key):
		return _at(TREEC, key)
	h = roundf(((52.0 + (hash_(((v * 3.3) + 1.0)) * 48.0)) * scale_))
	w = (roundf((h * 0.6)) + 8.0)
	c = Canvas.new()
	c.width = w
	c.height = (h + 2.0)
	g = c.getContext("2d")
	rim = shade(col, 0.07)
	dk = shade(col, -0.35)
	cx = floorf((w / 2.0))
	if (fmod(v, 7.0) == 6.0):
		g.fillStyle = col
		tw = max(2.0, roundf((3.0 * scale_)))
		g.fillRect((cx - (tw / 2.0)), roundf((h * 0.45)), tw, (roundf((h * 0.55)) + 2.0))
		limb(g, cx, (h * 0.5), (-1.57 + ((hash_(v) - 0.5) * 0.3)), (h * 0.22), 4.0, v)
		limb(g, cx, (h * 0.62), -2.3, (h * 0.16), 3.0, (v + 9.0))
		limb(g, cx, (h * 0.58), -0.8, (h * 0.17), 3.0, (v + 4.0))
	else:
		tiers = (4.0 + fmod(v, 3.0))
		trunkH = max(3.0, roundf((h * 0.1)))
		ch = (h - trunkH)
		lean = ((hash_((v * 9.0)) - 0.5) * 3.0)
		g.fillStyle = dk
		g.fillRect((cx - max(1.0, roundf((scale_ * 1.5)))), (ch - 2.0), max(2.0, roundf((scale_ * 3.0))), (trunkH + 4.0))
		for y in range(0, int(ceilf(ch))):
			k = (y / float(ch))
			tier = fmod(((k * tiers) + 0.15), 1.0)
			hw = ((1.0 + (k * ((w / 2.0) - 3.0))) * (0.42 + (0.58 * pow(tier, 0.8))))
			mid = (cx + (lean * (1.0 - k)))
			jl = (((hash_(((v * 13.0) + (y * 1.7))) - 0.5) * 2.6) * k)
			jr = (((hash_(((v * 7.0) + (y * 2.3))) - 0.5) * 2.6) * k)
			xl = roundf(((mid - hw) + jl))
			xr = roundf(_add(_add(mid, hw), jr))
			g.fillStyle = col
			g.fillRect(xl, y, max(1.0, (xr - xl)), 1.0)
			if ((tier > 0.82) and (k > 0.12)):
				g.fillRect((xl - 1.0), (y + 1.0), 2.0, 1.0)
				g.fillRect((xr - 1.0), (y + 1.0), 2.0, 1.0)
				if (hash_((v + y)) > 0.5):
					g.fillRect((xl - 2.0), (y + 2.0), 1.0, 1.0)
					g.fillRect((xr + 1.0), (y + 2.0), 1.0, 1.0)
			if ((tier < 0.22) and (k > 0.1)):
				g.fillStyle = dk
				g.fillRect((xl + 2.0), y, max(0.0, ((xr - xl) - 4.0)), 1.0)
			if (tier > 0.4):
				g.fillStyle = rim
				g.fillRect((xr - 2.0), y, 2.0, 1.0)
	TREEC[_ix(key)] = c
	return TREEC[_ix(key)]

func trees(g = null, off = null, base = null, col = null, seed_ = null, scale_ = null, _a6 = null, _a7 = null):
	var id; var tx; var sp
	for i in range(int(-2.0), 17):
		id = ((i + floorf((off / 24.0))) + seed_)
		tx = (((i * 24.0) - fmod(off, 24.0)) + (hash_(id) * 10.0))
		sp = treeSprite(col, scale_, floorf((hash_((id + 5.0)) * 14.0)))
		g.drawImage(sp, roundf(((tx + 5.0) - (_g(sp, "width") / 2.0))), roundf(((base - _g(sp, "height")) + 2.0)))

func rain(g = null, t = null, n = null, a = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var y
	g.fillStyle = ("rgba(150,160,190," + _s(_or(a, 0.25)) + ")")
	for i in range(0, int(ceilf(_or(n, 80.0)))):
		x = fmod(((hash_(i) * W) + (t * 40.0)), W)
		y = fmod(((hash_((i + 99.0)) * H) + (t * (260.0 + (hash_((i + 7.0)) * 80.0)))), H)
		g.fillRect(int(x), int(y), 1.0, 4.0)

func makeNoise(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var cg; var id; var d; var v
	NZ = []
	for k in range(0, 4):
		c = Canvas.new()
		c.width = W
		c.height = H
		cg = c.getContext("2d")
		id = cg.createImageData(W, H)
		d = id.data
		for i in range(0, int(ceilf(_len(d))), 4):
			v = (randf() * 255.0)
			if fmod(fmod((i / 4.0), W), 2.0):
				v = _at(d, (i - 4.0))
			d[_ix((i + 2.0))] = v
			d[_ix((i + 1.0))] = _at(d, (i + 2.0))
			d[i] = _at(d, (i + 1.0))
			d[_ix((i + 3.0))] = 255.0
		cg.putImageData(id, 0.0, 0.0)
		NZ.append(c)

func staticNoise(g = null, a = null, x = null, y = null, w = null, h = null, _a6 = null, _a7 = null):
	var c; var sx; var sy; var pa
	if not NZ:
		makeNoise()
	x = _or(x, 0.0)
	y = _or(y, 0.0)
	w = _or(w, W)
	h = _or(h, H)
	c = _at(NZ, int((randf() * 4.0)))
	sx = int((randf() * (W - w)))
	sy = int((randf() * (H - h)))
	pa = g.alpha
	g.alpha = min(1.0, a)
	g.drawImage(c, sx, sy, w, h, int(x), int(y), int(w), int(h))
	g.alpha = pa

func tentSil(g = null, x = null, by = null, w = null, h = null, col = null, t = null, _a7 = null):
	var top; var ry
	top = (by - h)
	ry = (top + (h * 0.38))
	g.fillStyle = col
	g.beginPath()
	g.moveTo(x, by)
	g.lineTo((x + 2.0), ry)
	g.quadraticCurveTo((x + (w * 0.3)), (ry - 2.0), (x + (w / 2.0)), top)
	g.quadraticCurveTo((x + (w * 0.7)), (ry - 2.0), (_add(x, w) - 2.0), ry)
	g.lineTo(_add(x, w), by)
	g.closePath()
	g.fill()
	for i in range(0, 6):
		g.beginPath()
		g.arc(((x + 2.0) + (((i + 0.5) * (w - 4.0)) / 6.0)), ry, ((w - 4.0) / 12.0), 0.0, PI)
		g.fill()
	R(g, (x + (w / 2.0)), (top - 6.0), 1.0, 6.0, col)
	g.beginPath()
	g.moveTo(((x + (w / 2.0)) + 1.0), (top - 6.0))
	g.lineTo((((x + (w / 2.0)) + 6.0) + (sin((t * 3.0)) * 1.5)), (top - 4.5))
	g.lineTo(((x + (w / 2.0)) + 1.0), (top - 3.0))
	g.fill()
	g.fillStyle = shade(col, 0.25)
	for i in range(1, 4):
		g.fillRect(roundf((x + ((w * i) / 4.0))), roundf((ry + 3.0)), 1.0, roundf(((by - ry) - 3.0)))

func halfMoonSprite(r = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var n; var c; var cg; var id; var d; var cr; var u; var v; var dd; var lit; var b; var mare; var dx; var dy; var q; var o
	if _at(HMOON, r):
		return _at(HMOON, r)
	n = ((r * 2.0) + 2.0)
	c = Canvas.new()
	c.height = n
	c.width = c.height
	cg = c.getContext("2d")
	id = cg.createImageData(n, n)
	d = id.data
	cr = [[0.35, -0.25, 0.26], [0.5, 0.3, 0.18], [0.15, 0.45, 0.15], [0.2, -0.55, 0.12], [-0.3, 0.1, 0.25]]
	for py in range(0, int(ceilf(n))):
		for px in range(0, int(ceilf(n))):
			u = (((px + 0.5) - (n / 2.0)) / float(r))
			v = (((py + 0.5) - (n / 2.0)) / float(r))
			dd = ((u * u) + (v * v))
			if (dd > 1.0):
				continue
			lit = max(0.0, min(1.0, ((u + 0.06) / 0.14)))
			b = (0.95 - (dd * 0.3))
			mare = ((sin(((u * 3.4) + 0.6)) * cos(((v * 2.6) - 0.8))) + (sin(((u * 6.1) - (v * 3.3))) * 0.35))
			if (mare > 0.4):
				b -= 0.17
			elif (mare > 0.2):
				b -= 0.07
			for k in range(0, int(ceilf(_len(cr)))):
				dx = (u - cr[k][0])
				dy = (v - cr[k][1])
				q = (sqrt(((dx * dx) + (dy * dy))) / float(cr[k][2]))
				if (q < 0.7):
					b -= 0.12
				elif ((q < 1.0) and ((dx - dy) > 0.0)):
					b += 0.06
			b = ((b * lit) + (0.07 * (1.0 - lit)))
			o = (((py * n) + px) * 4.0)
			d[_ix(o)] = (222.0 * b)
			d[_ix((o + 1.0))] = (218.0 * b)
			d[_ix((o + 2.0))] = ((196.0 * b) + (6.0 * (1.0 - lit)))
			d[_ix((o + 3.0))] = (255.0 if (lit > 0.0) else 150.0)
	cg.putImageData(id, 0.0, 0.0)
	HMOON[_ix(r)] = c
	return HMOON[_ix(r)]

func makeClouds(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var w; var h; var c; var cg; var id; var d; var blobs; var bx; var r; var dens; var de; var lit; var base; var o
	CLOUDS = []
	for ci in range(0, 5):
		w = (80.0 + (ci * 14.0))
		h = (26.0 + (fmod(ci, 3.0) * 4.0))
		c = Canvas.new()
		c.width = w
		c.height = h
		cg = c.getContext("2d")
		id = cg.createImageData(w, h)
		d = id.data
		blobs = []
		for b in range(0, 14):
			bx = (10.0 + (hash_(((ci * 31.0) + b)) * (w - 20.0)))
			r = (5.0 + ((hash_(((ci * 17.0) + (b * 3.0))) * 9.0) * (1.0 - absf(((bx / float(w)) - 0.5)))))
			blobs.append([bx, (((h - 6.0) - (r * 0.7)) - (hash_((b + ci)) * 4.0)), r])
		dens = func(x = null, y = null):
			var s2; var dx; var dy; var q
			s2 = 0.0
			for j in range(0, int(ceilf(_len(blobs)))):
				dx = (x - blobs[j][0])
				dy = ((y - blobs[j][1]) * 1.3)
				q = (1.0 - (sqrt(((dx * dx) + (dy * dy))) / float(blobs[j][2])))
				if (q > 0.0):
					s2 += q
			return (s2 * (((h - y) / 5.0) if (y > (h - 5.0)) else 1.0))
		for y in range(0, int(ceilf(h))):
			for x in range(0, int(ceilf(w))):
				de = dens.call(x, y)
				if (de <= 0.02):
					continue
				lit = max(0.0, min(1.0, ((de - dens.call((x + 2.0), (y - 3.0))) * 2.2)))
				base = (0.45 + (0.25 * (1.0 - (y / float(h)))))
				o = (((y * w) + x) * 4.0)
				d[_ix(o)] = ((30.0 * base) + (110.0 * lit))
				d[_ix((o + 1.0))] = ((36.0 * base) + (112.0 * lit))
				d[_ix((o + 2.0))] = ((52.0 * base) + (120.0 * lit))
				d[_ix((o + 3.0))] = (min(1.0, (de * 1.3)) * 225.0)
		cg.putImageData(id, 0.0, 0.0)
		CLOUDS.append(c)

func lakeSky(g = null, cam = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var sx; var sy; var mx; var my; var gr; var sp; var cl; var span; var cx; var cy
	sky(g, "#070912", "#1c2438", 0.0, LHZ)
	for i in range(0, 40):
		sx = fmod((((hash_((i * 3.7)) * W) * 1.3) - (cam * 0.02)), W)
		sy = (hash_((i * 5.1)) * (LHZ - 30.0))
		if (sin(((t * (1.0 + hash_(i))) + i)) > -0.3):
			R(g, sx, sy, 1.0, 1.0, ("rgba(210,215,230," + _s(0.25) + _s((hash_(i) * 0.5)) + ")"))
	mx = (236.0 - (cam * 0.03))
	my = 30.0
	gr = g.createRadialGradient((mx + 3.0), my, 6.0, mx, my, 70.0)
	gr.addColorStop(0.0, "rgba(190,200,220,0.28)")
	gr.addColorStop(0.3, "rgba(120,140,170,0.1)")
	gr.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = gr
	g.fillRect((mx - 70.0), (my - 70.0), 140.0, 140.0)
	sp = halfMoonSprite(10.0)
	g.drawImage(sp, roundf((mx - (_g(sp, "width") / 2.0))), roundf((my - (_g(sp, "height") / 2.0))))
	if not CLOUDS:
		makeClouds()
	for i in range(0, 6):
		cl = _at(CLOUDS, fmod(i, 5.0))
		span = (W + (_g(cl, "width") * 2.0))
		cx = (fmod((fmod((((hash_((i * 9.0)) * span) + (t * (1.5 + (i * 0.5)))) - (cam * (0.05 + (i * 0.01)))), span) + span), span) - _g(cl, "width"))
		cy = (8.0 + (hash_((i * 4.0)) * 40.0))
		g.alpha = (0.75 + (0.2 * hash_(i)))
		g.drawImage(cl, roundf(cx), roundf(cy))
	g.alpha = 1.0
	g.fillStyle = "#0a0d14"
	g.beginPath()
	g.moveTo(0.0, LHZ)
	for x in range(0, int(floorf(W)) + 1, 6):
		g.lineTo(x, (((LHZ - 10.0) - (sin(((x + (cam * 0.06)) * 0.018)) * 7.0)) - (sin(((x + (cam * 0.06)) * 0.051)) * 3.0)))
	g.lineTo(W, LHZ)
	g.fill()
	trees(g, (cam * 0.1), (LHZ + 1.0), "#06080c", 91.0, 0.36)
	R(g, 0.0, (LHZ - 1.0), W, 2.0, "#05070a")

func lakeside(g = null, room = null, cam = null, t = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var wg; var depth; var k; var sy; var dx; var mx; var msp; var mry; var srow; var yy; var wob; var rg2; var tf; var gy; var kk; var gw; var ga; var cyc; var ph; var gen; var rx; var ry; var rr; var shore; var bx1; var bg2; var x0; var hh; var n2; var gx; var gyb; var gh; var sw; var lit; var rxx; var rh; var rs
	if not LSKY:
		LSKY = Canvas.new()
		LSKY.width = W
		LSKY.height = LHZ
		LSG = LSKY.getContext("2d")
	lakeSky(LSG, cam, t)
	g.drawImage(LSKY, 0.0, 0.0)
	wg = g.createLinearGradient(0.0, LHZ, 0.0, H)
	wg.addColorStop(0.0, "#0e1626")
	wg.addColorStop(1.0, "#04070c")
	g.fillStyle = wg
	g.fillRect(0.0, LHZ, W, (H - LHZ))
	depth = (H - LHZ)
	for y in range(int((LHZ + 1.0)), int(ceilf(H))):
		k = ((y - LHZ) / float(depth))
		sy = ((LHZ - 2.0) - ((y - LHZ) * 2.6))
		if (sy < 0.0):
			break
		dx = ((sin(((t * 1.4) + (y * 0.55))) * (0.4 + (k * 2.6))) + ((sin(((t * 7.0) + (y * 2.1))) * 0.5) * k))
		g.alpha = (0.6 * (1.0 - (k * 0.5)))
		g.drawImage(LSKY, 0.0, floorf(sy), W, 1.0, roundf(dx), y, W, 1.0)
	g.alpha = 1.0
	g.fillStyle = "rgba(8,16,32,0.32)"
	g.fillRect(0.0, LHZ, W, (H - LHZ))
	mx = (236.0 - (cam * 0.03))
	msp = halfMoonSprite(10.0)
	mry = (LHZ + (((LHZ - 2.0) - 30.0) / 2.6))
	g.comp = "lighter"
	for r2 in range(int(-9.0), 10):
		srow = (11.0 - r2)
		yy = roundf((mry + ((r2 * 0.75) * 1.6)))
		wob = ((sin(((t * 2.2) + (r2 * 1.3))) * 1.6) + (sin(((t * 6.0) + (r2 * 3.1))) * 0.7))
		if (sin(((t * 4.0) + (r2 * 2.7))) < -0.75):
			continue
		g.alpha = (0.55 - (absf(r2) * 0.025))
		g.drawImage(msp, 0.0, srow, _g(msp, "width"), 1.0, roundf(((mx - (_g(msp, "width") / 2.0)) + wob)), yy, (_g(msp, "width") + 1.0), 1.0)
	g.alpha = 1.0
	g.comp = "source-over"
	rg2 = g.createRadialGradient(mx, mry, 2.0, mx, mry, 30.0)
	rg2.addColorStop(0.0, "rgba(170,185,210,0.14)")
	rg2.addColorStop(1.0, "rgba(0,0,0,0)")
	g.save()
	g.translate(mx, mry)
	g.scale(1.6, 0.4)
	g.translate(-mx, -mry)
	g.fillStyle = rg2
	g.fillRect((mx - 30.0), (mry - 30.0), 60.0, 60.0)
	g.restore()
	for j in range(0, 60):
		tf = floorf(((t * 6.0) + (hash_(j) * 6.0)))
		gy = ((LHZ + 2.0) + floorf((hash_((j * 3.1)) * ((H - LHZ) - 2.0))))
		kk = ((gy - LHZ) / float((H - LHZ)))
		gw = (1.0 + (hash_(((j * 7.0) + tf)) * (2.0 + (kk * 8.0))))
		ga = ((0.55 - (kk * 0.4)) * hash_(((j * 11.0) + tf)))
		if (ga > 0.08):
			g.fillStyle = ("rgba(225,228,210," + _s(ga) + ")")
			g.fillRect(roundf(((mx + ((hash_(((j * 5.0) + tf)) - 0.5) * (4.0 + (kk * 26.0)))) + (sin(((t * 1.4) + (gy * 0.55))) * 2.0))), gy, max(1.0, roundf(gw)), 1.0)
	for j in range(0, 26):
		cyc = ((t * 0.8) + hash_((j * 7.0)))
		ph = fmod(cyc, 1.0)
		gen = floorf(cyc)
		rx = (hash_(((j * 13.0) + (gen * 3.3))) * W)
		ry = ((LHZ + 3.0) + (hash_(((j * 5.0) + (gen * 1.7))) * ((H - LHZ) - 4.0)))
		rr = (1.0 + (ph * (3.0 + ((ry - LHZ) * 0.09))))
		g.strokeStyle = ("rgba(170,185,210," + _s(((1.0 - ph) * 0.45)) + ")")
		g.line_width = 1.0
		g.beginPath()
		g.ellipse(rx, ry, rr, (rr * 0.28), 0.0, 0.0, 6.2832)
		g.stroke()
		if (ph < 0.12):
			R(g, rx, (ry - 2.0), 1.0, 2.0, "rgba(200,210,230,0.6)")
	shore = (1000000000.0 if (_g(room, "shore") == null) else _g(room, "shore"))
	g.save()
	g.translate(-roundf(cam), 0.0)
	bx1 = min(((cam + W) + 10.0), shore)
	if (bx1 > (cam - 10.0)):
		g.fillStyle = "#121a10"
		g.beginPath()
		g.moveTo((cam - 10.0), 141.0)
		for x in range(int((cam - 10.0)), int(floorf(bx1)) + 1, 4):
			g.lineTo(x, (140.0 + (sin((x * 0.11)) * 1.2)))
		g.lineTo((bx1 + 6.0), 150.0)
		g.lineTo((bx1 + 10.0), H)
		g.lineTo((cam - 10.0), H)
		g.closePath()
		g.fill()
		bg2 = g.createLinearGradient(0.0, 140.0, 0.0, H)
		bg2.addColorStop(0.0, "rgba(30,44,28,0.6)")
		bg2.addColorStop(1.0, "rgba(0,0,0,0.5)")
		g.fillStyle = bg2
		g.fillRect((cam - 10.0), 140.0, ((bx1 - cam) + 20.0), (H - 140.0))
		R(g, (cam - 10.0), 141.0, ((bx1 - cam) + 10.0), 1.0, "#1e2a1c")
		x0 = (floorf(((cam - 10.0) / 3.0)) * 3.0)
		for x in range(int(x0), int(ceilf(bx1)), 3):
			hh = hash_((x * 0.37))
			n2 = (1.0 + (1.0 if (hh > 0.5) else 0.0))
			for b in range(0, int(ceilf(n2))):
				gx = (x + (hash_((x + (b * 7.0))) * 3.0))
				gyb = (141.0 + (hash_(((x * 1.9) + b)) * 37.0))
				gh = (3.0 + (hash_(((x * 2.3) + b)) * (9.0 if (gyb < 150.0) else 6.0)))
				sw = ((sin(((t * 1.6) + (gx * 0.2))) * 1.2) + (sin(((t * 4.0) + gx)) * 0.3))
				lit = (hash_((x + (b * 3.0))) > 0.6)
				g.strokeStyle = ("#3a4c36" if lit else ("#1c2a1a" if (hash_(gx) > 0.5) else "#24321e"))
				g.line_width = 1.0
				g.beginPath()
				g.moveTo(gx, gyb)
				g.quadraticCurveTo((gx + (sw * 0.3)), (gyb - (gh * 0.6)), _add(gx, sw), (gyb - gh))
				g.stroke()
		for x in range(int((floorf(((cam - 20.0) / 37.0)) * 37.0)), int(ceilf((bx1 - 6.0))), 37):
			if (hash_((x * 0.7)) < 0.35):
				continue
			for b in range(0, 4):
				rxx = ((x + (b * 3.0)) + (hash_((x + b)) * 2.0))
				rh = (16.0 + (hash_(((x * 3.0) + b)) * 12.0))
				rs = (sin(((t * 1.2) + (rxx * 0.15))) * 2.2)
				g.strokeStyle = "#1a2416"
				g.beginPath()
				g.moveTo(rxx, 145.0)
				g.quadraticCurveTo((rxx + (rs * 0.4)), (145.0 - (rh * 0.6)), _add(rxx, rs), (145.0 - rh))
				g.stroke()
				if (fmod(b, 2.0) == 0.0):
					g.fillStyle = "#2a1c12"
					g.save()
					g.translate((rxx + (rs * 0.92)), (145.0 - (rh * 0.92)))
					g.rotate((rs * 0.06))
					g.fillRect(-1.0, -3.0, 2.5, 6.0)
					g.restore()
				g.strokeStyle = "#223020"
				g.beginPath()
				g.moveTo(rxx, 145.0)
				g.quadraticCurveTo((rxx - 3.0), 140.0, ((rxx - 5.0) + (rs * 0.5)), (132.0 + b))
				g.stroke()
	g.restore()

func drawRoomBG(g = null, room = null, cam = null, t = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var th; var gr; var fx; var an; var tx; var hz; var gg; var px0; var hh; var x0; var x1
	th = _or(_at(TH, _g(room, "theme")), _g(TH, "apartment"))
	cam = cam
	if _eq(_g(th, "out"), "lakeside"):
		lakeside(g, room, cam, t)
		return
	if _g(th, "out"):
		sky(g, _g(th, "sky1"), _g(th, "sky2"), 0.0, WALLB)
		if _eq(_g(room, "theme"), "dawn"):
			gr = g.createRadialGradient(240.0, 135.0, 2.0, 240.0, 135.0, 90.0)
			gr.addColorStop(0.0, "rgba(255,200,140,0.6)")
			gr.addColorStop(1.0, "rgba(0,0,0,0)")
			g.fillStyle = gr
			g.fillRect(0.0, 0.0, W, WALLB)
		else:
			moon(g, (250.0 - (cam * 0.02)), 16.0, 6.0)
		if _eq(_g(th, "out"), "city"):
			city(g, (cam * 0.15), 112.0, "#0b0c12", 3.0, true, t)
			city(g, (cam * 0.35), 132.0, "#08080c", 11.0, false, t)
		if _eq(_g(th, "out"), "trees"):
			trees(g, (cam * 0.2), 120.0, "#08100c", 5.0, 0.7)
			trees(g, (cam * 0.5), 140.0, "#040805", 17.0, 1.0)
		if _eq(_g(th, "out"), "fair"):
			fx = (200.0 - (cam * 0.2))
			g.strokeStyle = "#1a1020"
			g.line_width = 2.0
			g.beginPath()
			g.arc(fx, 70.0, 42.0, 0.0, 6.28)
			g.stroke()
			for s in range(0, 8):
				an = ((s * 0.785) + (t * 0.05))
				g.beginPath()
				g.moveTo(fx, 70.0)
				g.lineTo((fx + (cos(an) * 42.0)), (70.0 + (sin(an) * 42.0)))
				g.stroke()
				R(g, ((fx + (cos(an) * 42.0)) - 3.0), (70.0 + (sin(an) * 42.0)), 6.0, 5.0, "#140c18")
			R(g, (fx - 2.0), 70.0, 4.0, 70.0, "#140c18")
			for k in range(int(-1.0), 5):
				tx = ((k * 90.0) - fmod((cam * 0.4), 90.0))
				tentSil(g, tx, 140.0, 44.0, 36.0, "#120c14", (t + k))
			trees(g, (cam * 0.15), 130.0, "#0a070c", 8.0, 0.6)
		if _eq(_g(th, "out"), "lake"):
			trees(g, (cam * 0.15), 108.0, ("#2a2830" if _eq(_g(room, "theme"), "dawn") else "#070a0c"), 21.0, 0.5)
			R(g, 0.0, 108.0, W, 32.0, ("#5a5060" if _eq(_g(room, "theme"), "dawn") else "#0a0f16"))
			for w2 in range(0, 24):
				R(g, int(((hash_(w2) * W) + (sin((t + w2)) * 4.0))), int((110.0 + (hash_((w2 + 4.0)) * 28.0))), (6.0 + (hash_((w2 + 2.0)) * 10.0)), 1.0, ("#8a7a80" if _eq(_g(room, "theme"), "dawn") else "#1a2430"))
		hz = g.createLinearGradient(0.0, (WALLB - 30.0), 0.0, WALLB)
		hz.addColorStop(0.0, "rgba(60,70,90,0)")
		hz.addColorStop(1.0, "rgba(60,70,90,0.18)")
		g.fillStyle = hz
		g.fillRect(0.0, (WALLB - 30.0), W, 30.0)
		gg = g.createLinearGradient(0.0, WALLB, 0.0, H)
		gg.addColorStop(0.0, shade(_g(th, "ground"), -0.3))
		gg.addColorStop(1.0, shade(_g(th, "ground"), 0.12))
		g.fillStyle = gg
		g.fillRect(0.0, WALLB, W, (H - WALLB))
		R(g, 0.0, WALLB, W, 1.0, shade(_g(th, "ground"), 0.1))
		g.save()
		g.translate(-roundf(cam), 0.0)
		px0 = ((floorf((cam / 40.0)) * 40.0) - 40.0)
		for px in range(int(px0), int(ceilf(((cam + W) + 40.0))), 40):
			hh = hash_((px * 0.71))
			if (hh > 0.45):
				E(g, (px + (hh * 20.0)), (150.0 + (hash_(px) * 18.0)), (8.0 + (hh * 10.0)), (1.5 + (hash_((px + 3.0)) * 1.5)), ("rgba(200,160,150,0.25)" if _eq(_g(room, "theme"), "dawn") else "rgba(120,140,170,0.10)"))
			for gk in range(0, 3):
				R(g, (px + (hash_((px + gk)) * 40.0)), (142.0 + (hash_(((px * 3.0) + gk)) * 36.0)), (2.0 + (hash_((gk + px)) * 4.0)), 1.0, _g(th, "gl"))
		g.restore()
		return
	R(g, 0.0, 0.0, W, H, _g(th, "wall"))
	g.save()
	g.translate(-roundf(cam), 0.0)
	x0 = ((floorf((cam / 16.0)) * 16.0) - 16.0)
	x1 = ((cam + W) + 16.0)
	if _eq(_g(th, "pat"), "stripes"):
		for x in range(int(x0), int(ceilf(x1)), 12):
			R(g, x, 18.0, 4.0, (WALLB - 18.0), _g(th, "pc"))
	if _eq(_g(th, "pat"), "panels"):
		for x in range(int(x0), int(ceilf(x1)), 32):
			R(g, x, 18.0, 1.0, (WALLB - 18.0), _g(th, "pc"))
			R(g, (x + 4.0), 30.0, 24.0, 50.0, _g(th, "pc"))
			R(g, (x + 5.0), 31.0, 22.0, 48.0, _g(th, "wall"))
		R(g, x0, 96.0, (x1 - x0), 2.0, _g(th, "trim"))
	if _eq(_g(th, "pat"), "tiles"):
		for x in range(int(x0), int(ceilf(x1)), 10):
			R(g, x, 18.0, 1.0, (WALLB - 18.0), _g(th, "pc"))
			for y in range(18, int(ceilf(WALLB)), 10):
				R(g, x, y, 10.0, 1.0, _g(th, "pc"))
	if _eq(_g(th, "pat"), "bricks"):
		for y in range(18, int(ceilf(WALLB)), 8):
			for x in range(int((x0 + (fmod((y / 8.0), 2.0) * 8.0))), int(ceilf(x1)), 16):
				R(g, x, y, 15.0, 7.0, _g(th, "pc"))
				if (hash_(((x * 1.3) + y)) > 0.9):
					R(g, (x + 2.0), (y + 2.0), 4.0, 3.0, "#0e0c0a")
	if _eq(_g(th, "pat"), "foam"):
		for x in range(int(x0), int(ceilf(x1)), 8):
			for y in range(20, int(ceilf((WALLB - 10.0))), 8):
				R(g, (x + (fmod((y / 8.0), 2.0) * 4.0)), y, 4.0, 4.0, _g(th, "pc"))
	if _eq(_g(th, "pat"), "curtain"):
		for x in range(int(x0), int(ceilf(x1)), 10):
			R(g, x, 18.0, 5.0, (WALLB - 18.0), _g(th, "pc"))
			R(g, (x + 5.0), 18.0, 1.0, (WALLB - 18.0), "#1e0a0b")
	for x in range(int(x0), int(ceilf(x1)), 16):
		if (hash_(((x * 0.37) + 5.0)) > 0.82):
			g.fillStyle = "rgba(0,0,0,0.25)"
			g.fillRect(x, 18.0, (6.0 + (hash_(x) * 8.0)), (20.0 + (hash_((x + 1.0)) * 60.0)))
	g.restore()
	R(g, 0.0, 0.0, W, 18.0, _g(th, "ceil"))
	R(g, 0.0, 17.0, W, 2.0, _g(th, "trim"))
	R(g, 0.0, (WALLB - 8.0), W, 8.0, _g(th, "trim"))
	R(g, 0.0, WALLB, W, (H - WALLB), _g(th, "floor"))
	g.save()
	g.translate(-roundf(cam), 0.0)
	for x in range(int(x0), int(ceilf(x1)), 20):
		g.fillStyle = _g(th, "fl")
		g.beginPath()
		g.moveTo(x, WALLB)
		g.lineTo((x + 1.0), WALLB)
		g.lineTo(((x + 1.0) + (((x - cam) - 160.0) * 0.35)), H)
		g.lineTo((x + (((x - cam) - 160.0) * 0.35)), H)
		g.fill()
	g.restore()
	roomDetail(g, room, cam, t, th)

func grain(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var cg; var v
	c = Canvas.new()
	c.height = 64.0
	c.width = c.height
	cg = c.getContext("2d")
	for i in range(0, 700):
		v = (hash_((i * 1.7)) > 0.5)
		cg.fillStyle = ("rgba(255,255,255,0.045)" if v else "rgba(0,0,0,0.12)")
		cg.fillRect(int((hash_(i) * 64.0)), int((hash_((i + 0.3)) * 64.0)), (1.0 + _n((hash_((i * 9.0)) > 0.8))), 1.0)
	for i in range(0, 6):
		cg.fillStyle = "rgba(0,0,0,0.06)"
		cg.fillRect(int((hash_((i * 4.0)) * 64.0)), 0.0, 1.0, 64.0)
	return c

func roomDetail(g = null, room = null, cam = null, t = null, th = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var x0; var h1; var cx; var cy; var ao; var rows; var ry; var i; var seg; var off; var sx; var fg
	if not GRAIN:
		GRAIN = g.createPattern(grain(), "repeat")
	c = roundf(cam)
	g.save()
	g.translate(-c, 0.0)
	g.fillStyle = GRAIN
	g.fillRect(c, 18.0, W, (WALLB - 18.0))
	g.restore()
	g.save()
	g.translate(-c, 0.0)
	x0 = ((floorf((cam / 48.0)) * 48.0) - 48.0)
	for x in range(int(x0), int(ceilf(((cam + W) + 48.0))), 48):
		h1 = hash_(((x * 0.13) + 2.0))
		if (h1 > 0.7):
			g.strokeStyle = "rgba(0,0,0,0.45)"
			g.beginPath()
			cx = (x + (h1 * 30.0))
			cy = 20.0
			g.moveTo(cx, cy)
			for k in range(0, 5):
				cx += ((hash_((x + k)) * 6.0) - 3.0)
				cy += (4.0 + (hash_(((k * 7.0) + x)) * 5.0))
				g.lineTo(cx, cy)
			g.stroke()
		if (h1 < 0.12):
			R(g, (x + 20.0), 120.0, 4.0, 6.0, shade(_g(th, "wall"), 0.25))
			R(g, (x + 21.0), 122.0, 1.0, 2.0, "#111")
			R(g, (x + 22.0), 122.0, 1.0, 2.0, "#111")
		if (((h1 > 0.4) and (h1 < 0.5)) and _eq(_g(th, "pat"), "stripes")):
			R(g, (x + 10.0), 40.0, 10.0, 14.0, shade(_g(th, "wall"), -0.25))
			R(g, (x + 11.0), 54.0, 6.0, 3.0, shade(_g(th, "wall"), -0.25))
			R(g, (x + 10.0), 40.0, 10.0, 1.0, shade(_g(th, "pc"), 0.2))
	g.restore()
	R(g, 0.0, 19.0, W, 1.0, "rgba(255,240,220,0.06)")
	R(g, 0.0, 20.0, W, 2.0, "rgba(0,0,0,0.25)")
	R(g, 0.0, (WALLB - 8.0), W, 1.0, "rgba(255,240,220,0.07)")
	R(g, 0.0, (WALLB - 1.0), W, 1.0, shade(_g(th, "trim"), -0.4))
	ao = g.createLinearGradient(0.0, 18.0, 0.0, 60.0)
	ao.addColorStop(0.0, "rgba(0,0,0,0.5)")
	ao.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = ao
	g.fillRect(0.0, 18.0, W, 42.0)
	ao = g.createLinearGradient(0.0, 100.0, 0.0, (WALLB - 8.0))
	ao.addColorStop(0.0, "rgba(0,0,0,0)")
	ao.addColorStop(1.0, "rgba(0,0,0,0.35)")
	g.fillStyle = ao
	g.fillRect(0.0, 100.0, W, (WALLB - 108.0))
	rows = [(WALLB + 4.0), (WALLB + 9.0), (WALLB + 15.0), (WALLB + 23.0), (WALLB + 32.0)]
	var _arr1 = rows
	for i_k in range(_arr1.size()):
		i = i_k
		ry = _arr1[i_k]
		R(g, 0.0, ry, W, 1.0, shade(_g(th, "floor"), -0.35))
		seg = (26.0 + (i * 10.0))
		off = fmod((c * (1.0 + (i * 0.12))), seg)
		sx = (-off + ((fmod(i, 2.0) * seg) / 2.0))
		while (sx < W):
			R(g, sx, ((ry - ((_at(rows, i) - _at(rows, (i - 1.0))) if i else 4.0)) + 1.0), 1.0, (((_at(rows, i) - _at(rows, (i - 1.0))) if i else 4.0) - 1.0), shade(_g(th, "floor"), -0.3))
			sx += seg
	fg = g.createLinearGradient(0.0, WALLB, 0.0, H)
	fg.addColorStop(0.0, "rgba(0,0,0,0.45)")
	fg.addColorStop(0.35, "rgba(0,0,0,0)")
	fg.addColorStop(1.0, "rgba(255,255,255,0.03)")
	g.fillStyle = fg
	g.fillRect(0.0, WALLB, W, (H - WALLB))
	R(g, 0.0, WALLB, W, 1.0, "rgba(0,0,0,0.6)")

func shade(hex = null, k = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var key; var n; var r; var gg; var b; var f
	key = _add(hex, k)
	if _at(SC, key):
		return _at(SC, key)
	n = _parse_int(_slice(hex, 1.0), 16.0)
	r = (int(n) >> int(16.0))
	gg = (int((int(n) >> int(8.0))) & int(255.0))
	b = (int(n) & int(255.0))
	f = func(v = null):
		return max(0.0, min(255.0, roundf(((v + ((255.0 - v) * k)) if (k > 0.0) else (v * (1.0 + k))))))
	SC[_ix(key)] = ("rgb(" + _s(f.call(r)) + "," + _s(f.call(gg)) + "," + _s(f.call(b)) + ")")
	return SC[_ix(key)]

func shadow(g = null, x = null, y = null, rx = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	g.fillStyle = "rgba(0,0,0,0.45)"
	g.beginPath()
	g.ellipse(x, (y - 0.5), rx, 1.6, 0.0, 0.0, 6.2832)
	g.fill()
	g.fillStyle = "rgba(0,0,0,0.25)"
	g.beginPath()
	g.ellipse(x, (y - 0.5), (rx + 3.0), 2.4, 0.0, 0.0, 6.2832)
	g.fill()

func person(g = null, x = null, y = null, o = null, t = null, _a5 = null, _a6 = null, _a7 = null):
	var d; var f; var coat; var cD; var cL; var cDD; var pants; var skin; var sD; var sL; var hair; var mv; var st; var bob; var yy; var F; var as_; var w; var x0; var fa
	o = _or(o, {})
	d = _or(_g(o, "dir"), 1.0)
	f = _or(_g(o, "frame"), 0.0)
	coat = _or(_g(o, "coat"), "#544636")
	cD = _or(_g(o, "coat2"), shade(coat, -0.3))
	cL = shade(coat, 0.22)
	cDD = shade(coat, -0.55)
	pants = _or(_g(o, "pants"), "#1e1c1c")
	skin = _or(_g(o, "skin"), "#c49c84")
	sD = shade(skin, -0.28)
	sL = shade(skin, 0.2)
	hair = ("#bdb8b0" if _g(o, "white") else _or(_g(o, "hair"), "#1b1410"))
	x = roundf(x)
	y = roundf(y)
	if _g(o, "lying"):
		shadow(g, x, (y + 1.0), 16.0)
		R(g, (x - 13.0), (y - 5.0), 20.0, 5.0, coat)
		R(g, (x - 13.0), (y - 5.0), 20.0, 1.0, cL)
		R(g, (x - 13.0), (y - 1.0), 20.0, 1.0, cD)
		R(g, (x + 7.0), (y - 5.0), 6.0, 5.0, skin)
		R(g, (x + 7.0), (y - 5.0), 6.0, 1.0, sL)
		R(g, (x + 10.0), (y - 6.0), 4.0, 2.0, hair)
		R(g, (x + 9.0), (y - 3.0), 1.0, 1.0, "#2a1a1a")
		R(g, (x - 18.0), (y - 4.0), 5.0, 3.0, pants)
		R(g, (x - 20.0), (y - 4.0), 2.0, 4.0, "#0c0a0a")
		R(g, (x - 4.0), (y - 6.0), 5.0, 2.0, cD)
		return
	mv = _g(o, "moving")
	st = (_at([0.0, 2.0, 0.0, -2.0], fmod(f, 4.0)) if mv else 0.0)
	bob = (1.0 if (mv and fmod(f, 2.0)) else 0.0)
	yy = (y - bob)
	F = func(dx = null, w = null):
		return (_add(x, dx) if (d > 0.0) else ((x - dx) - _n(_or(w, 1.0))))
	shadow(g, x, y, 6.0)
	R(g, (F.call(-2.0, 2.0) - (st * d)), (y - 10.0), 2.0, 9.0, shade(pants, -0.3))
	R(g, (F.call(0.0, 2.0) + (st * d)), (y - 10.0), 2.0, 9.0, pants)
	R(g, (F.call(-3.0, 3.0) - (st * d)), (y - 2.0), 3.0, 2.0, "#070606")
	R(g, (F.call(0.0, 4.0) + (st * d)), (y - 2.0), 4.0, 2.0, "#0c0a0a")
	R(g, (F.call(2.0, 1.0) + (st * d)), (y - 2.0), 1.0, 1.0, "#2a2622")
	as_ = (-st if mv else 0.0)
	R(g, (F.call(-5.0, 2.0) + ((as_ * d) * 0.5)), (yy - 21.0), 2.0, 9.0, cDD)
	R(g, (F.call(-5.0, 2.0) + ((as_ * d) * 0.5)), (yy - 12.0), 2.0, 2.0, sD)
	for r in range(0, 15):
		w = (9.0 if (r < 2.0) else (10.0 if ((r > 9.0) and not _eq(_g(o, "long"), false)) else 9.0))
		x0 = ((x - 4.0) - (1.0 if (w > 9.0) else 0.0))
		R(g, x0, ((yy - 23.0) + r), w, 1.0, coat)
		R(g, (x0 if (d > 0.0) else (_add(x0, w) - 2.0)), ((yy - 23.0) + r), 2.0, 1.0, cD)
		R(g, ((_add(x0, w) - 1.0) if (d > 0.0) else x0), ((yy - 23.0) + r), 1.0, 1.0, cL)
	if not _eq(_g(o, "long"), false):
		R(g, (x - 5.0), (yy - 9.0), 10.0, 2.0, coat)
		R(g, (x - 5.0), (yy - 8.0), 10.0, 1.0, cD)
		R(g, F.call(1.0, 1.0), (yy - 12.0), 1.0, 4.0, cDD)
	R(g, (x - 4.0), (yy - 15.0), 9.0, 1.0, cDD)
	R(g, F.call(2.0, 1.0), (yy - 15.0), 1.0, 1.0, "#8a7a4a")
	R(g, F.call(0.0, 1.0), (yy - 22.0), 1.0, 7.0, cDD)
	R(g, F.call(1.0, 1.0), (yy - 21.0), 1.0, 3.0, cD)
	if _g(o, "tie"):
		R(g, F.call(1.0, 1.0), (yy - 22.0), 1.0, 6.0, _g(o, "tie"))
	else:
		R(g, F.call(1.0, 2.0), (yy - 22.0), 2.0, 2.0, ("#d8d0c0" if _eq(_g(o, "long"), false) else sD))
	if not _eq(_g(o, "long"), false):
		R(g, F.call(-4.0, 3.0), (yy - 25.0), 3.0, 3.0, coat)
		R(g, F.call(-4.0, 1.0), (yy - 25.0), 1.0, 3.0, cL)
	R(g, (x - 3.0), (yy - 30.0), 7.0, 7.0, skin)
	R(g, F.call(3.0, 1.0), (yy - 29.0), 1.0, 5.0, sL)
	R(g, F.call(-3.0, 1.0), (yy - 29.0), 1.0, 6.0, sD)
	R(g, F.call(-1.0, 4.0), (yy - 24.0), 4.0, 1.0, sD)
	R(g, F.call(4.0, 1.0), (yy - 27.0), 1.0, 1.0, skin)
	R(g, F.call(2.0, 1.0), (yy - 28.0), 1.0, 1.0, "#140c0c")
	R(g, F.call(1.0, 2.0), (yy - 29.0), 2.0, 1.0, shade(hair, -0.2))
	R(g, F.call(-1.0, 1.0), (yy - 27.0), 1.0, 2.0, sD)
	if _g(o, "glasses"):
		R(g, F.call(1.0, 3.0), (yy - 28.0), 3.0, 1.0, "rgba(180,200,210,0.9)")
		R(g, F.call(-1.0, 2.0), (yy - 28.0), 2.0, 1.0, "#555")
	R(g, (x - 3.0), (yy - 31.0), 7.0, 2.0, hair)
	R(g, F.call(-3.0, 1.0), (yy - 30.0), 1.0, 3.0, hair)
	if _g(o, "female"):
		R(g, F.call(-4.0, 2.0), (yy - 30.0), 2.0, 8.0, hair)
		R(g, F.call(-5.0, 1.0), (yy - 27.0), 1.0, 6.0, hair)
		R(g, (x - 3.0), (yy - 31.0), 7.0, 1.0, shade(hair, 0.15))
	if _g(o, "white"):
		R(g, (x - 3.0), (yy - 31.0), 7.0, 1.0, "#d8d4cc")
	if _g(o, "hat"):
		R(g, (x - 5.0), (yy - 32.0), 11.0, 1.0, "#141110")
		R(g, F.call(4.0, 2.0), (yy - 32.0), 2.0, 1.0, "#141110")
		R(g, (x - 3.0), (yy - 36.0), 7.0, 4.0, "#221e1c")
		R(g, (x - 2.0), (yy - 37.0), 5.0, 1.0, "#221e1c")
		R(g, F.call(-3.0, 1.0), (yy - 36.0), 1.0, 4.0, "#161312")
		R(g, (x - 3.0), (yy - 33.0), 7.0, 1.0, "#4a2a22")
		R(g, F.call(2.0, 1.0), (yy - 36.0), 1.0, 2.0, "#3a3430")
	if (_g(o, "light") or _g(o, "gun")):
		R(g, F.call(1.0, 2.0), (yy - 21.0), 2.0, 3.0, coat)
		R(g, F.call(3.0, 4.0), (yy - 20.0), 4.0, 2.0, coat)
		R(g, F.call(3.0, 4.0), (yy - 20.0), 4.0, 1.0, cL)
		R(g, F.call(7.0, 2.0), (yy - 20.0), 2.0, 2.0, skin)
		if _g(o, "light"):
			R(g, F.call(8.0, 3.0), (yy - 21.0), 3.0, 3.0, "#2a2a2a")
			R(g, F.call(8.0, 3.0), (yy - 21.0), 3.0, 1.0, "#4a4a4a")
			R(g, F.call(11.0, 1.0), (yy - 21.0), 1.0, 3.0, "#fff6c8")
		else:
			R(g, F.call(8.0, 4.0), (yy - 21.0), 4.0, 2.0, "#1a1a1a")
			R(g, F.call(9.0, 1.0), (yy - 19.0), 1.0, 2.0, "#1a1a1a")
	else:
		fa = (st if mv else 0.0)
		R(g, (F.call(1.0, 2.0) + ((fa * d) * 0.5)), (yy - 21.0), 2.0, 9.0, coat)
		R(g, (F.call(2.0, 1.0) + ((fa * d) * 0.5)), (yy - 21.0), 1.0, 9.0, cL)
		R(g, (F.call(1.0, 2.0) + ((fa * d) * 0.5)), (yy - 12.0), 2.0, 2.0, skin)

func child(g = null, x = null, y = null, o = null, t = null, _a5 = null, _a6 = null, _a7 = null):
	o = _or(o, {})
	x = roundf(x)
	y = roundf(y)
	R(g, (x - 2.0), (y - 7.0), 1.0, 6.0, "#2a2020")
	R(g, (x + 1.0), (y - 7.0), 1.0, 6.0, "#2a2020")
	R(g, (x - 3.0), (y - 15.0), 6.0, 9.0, _or(_g(o, "coat"), "#7a2020"))
	R(g, (x - 2.0), (y - 20.0), 5.0, 5.0, _or(_g(o, "skin"), "#e0c0a8"))
	R(g, (x - 3.0), (y - 21.0), 6.0, 2.0, _or(_g(o, "hair"), "#3a2414"))
	R(g, (x - 4.0), (y - 20.0), 2.0, 6.0, _or(_g(o, "hair"), "#3a2414"))
	R(g, (x + 2.0), (y - 21.0), 3.0, 2.0, "#c01818")
	if _g(o, "drip"):
		for i in range(0, 3):
			R(g, ((x - 3.0) + (i * 3.0)), ((y - 6.0) + fmod(((t * 20.0) + (i * 7.0)), 6.0)), 1.0, 1.0, "#4a6a8a")

func killer(g = null, x = null, y = null, t = null, o = null, _a5 = null, _a6 = null, _a7 = null):
	var d; var j; var F; var sw; var flap; var w; var x0
	o = _or(o, {})
	x = roundf(x)
	y = roundf(y)
	d = _or(_g(o, "dir"), 1.0)
	j = ((int(((randf() * 4.0) - 2.0)) if (randf() < 0.25) else 0.0) if _g(o, "jitter") else 0.0)
	x += j
	F = func(dx = null, w = null):
		return (_add(x, dx) if (d > 0.0) else ((x - dx) - _n(_or(w, 1.0))))
	sw = (roundf((sin((t * 8.0)) * 2.0)) if _g(o, "moving") else 0.0)
	flap = (sin((t * (9.0 if _g(o, "moving") else 2.0))) * (2.0 if _g(o, "moving") else 0.6))
	shadow(g, x, y, 8.0)
	R(g, ((x - 3.0) + sw), (y - 13.0), 2.0, 12.0, "#040404")
	R(g, ((x + 1.0) - sw), (y - 13.0), 2.0, 12.0, "#060606")
	R(g, ((x - 4.0) + sw), (y - 2.0), 3.0, 2.0, "#000")
	R(g, ((x + 1.0) - sw), (y - 2.0), 4.0, 2.0, "#000")
	for r in range(0, 26):
		w = (10.0 + floorf((r / 6.0)))
		x0 = ((x - floorf((w / 2.0))) - ((roundf(((flap * (r - 16.0)) / 10.0)) * d) if (r > 16.0) else 0.0))
		R(g, x0, ((y - 36.0) + r), w, 1.0, "#070707")
		R(g, ((_add(x0, w) - 1.0) if (d > 0.0) else x0), ((y - 36.0) + r), 1.0, 1.0, "#1c1a1a")
	R(g, F.call(-1.0, 1.0), (y - 34.0), 1.0, 22.0, "#121010")
	R(g, (x - 5.0), (y - 24.0), 11.0, 1.0, "#0f0d0d")
	R(g, (x - 6.0), (y - 37.0), 13.0, 3.0, "#080808")
	R(g, F.call(-7.0, 3.0), (y - 35.0), 3.0, 18.0, "#050505")
	R(g, F.call(5.0, 3.0), (y - 34.0), 3.0, 17.0, "#0a0a0a")
	R(g, F.call(6.0, 1.0), (y - 34.0), 1.0, 17.0, "#1a1818")
	R(g, F.call(5.0, 3.0), (y - 17.0), 3.0, 3.0, "#5a4e46")
	R(g, F.call(8.0, 1.0), (y - 16.0), 1.0, 3.0, "#5a4e46")
	if _g(o, "weapon"):
		R(g, F.call(7.0, 1.0), (y - 26.0), 1.0, 12.0, "#9a9aa2")
		R(g, F.call(7.0, 1.0), (y - 27.0), 1.0, 1.0, "#d8d8e0")
		R(g, F.call(6.0, 3.0), (y - 15.0), 3.0, 1.0, "#3a2a1a")
	R(g, (x - 4.0), (y - 46.0), 9.0, 10.0, "#060606")
	R(g, (x - 3.0), (y - 47.0), 7.0, 1.0, "#060606")
	R(g, F.call(-1.0, 5.0), (y - 45.0), 5.0, 8.0, "#d8d2c2")
	R(g, F.call(-1.0, 5.0), (y - 45.0), 5.0, 1.0, "#efe9da")
	R(g, F.call(-1.0, 5.0), (y - 38.0), 5.0, 1.0, "#a8a292")
	R(g, F.call(0.0, 1.0), (y - 43.0), 1.0, 2.0, "#000")
	R(g, F.call(2.0, 1.0), (y - 43.0), 1.0, 2.0, "#000")
	R(g, F.call(1.0, 1.0), (y - 40.0), 1.0, 1.0, "#8a8478")
	R(g, F.call(0.0, 3.0), (y - 39.0), 3.0, 1.0, "#2a1a1a")
	R(g, F.call(3.0, 1.0), (y - 45.0), 1.0, 3.0, "#8a8070")
	if _g(o, "glow"):
		R(g, F.call(0.0, 1.0), (y - 42.0), 1.0, 1.0, "#ff2020")
		R(g, F.call(2.0, 1.0), (y - 42.0), 1.0, 1.0, "#ff2020")
		g.fillStyle = "rgba(255,30,30,0.15)"
		g.fillRect(F.call(-1.0, 5.0), (y - 44.0), 5.0, 4.0)

func P_window(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var y; var w; var h; var lit; var rx; var ry
	x = _g(p, "x")
	y = _or(_g(p, "y"), 34.0)
	w = _or(_g(p, "w"), 34.0)
	h = _or(_g(p, "h"), 46.0)
	R(g, (x - 2.0), (y - 2.0), (w + 4.0), (h + 4.0), "#0b0909")
	lit = (lightning > 0.0)
	R(g, x, y, w, h, ("#8a90a8" if lit else "#0c1220"))
	if not lit:
		g.fillStyle = "rgba(60,70,100,0.25)"
		g.fillRect(x, y, w, (h / 2.0))
	if (not _eq(_g(p, "city"), false) and not lit):
		for i in range(0, 4):
			R(g, (x + (i * 9.0)), ((_add(y, h) - 10.0) - (hash_((i + x)) * 14.0)), 7.0, 30.0, "#070a12")
	g.save()
	g.beginPath()
	g.rect(x, y, w, h)
	g.clip()
	g.fillStyle = "rgba(160,170,200,0.35)"
	for i in range(0, 10):
		rx = (x + (hash_((i + x)) * w))
		ry = (y + fmod(((hash_((i * 3.0)) * h) + (t * 90.0)), h))
		g.fillRect(int(rx), int(ry), 1.0, 3.0)
	g.restore()
	R(g, ((x + (w / 2.0)) - 1.0), y, 2.0, h, "#0b0909")
	R(g, x, ((y + (h / 2.0)) - 1.0), w, 2.0, "#0b0909")
	R(g, (x - 3.0), (_add(y, h) + 2.0), (w + 6.0), 3.0, "#1a1414")
	if _g(p, "curtain"):
		R(g, (x - 4.0), (y - 4.0), 6.0, (h + 8.0), "#3a1a1c")
		R(g, (_add(x, w) - 2.0), (y - 4.0), 6.0, (h + 8.0), "#3a1a1c")

func L_window(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + (_n(_or(_g(p, "w"), 34.0)) / 2.0)), "y": (_n(_or(_g(p, "y"), 34.0)) + 20.0), "r": 38.0, "a": (0.35 + (0.6 if (lightning > 0.0) else 0.0)), "c": "cool", "shaft": "window", "w": _or(_g(p, "w"), 34.0), "h": _or(_g(p, "h"), 46.0), "top": _or(_g(p, "y"), 34.0)}

func P_door(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var c
	x = _g(p, "x")
	c = _or(_g(p, "color"), "#2a1c14")
	R(g, (x - 2.0), 92.0, 26.0, 48.0, "#0d0a09")
	R(g, x, 94.0, 22.0, 46.0, ("#000" if _g(p, "open") else c))
	if not (_g(p, "open")):
		R(g, (x + 2.0), 97.0, 18.0, 16.0, "rgba(0,0,0,0.25)")
		R(g, (x + 2.0), 117.0, 18.0, 20.0, "rgba(0,0,0,0.25)")
		R(g, (x + 17.0), 118.0, 2.0, 2.0, "#9a8a50")
	if _g(p, "exitSign"):
		R(g, (x + 5.0), 85.0, 12.0, 5.0, "#3a0c0c")
	if _g(p, "metal"):
		R(g, x, 94.0, 22.0, 46.0, "#2c3034")
		R(g, (x + 2.0), 100.0, 18.0, 1.0, "#3c4246")
		R(g, (x + 2.0), 130.0, 18.0, 1.0, "#3c4246")
		R(g, (x + 17.0), 118.0, 3.0, 3.0, "#5a5a5a")

func P_arch(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, (_g(p, "x") - 2.0), 90.0, 28.0, 50.0, "#0d0a09")
	R(g, _g(p, "x"), 92.0, 24.0, 48.0, "#020202")

func P_stairs(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var up
	up = (-1.0 if _g(p, "down") else 1.0)
	for i in range(0, 8):
		R(g, (_g(p, "x") + (i * 4.0)), ((100.0 + (i * 5.0)) if _g(p, "down") else (135.0 - (i * 5.0))), 8.0, 5.0, "#1c1612")
	R(g, _g(p, "x"), 90.0, 1.0, 50.0, "#0a0808")

func P_desk(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	x = _g(p, "x")
	R(g, x, 122.0, 44.0, 4.0, "#3a2a1c")
	R(g, (x + 1.0), 126.0, 3.0, 18.0, "#2a1e14")
	R(g, (x + 40.0), 126.0, 3.0, 18.0, "#2a1e14")
	R(g, (x + 26.0), 126.0, 15.0, 16.0, "#30241a")
	R(g, (x + 28.0), 130.0, 11.0, 1.0, "#1a120c")
	if not _eq(_g(p, "papers"), false):
		R(g, (x + 5.0), 120.0, 10.0, 2.0, "#a8a090")
		R(g, (x + 7.0), 119.0, 9.0, 1.0, "#c0b8a8")
	if _g(p, "phone"):
		R(g, (x + 30.0), 118.0, 8.0, 4.0, "#141414")
		R(g, (x + 31.0), 117.0, 6.0, 1.0, "#222")
	if _g(p, "typewriter"):
		R(g, (x + 16.0), 115.0, 14.0, 7.0, "#1c1e1c")
		R(g, (x + 18.0), 112.0, 10.0, 3.0, "#ccc6b8")

func P_chair(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 130.0, 10.0, 2.0, "#2a1e14")
	R(g, (_g(p, "x") + 8.0), 114.0, 2.0, 30.0, "#2a1e14")
	R(g, _g(p, "x"), 132.0, 2.0, 12.0, "#2a1e14")

func P_bed(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 126.0, 52.0, 10.0, "#4a3e3a")
	R(g, _g(p, "x"), 124.0, 52.0, 3.0, "#6a6058")
	R(g, (_g(p, "x") + 40.0), 121.0, 10.0, 5.0, "#8a8278")
	R(g, (_g(p, "x") - 2.0), 112.0, 3.0, 32.0, "#2a1c14")
	R(g, (_g(p, "x") + 51.0), 120.0, 3.0, 24.0, "#2a1c14")
	R(g, _g(p, "x"), 136.0, 52.0, 2.0, "#1a1210")

func P_hbed(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 126.0, 46.0, 6.0, "#8a8a84")
	R(g, _g(p, "x"), 132.0, 46.0, 2.0, "#4a4a4a")
	R(g, (_g(p, "x") + 2.0), 134.0, 2.0, 10.0, "#4a4a4a")
	R(g, (_g(p, "x") + 42.0), 134.0, 2.0, 10.0, "#4a4a4a")
	R(g, (_g(p, "x") - 1.0), 114.0, 2.0, 20.0, "#5a5a5a")
	if _g(p, "stain"):
		R(g, (_g(p, "x") + 14.0), 126.0, 12.0, 3.0, "#3a0e0e")
	if _g(p, "strap"):
		R(g, (_g(p, "x") + 10.0), 125.0, 2.0, 8.0, "#2a2016")
		R(g, (_g(p, "x") + 30.0), 125.0, 2.0, 8.0, "#2a2016")

func P_tv(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	x = _g(p, "x")
	R(g, (x + 2.0), 132.0, 18.0, 12.0, "#1a1410")
	R(g, x, 114.0, 22.0, 18.0, "#202020")
	R(g, (x + 2.0), 116.0, 15.0, 13.0, ("#555" if _g(p, "on") else "#0e1210"))
	if _g(p, "on"):
		staticNoise(g, 0.9, (x + 2.0), 116.0, 15.0, 13.0)
		if (_g(p, "eye") and (sin((t * 1.3)) > 0.6)):
			R(g, (x + 6.0), 121.0, 7.0, 3.0, "#ddd")
			R(g, (x + 9.0), 121.0, 2.0, 3.0, "#100")
	R(g, (x + 18.0), 118.0, 2.0, 2.0, "#5a3a20")
	R(g, (x + 18.0), 122.0, 2.0, 2.0, "#5a3a20")
	R(g, (x + 6.0), 110.0, 1.0, 4.0, "#333")
	R(g, (x + 14.0), 108.0, 1.0, 6.0, "#333")
	if _g(p, "vcr"):
		R(g, (x + 3.0), 135.0, 16.0, 4.0, "#141414")
		R(g, (x + 16.0), 136.0, 1.0, 1.0, ("#f22" if (sin((t * 4.0)) > 0.0) else "#400"))

func L_tv(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + 10.0), "y": 122.0, "r": 34.0, "a": 0.6, "c": "cool", "flick": true} if _g(p, "on") else null)

func P_lamp(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, (_g(p, "x") + 4.0), 106.0, 2.0, 38.0, "#2a2620")
	R(g, (_g(p, "x") + 1.0), 143.0, 8.0, 2.0, "#2a2620")
	g.fillStyle = ("#3a3020" if _g(p, "off") else "#c9a660")
	g.beginPath()
	g.moveTo((_g(p, "x") + 1.0), 106.0)
	g.lineTo((_g(p, "x") + 9.0), 106.0)
	g.lineTo((_g(p, "x") + 7.0), 98.0)
	g.lineTo((_g(p, "x") + 3.0), 98.0)
	g.fill()

func L_lamp(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return (null if _g(p, "off") else {"x": (_g(p, "x") + 5.0), "y": 104.0, "r": 48.0, "a": 0.9, "c": "warm", "shaft": "down"})

func P_bulb(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var sw; var y
	sw = (sin(((t * 1.2) + _g(p, "x"))) * _n(_or(_g(p, "swing"), 1.5)))
	y = _or(_g(p, "y"), 54.0)
	g.strokeStyle = "#111"
	g.beginPath()
	g.moveTo(_g(p, "x"), 18.0)
	g.lineTo(_add(_g(p, "x"), sw), y)
	g.stroke()
	R(g, (_add(_g(p, "x"), sw) - 1.0), y, 3.0, 2.0, "#333")
	R(g, (_add(_g(p, "x"), sw) - 1.0), (y + 2.0), 3.0, 3.0, ("#444" if _g(p, "off") else "#ffe9a8"))

func L_bulb(p = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return (null if _g(p, "off") else {"x": (_g(p, "x") + (sin(((t * 1.2) + _g(p, "x"))) * _n(_or(_g(p, "swing"), 1.5)))), "y": (_n(_or(_g(p, "y"), 54.0)) + 4.0), "r": _or(_g(p, "r"), 64.0), "a": 1.0, "c": ("red" if _g(p, "red") else "warm"), "flick": _g(p, "flick"), "shaft": "down"})

func P_flamp(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, (_g(p, "x") - 8.0), 18.0, 16.0, 3.0, "#2a2a2a")
	R(g, (_g(p, "x") - 7.0), 21.0, 14.0, 1.0, ("#333" if _g(p, "off") else "#d8e8e0"))

func L_flamp(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return (null if _g(p, "off") else {"x": _g(p, "x"), "y": 30.0, "r": _or(_g(p, "r"), 70.0), "a": 0.9, "c": ("green" if _g(p, "green") else "cool"), "flick": _g(p, "flick"), "shaft": "down"})

func P_shelf(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var h
	x = _g(p, "x")
	R(g, x, 92.0, 30.0, 52.0, "#2a1e14")
	for s in range(0, 4):
		R(g, (x + 2.0), (96.0 + (s * 12.0)), 26.0, 10.0, "#140e0a")
		for b in range(0, 8):
			h = (6.0 + (hash_(((x + (s * 9.0)) + b)) * 4.0))
			R(g, ((x + 3.0) + (b * 3.0)), ((106.0 + (s * 12.0)) - h), 2.0, h, _at(["#4a2020", "#203a2a", "#3a3420", "#2a2a3a", "#5a4a3a"], int((hash_(((b + s) + x)) * 5.0))))

func P_tapeshelf(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var w
	x = _g(p, "x")
	w = _or(_g(p, "w"), 34.0)
	R(g, x, 70.0, w, 74.0, "#1c1612")
	for s in range(0, 7):
		R(g, (x + 2.0), (73.0 + (s * 10.0)), (w - 4.0), 8.0, "#0a0807")
		for b in range(0, int(ceilf(((w - 4.0) / 3.0)))):
			R(g, ((x + 3.0) + (b * 3.0)), (74.0 + (s * 10.0)), 2.0, 7.0, ("#8a1a1a" if (hash_(((x + (s * 31.0)) + b)) > 0.93) else ("#2a2826" if (hash_((((b * 7.0) + s) + x)) > 0.5) else "#3a3632")))

func P_cabinet(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 112.0, 16.0, 32.0, "#3a3e3c")
	for i in range(0, 3):
		R(g, (_g(p, "x") + 1.0), (114.0 + (i * 10.0)), 14.0, 9.0, "#444a48")
		R(g, (_g(p, "x") + 6.0), (117.0 + (i * 10.0)), 4.0, 1.0, "#222")
	if _g(p, "open"):
		R(g, (_g(p, "x") - 4.0), 124.0, 20.0, 9.0, "#4a504e")

func P_sofa(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 124.0, 50.0, 14.0, "#3a2424")
	R(g, _g(p, "x"), 118.0, 50.0, 8.0, "#442a2a")
	R(g, (_g(p, "x") - 3.0), 122.0, 5.0, 16.0, "#301c1c")
	R(g, (_g(p, "x") + 48.0), 122.0, 5.0, 16.0, "#301c1c")
	R(g, (_g(p, "x") + 2.0), 138.0, 2.0, 6.0, "#111")
	R(g, (_g(p, "x") + 46.0), 138.0, 2.0, 6.0, "#111")

func P_fridge(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 102.0, 18.0, 42.0, "#8a8a80")
	R(g, _g(p, "x"), 116.0, 18.0, 1.0, "#5a5a54")
	R(g, (_g(p, "x") + 14.0), 106.0, 1.0, 8.0, "#444")
	R(g, (_g(p, "x") + 14.0), 120.0, 1.0, 10.0, "#444")

func P_sink(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 124.0, 20.0, 6.0, "#8a8a84")
	R(g, (_g(p, "x") + 8.0), 130.0, 4.0, 14.0, "#6a6a64")
	R(g, (_g(p, "x") + 9.0), 118.0, 2.0, 6.0, "#777")
	R(g, (_g(p, "x") + 2.0), 96.0, 16.0, 18.0, "#1a2228")
	R(g, (_g(p, "x") + 1.0), 95.0, 18.0, 1.0, "#555")

func P_tub(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 124.0, 44.0, 14.0, "#9a9890")
	R(g, (_g(p, "x") + 2.0), 124.0, 40.0, 3.0, ("#4a1010" if _g(p, "blood") else "#2a3a40"))
	R(g, (_g(p, "x") + 2.0), 138.0, 3.0, 4.0, "#777")
	R(g, (_g(p, "x") + 39.0), 138.0, 3.0, 4.0, "#777")
	if _g(p, "radio"):
		R(g, (_g(p, "x") + 30.0), 120.0, 8.0, 6.0, "#3a2a1c")
		g.strokeStyle = "#222"
		g.beginPath()
		g.moveTo((_g(p, "x") + 38.0), 122.0)
		g.lineTo((_g(p, "x") + 54.0), 136.0)
		g.stroke()

func P_pool(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var sx
	R(g, _g(p, "x"), 143.0, _g(p, "w"), 12.0, "#0c1e22")
	for i in range(0, int(ceilf((_g(p, "w") / 6.0)))):
		R(g, ((_g(p, "x") + (i * 6.0)) + (sin(((t * 2.0) + i)) * 2.0)), (145.0 + (fmod(i, 3.0) * 3.0)), 3.0, 1.0, "#1c3a40")
	if (_g(p, "live") and (randf() < 0.3)):
		g.strokeStyle = "#cfe8ff"
		g.beginPath()
		sx = (_g(p, "x") + (randf() * _g(p, "w")))
		g.moveTo(sx, 144.0)
		g.lineTo((sx + 3.0), 148.0)
		g.lineTo((sx - 2.0), 151.0)
		g.lineTo((sx + 2.0), 155.0)
		g.stroke()

func L_pool(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + (_g(p, "w") / 2.0)), "y": 148.0, "r": 40.0, "a": (0.8 if (randf() < 0.4) else 0.2), "c": "cool"} if _g(p, "live") else null)

func P_body(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	x = _g(p, "x")
	if not _eq(_g(p, "blood"), false):
		E(g, (x + 14.0), 152.0, 22.0, 4.0, "#3a0808")
	if _g(p, "uncovered"):
		person(g, (x + 14.0), 152.0, {"lying": true, "coat": _or(_g(p, "coat"), "#4a4040"), "skin": "#9a9a8a"})
		return
	g.fillStyle = "#a8a49c"
	g.beginPath()
	g.moveTo(x, 152.0)
	g.quadraticCurveTo((x + 2.0), 145.0, (x + 8.0), 146.0)
	g.quadraticCurveTo((x + 14.0), 143.0, (x + 20.0), 146.0)
	g.quadraticCurveTo((x + 27.0), 144.0, (x + 29.0), 152.0)
	g.fill()
	R(g, (x + 6.0), 147.0, 4.0, 2.0, "#7a3030")
	R(g, (x + 16.0), 149.0, 6.0, 2.0, "#6a2020")
	if _g(p, "hand"):
		R(g, (x + 26.0), 150.0, 4.0, 2.0, "#9a9a8a")

func P_blood(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	E(g, _g(p, "x"), _or(_g(p, "y"), 152.0), _or(_g(p, "w"), 10.0), (_n(_or(_g(p, "w"), 10.0)) / 4.0), "#3a0808")
	if _g(p, "wall"):
		for i in range(0, 6):
			R(g, ((_g(p, "x") - 8.0) + (hash_((_g(p, "x") + i)) * 16.0)), (90.0 + (hash_(((i * 3.0) + _g(p, "x"))) * 30.0)), 2.0, (4.0 + (hash_(i) * 14.0)), "#3a0a0a")

func P_writing(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	g.fillStyle = "#5a0c0c"
	g.set_font("8px monospace")
	g.fillText(_or(_g(p, "text"), ""), _g(p, "x"), _or(_g(p, "y"), 80.0))

func P_chalk(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	g.strokeStyle = "#8a8a80"
	g.beginPath()
	g.ellipse((_g(p, "x") + 26.0), 151.0, 4.0, 2.0, 0.0, 0.0, 6.28)
	g.moveTo((_g(p, "x") + 22.0), 151.0)
	g.lineTo((_g(p, "x") + 4.0), 150.0)
	g.lineTo(_g(p, "x"), 153.0)
	g.moveTo((_g(p, "x") + 14.0), 150.0)
	g.lineTo((_g(p, "x") + 18.0), 155.0)
	g.moveTo((_g(p, "x") + 14.0), 152.0)
	g.lineTo((_g(p, "x") + 10.0), 146.0)
	g.stroke()

func P_ptape(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	for i in range(0, int(ceilf(_or(_g(p, "w"), 40.0))), 6):
		R(g, (_g(p, "x") + i), (120.0 + (sin((i * 0.1)) * 2.0)), 4.0, 2.0, "#b8a020")
	R(g, (_g(p, "x") - 1.0), 116.0, 2.0, 30.0, "#2a2a2a")
	R(g, (_g(p, "x") + _n(_or(_g(p, "w"), 40.0))), 116.0, 2.0, 30.0, "#2a2a2a")

func P_crate(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var s
	s = _or(_g(p, "s"), 16.0)
	R(g, _g(p, "x"), (144.0 - s), s, s, "#3a2c1c")
	R(g, _g(p, "x"), (144.0 - s), s, 1.0, "#4a3a26")
	R(g, (_g(p, "x") + 1.0), ((144.0 - s) + 1.0), 1.0, (s - 2.0), "#2a1e12")
	g.strokeStyle = "#2a1e12"
	g.beginPath()
	g.moveTo(_g(p, "x"), (144.0 - s))
	g.lineTo(_add(_g(p, "x"), s), 144.0)
	g.stroke()

func P_barrel(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 124.0, 14.0, 20.0, "#2a3020")
	R(g, _g(p, "x"), 128.0, 14.0, 1.0, "#1a1e14")
	R(g, _g(p, "x"), 138.0, 14.0, 1.0, "#1a1e14")

func P_pipes(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	for i in range(0, int(ceilf(_or(_g(p, "n"), 3.0)))):
		R(g, (_g(p, "x") + (i * 7.0)), 18.0, 4.0, 122.0, "#2a2e2c")
		R(g, (_g(p, "x") + (i * 7.0)), (60.0 + (i * 13.0)), 6.0, 3.0, "#3a403c")
	if _g(p, "drip"):
		R(g, (_g(p, "x") + 2.0), (40.0 + fmod((float(Time.get_ticks_msec()) / 8.0), 100.0)), 1.0, 2.0, "#5a7a8a")

func P_gear(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var cx; var cy; var r; var a; var an
	cx = _g(p, "x")
	cy = _or(_g(p, "y"), 70.0)
	r = _or(_g(p, "r"), 26.0)
	a = ((t * _n(_or(_g(p, "spd"), 0.4))) * (-1.0 if _g(p, "rev") else 1.0))
	g.fillStyle = "#2e2618"
	for i in range(0, 12):
		an = (a + (i * 0.5236))
		g.save()
		g.translate(cx, cy)
		g.rotate(an)
		g.fillRect(-3.0, (-r - 4.0), 6.0, 6.0)
		g.restore()
	E(g, cx, cy, r, r, "#2e2618")
	E(g, cx, cy, (r - 6.0), (r - 6.0), "#1c170f")
	E(g, cx, cy, 4.0, 4.0, "#3e3424")
	for i in range(0, 4):
		g.save()
		g.translate(cx, cy)
		g.rotate((a + (i * 1.57)))
		g.fillStyle = "#2e2618"
		g.fillRect(-2.0, 0.0, 4.0, (r - 6.0))
		g.restore()
	if _g(p, "blood"):
		E(g, (cx - (r * 0.5)), (cy + (r * 0.6)), 5.0, 3.0, "#4a0a0a")

func hand(g = null, cx = null, cy = null, a = null, len_ = null, w = null, col = null, _a7 = null):
	var ca; var sa
	ca = cos(a)
	sa = sin(a)
	g.fillStyle = col
	g.beginPath()
	g.moveTo((cx - ((ca * len_) * 0.18)), (cy - ((sa * len_) * 0.18)))
	g.lineTo((cx - (sa * w)), (cy + (ca * w)))
	g.lineTo((cx + (ca * len_)), (cy + (sa * len_)))
	g.lineTo((cx + (sa * w)), (cy - (ca * w)))
	g.closePath()
	g.fill()

func P_clockface(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var cx; var cy; var r; var lit; var fg; var an; var q; var h5; var r0; var r1; var a1; var a2
	cx = _g(p, "x")
	cy = _or(_g(p, "y"), 66.0)
	r = _or(_g(p, "r"), 34.0)
	lit = (lightning > 0.0)
	E(g, cx, cy, (r + 4.0), (r + 4.0), "#120e0a")
	E(g, cx, cy, (r + 2.5), (r + 2.5), "#4a3e2c")
	E(g, (cx - 0.6), (cy - 0.6), (r + 1.0), (r + 1.0), "#2a2218")
	fg = g.createRadialGradient((cx - (r * 0.3)), (cy - (r * 0.3)), 1.0, cx, cy, r)
	fg.addColorStop(0.0, ("#f0ead0" if lit else "#a8a088"))
	fg.addColorStop(0.75, ("#c8c0a0" if lit else "#7a7260"))
	fg.addColorStop(1.0, ("#8a8268" if lit else "#4a4436"))
	g.fillStyle = fg
	g.beginPath()
	g.arc(cx, cy, r, 0.0, 6.2832)
	g.fill()
	g.strokeStyle = "rgba(30,24,16,0.6)"
	g.line_width = 0.8
	g.beginPath()
	g.arc(cx, cy, (r * 0.82), 0.0, 6.2832)
	g.stroke()
	for i in range(0, 60):
		an = (i * 0.10472)
		q = (fmod(i, 15.0) == 0.0)
		h5 = (fmod(i, 5.0) == 0.0)
		r0 = (r * (0.62 if q else (0.7 if h5 else 0.86)))
		r1 = (r * 0.95)
		g.strokeStyle = "#1a1610"
		g.line_width = (2.0 if q else (1.3 if h5 else 0.6))
		g.beginPath()
		g.moveTo((cx + (cos(an) * r0)), (cy + (sin(an) * r0)))
		g.lineTo((cx + (cos(an) * r1)), (cy + (sin(an) * r1)))
		g.stroke()
	g.strokeStyle = "rgba(20,16,10,0.7)"
	g.line_width = 0.7
	g.beginPath()
	g.moveTo((cx + (r * 0.3)), (cy - (r * 0.95)))
	g.lineTo((cx + (r * 0.22)), (cy - (r * 0.6)))
	g.lineTo((cx + (r * 0.36)), (cy - (r * 0.35)))
	g.moveTo((cx + (r * 0.22)), (cy - (r * 0.6)))
	g.lineTo((cx + (r * 0.05)), (cy - (r * 0.5)))
	g.stroke()
	a1 = (-t * 0.3)
	a2 = (-t * 3.6)
	hand(g, (cx + 0.8), (cy + 0.8), a1, (r * 0.52), max(1.2, (r * 0.07)), "rgba(0,0,0,0.3)")
	hand(g, (cx + 0.8), (cy + 0.8), a2, (r * 0.8), max(0.8, (r * 0.045)), "rgba(0,0,0,0.3)")
	hand(g, cx, cy, a1, (r * 0.52), max(1.2, (r * 0.07)), "#100c08")
	hand(g, cx, cy, a2, (r * 0.8), max(0.8, (r * 0.045)), "#100c08")
	E(g, cx, cy, max(1.5, (r * 0.07)), max(1.5, (r * 0.07)), "#3a2e1e")
	g.fillStyle = "rgba(255,255,255,0.07)"
	g.beginPath()
	g.ellipse((cx - (r * 0.3)), (cy - (r * 0.4)), (r * 0.5), (r * 0.25), -0.5, 0.0, 6.2832)
	g.fill()

func L_clockface(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": _g(p, "x"), "y": _or(_g(p, "y"), 66.0), "r": 50.0, "a": 0.4, "c": "cool"}

func P_console(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var v
	x = _g(p, "x")
	R(g, x, 118.0, 50.0, 8.0, "#2a2a30")
	R(g, (x + 2.0), 126.0, 46.0, 18.0, "#1c1c22")
	for i in range(0, 8):
		R(g, ((x + 3.0) + (i * 6.0)), 119.0, 2.0, 5.0, "#111")
		R(g, ((x + 3.0) + (i * 6.0)), int((120.0 + ((sin(((t * 3.0) + i)) + 1.0) * 1.5))), 2.0, 1.0, "#aaa")
	R(g, (x + 6.0), 106.0, 12.0, 9.0, "#141414")
	v = ((sin((t * 7.0)) + 1.0) * 4.0)
	R(g, (x + 7.0), 107.0, 10.0, 7.0, "#3a3010")
	g.strokeStyle = "#111"
	g.beginPath()
	g.moveTo((x + 12.0), 114.0)
	g.lineTo(_add((x + 8.0), v), 108.0)
	g.stroke()
	R(g, (x + 28.0), 106.0, 12.0, 9.0, "#141414")
	R(g, (x + 29.0), 107.0, 10.0, 7.0, "#3a3010")
	R(g, (x + 44.0), 120.0, 2.0, 2.0, ("#f33" if (sin((t * 5.0)) > 0.0) else "#400"))

func L_console(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + 20.0), "y": 110.0, "r": 30.0, "a": 0.5, "c": "warm"}

func P_mic(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 108.0, 1.0, 12.0, "#333")
	R(g, (_g(p, "x") - 2.0), 103.0, 5.0, 6.0, "#222")
	R(g, (_g(p, "x") - 1.0), 104.0, 3.0, 4.0, "#444")

func P_onair(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 70.0, 24.0, 9.0, "#1a0a0a")
	R(g, (_g(p, "x") + 1.0), 71.0, 22.0, 7.0, (("#c01818" if (sin((t * 2.0)) > -0.6) else "#600") if _g(p, "on") else "#300a0a"))
	g.fillStyle = "#ffd0d0"
	g.set_font("6px monospace")
	if _g(p, "on"):
		g.fillText("ON AIR", (_g(p, "x") + 2.0), 77.0)

func L_onair(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + 12.0), "y": 74.0, "r": 30.0, "a": 0.6, "c": "red"} if _g(p, "on") else null)

func P_hook(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var sw
	sw = (sin(((t * 0.8) + _g(p, "x"))) * 2.0)
	R(g, (_g(p, "x") - 20.0), 24.0, 50.0, 2.0, "#333")
	g.strokeStyle = "#555"
	g.beginPath()
	g.moveTo(_g(p, "x"), 26.0)
	g.lineTo(_add(_g(p, "x"), sw), 50.0)
	g.stroke()
	g.fillStyle = ("#5a4848" if _g(p, "human") else "#5a2222")
	g.beginPath()
	g.ellipse(_add(_g(p, "x"), sw), 72.0, 6.0, 20.0, (sw * 0.02), 0.0, 6.28)
	g.fill()
	R(g, (_add(_g(p, "x"), sw) - 3.0), 66.0, 6.0, 2.0, ("#3a2a2a" if _g(p, "human") else "#7a3a3a"))
	if _g(p, "frost"):
		R(g, (_add(_g(p, "x"), sw) - 5.0), 60.0, 3.0, 2.0, "#c8d8e0")
		R(g, (_add(_g(p, "x"), sw) + 2.0), 80.0, 3.0, 2.0, "#c8d8e0")

func P_icicles(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	for i in range(0, int(ceilf(_or(_g(p, "w"), 80.0))), 5):
		R(g, (_g(p, "x") + i), 19.0, 1.0, (2.0 + (hash_((i + _g(p, "x"))) * 7.0)), "#9ab0c0")

func P_cabin(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 96.0, 60.0, 46.0, "#1c1612")
	g.fillStyle = "#140f0c"
	g.beginPath()
	g.moveTo((_g(p, "x") - 6.0), 98.0)
	g.lineTo((_g(p, "x") + 30.0), 74.0)
	g.lineTo((_g(p, "x") + 66.0), 98.0)
	g.fill()
	for i in range(0, 6):
		R(g, _g(p, "x"), (100.0 + (i * 7.0)), 60.0, 1.0, "#120e0b")
	R(g, (_g(p, "x") + 8.0), 108.0, 12.0, 10.0, ("#5a4a20" if _g(p, "lit") else "#08080a"))
	if _g(p, "sign"):
		R(g, (_g(p, "x") + 30.0), 86.0, 20.0, 6.0, "#3a2a1a")

func L_cabin(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + 14.0), "y": 112.0, "r": 26.0, "a": 0.6, "c": "warm"} if _g(p, "lit") else null)

func P_dock(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var w; var y; var deep
	x = _g(p, "x")
	w = _or(_g(p, "w"), 80.0)
	y = _or(_g(p, "y"), 140.0)
	deep = (y + 40.0)
	if _g(p, "water"):
		R(g, (x - 6.0), (y + 3.0), (w + 12.0), ((H - y) - 3.0), "#0a1118")
		for k in range(0, int(ceilf((w / 6.0)))):
			R(g, ((x + (hash_(k) * w)) + (sin((_n(_or(t, 0.0)) + k)) * 3.0)), ((y + 6.0) + (hash_((k + 9.0)) * ((H - y) - 8.0))), (3.0 + (hash_(k) * 6.0)), 1.0, "#1a2836")
	for i in range(4, int(ceilf(w)), 22):
		R(g, (x + i), (y + 2.0), 3.0, (deep - y), "#140f0a")
		R(g, (x + i), (y + 2.0), 1.0, (deep - y), "#241a12")
	R(g, x, (y - 1.0), w, 4.0, "#3a2c1e")
	R(g, x, (y - 1.0), w, 1.0, "#5a4630")
	R(g, x, (y + 3.0), w, 1.0, "#120c08")
	for i in range(0, int(ceilf(w)), 9):
		R(g, (x + i), (y - 1.0), 1.0, 4.0, "#2a2016")
	R(g, (_add(x, w) - 3.0), (y - 12.0), 3.0, 12.0, "#2a2016")
	R(g, (_add(x, w) - 3.0), (y - 12.0), 1.0, 12.0, "#4a3a28")

func P_water(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 141.0, _or(_g(p, "w"), 200.0), 39.0, "#0a1218")
	for i in range(0, int(ceilf((_n(_or(_g(p, "w"), 200.0)) / 8.0)))):
		R(g, ((_g(p, "x") + (i * 8.0)) + (sin((t + i)) * 3.0)), (146.0 + (fmod(i, 5.0) * 6.0)), 5.0, 1.0, "#16222c")

func P_boat(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var y
	x = _g(p, "x")
	y = _or(_g(p, "y"), 140.0)
	g.fillStyle = "#1e140e"
	g.beginPath()
	g.moveTo((x - 2.0), (y - 7.0))
	g.lineTo((x + 44.0), (y - 7.0))
	g.quadraticCurveTo((x + 40.0), (y + 3.0), (x + 32.0), (y + 3.0))
	g.lineTo((x + 8.0), (y + 3.0))
	g.quadraticCurveTo((x + 1.0), (y + 2.0), (x - 2.0), (y - 7.0))
	g.fill()
	R(g, (x - 2.0), (y - 8.0), 46.0, 2.0, "#4a3624")
	R(g, (x + 2.0), (y - 4.0), 38.0, 1.0, "#2e2016")
	R(g, (x + 6.0), (y - 1.0), 30.0, 1.0, "#2a1c12")
	R(g, (x + 18.0), (y - 10.0), 10.0, 2.0, "#3a2a1c")
	R(g, (x + 10.0), (y - 16.0), 1.0, 14.0, "#5a4a38")
	R(g, (x + 9.0), (y - 3.0), 3.0, 4.0, "#4a3a28")

func P_ribbon(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 149.0, 5.0, 2.0, "#b01010")
	R(g, (_g(p, "x") + 1.0), 151.0, 1.0, 3.0, "#b01010")
	R(g, (_g(p, "x") + 3.0), 151.0, 1.0, 2.0, "#b01010")
	if (sin((t * 3.0)) > 0.7):
		R(g, (_g(p, "x") + 2.0), 148.0, 1.0, 1.0, "#ff8080")

func P_tree(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, (_g(p, "x") + 5.0), 70.0, 5.0, 74.0, "#0c0c0a")
	for k in range(0, 7):
		R(g, ((_g(p, "x") + 7.0) - (4.0 + (k * 4.0))), (40.0 + (k * 10.0)), (8.0 + (k * 8.0)), 10.0, "#0a100c")

func P_carousel(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var w; var s; var ph; var px; var bob
	x = _g(p, "x")
	w = 100.0
	s = (_n(_or(_g(p, "spd"), 0.0)) * t)
	g.fillStyle = "#2a1220"
	g.beginPath()
	g.moveTo((x - 6.0), 74.0)
	g.lineTo((x + (w / 2.0)), 52.0)
	g.lineTo((_add(x, w) + 6.0), 74.0)
	g.fill()
	for i in range(0, 12):
		R(g, ((x - 6.0) + (i * 9.5)), 74.0, 5.0, 4.0, ("#6a1a2a" if fmod(i, 2.0) else "#c0a050"))
	R(g, x, 130.0, w, 8.0, "#2a1a1a")
	R(g, ((x + (w / 2.0)) - 3.0), 74.0, 6.0, 56.0, "#5a4a30")
	for i in range(0, 6):
		ph = fmod(((i / 6.0) + (s * 0.12)), 1.0)
		px = ((x + 8.0) + (ph * (w - 16.0)))
		bob = (sin((((t * 3.0) * (1.0 if _g(p, "spd") else 0.0)) + i)) * 4.0)
		R(g, px, 78.0, 1.0, 52.0, "#9a8a50")
		R(g, (px - 6.0), (104.0 + bob), 12.0, 6.0, ("#3a2a2a" if ((i == 2.0) and _g(p, "victim")) else "#b8b0a0"))
		R(g, (px + 4.0), (100.0 + bob), 3.0, 6.0, "#b8b0a0")
		R(g, (px - 5.0), (110.0 + bob), 1.0, 5.0, "#b8b0a0")
		R(g, (px + 4.0), (110.0 + bob), 1.0, 5.0, "#b8b0a0")
		if ((i == 2.0) and _g(p, "victim")):
			R(g, (px - 2.0), (94.0 + bob), 4.0, 10.0, "#5a2a3a")
			R(g, (px - 2.0), (90.0 + bob), 4.0, 4.0, "#a09080")

func L_carousel(p = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + 50.0), "y": 74.0, "r": 70.0, "a": ((0.7 + (sin((t * 9.0)) * 0.2)) if _g(p, "spd") else 0.3), "c": "warm"}

func P_mirror(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var pl
	x = _g(p, "x")
	R(g, (x - 2.0), 90.0, 24.0, 54.0, "#3a3020")
	R(g, x, 92.0, 20.0, 50.0, "#141822")
	g.save()
	g.beginPath()
	g.rect(x, 92.0, 20.0, 50.0)
	g.clip()
	pl = player
	if _g(p, "wrong"):
		person(g, (x + 10.0), 150.0, _assign({}, ELIAS, {"dir": -1.0}), t)
		R(g, (x + 7.0), 124.0, 1.0, 1.0, "#f00")
		R(g, (x + 11.0), 124.0, 1.0, 1.0, "#f00")
	elif (pl and (absf((_g(pl, "x") - (x + 10.0))) < 40.0)):
		person(g, ((x + 10.0) + (((x + 10.0) - _g(pl, "x")) * 0.3)), 150.0, _assign({}, ELIAS, {"dir": -(_g(pl, "dir")), "frame": _g(pl, "frame"), "moving": _g(pl, "moving")}), t)
	g.fillStyle = "rgba(150,170,200,0.12)"
	g.fillRect(x, 92.0, 20.0, 50.0)
	R(g, (x + 3.0), 94.0, 2.0, 30.0, "rgba(255,255,255,0.08)")
	if _g(p, "crack"):
		g.strokeStyle = "rgba(200,200,220,0.5)"
		g.beginPath()
		g.moveTo((x + 4.0), 96.0)
		g.lineTo((x + 12.0), 112.0)
		g.lineTo((x + 8.0), 124.0)
		g.moveTo((x + 12.0), 112.0)
		g.lineTo((x + 18.0), 118.0)
		g.stroke()
	g.restore()

func P_wheelchair(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	g.strokeStyle = "#4a4a4a"
	g.beginPath()
	g.arc((_g(p, "x") + 6.0), 138.0, 6.0, 0.0, 6.28)
	g.stroke()
	R(g, _g(p, "x"), 126.0, 14.0, 2.0, "#3a3a3a")
	R(g, (_g(p, "x") + 12.0), 112.0, 2.0, 16.0, "#3a3a3a")

func P_projector(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 112.0, 22.0, 14.0, "#222")
	E(g, (_g(p, "x") + 5.0), 108.0, 6.0, 6.0, "#2a2a2a")
	E(g, (_g(p, "x") + 16.0), 108.0, 6.0, 6.0, "#2a2a2a")
	R(g, (_g(p, "x") + 22.0), 116.0, 5.0, 5.0, "#444")
	R(g, (_g(p, "x") + 6.0), 126.0, 10.0, 18.0, "#1a1a1a")

func L_projector(p = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + 27.0), "y": 118.0, "r": 40.0, "a": (0.7 + (randf() * 0.2)), "c": "warm"} if _g(p, "on") else null)

func P_screen(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 30.0, _or(_g(p, "w"), 120.0), 70.0, "#0e0c0c")
	R(g, (_g(p, "x") + 2.0), 32.0, (_n(_or(_g(p, "w"), 120.0)) - 4.0), 66.0, ("#5a5650" if _g(p, "on") else "#1a1818"))
	if _g(p, "on"):
		staticNoise(g, 0.35, (_g(p, "x") + 2.0), 32.0, (_n(_or(_g(p, "w"), 120.0)) - 4.0), 66.0)
		if (sin((t * 0.7)) > 0.3):
			R(g, (_g(p, "x") + 20.0), 70.0, 80.0, 2.0, "#2a2620")
			child(g, (_g(p, "x") + 60.0), 72.0, {}, t)
			R(g, (_g(p, "x") + 70.0), 52.0, 3.0, 20.0, "#1a1610")

func L_screen(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + (_n(_or(_g(p, "w"), 120.0)) / 2.0)), "y": 64.0, "r": 80.0, "a": 0.5, "c": "cool", "flick": true} if _g(p, "on") else null)

func P_seats(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	for i in range(0, int(ceilf(_or(_g(p, "n"), 6.0)))):
		R(g, (_g(p, "x") + (i * 14.0)), 150.0, 12.0, 10.0, "#3a1416")
		R(g, (_g(p, "x") + (i * 14.0)), 146.0, 12.0, 4.0, "#4a1a1c")

func tongue(g = null, cx = null, by = null, w = null, h = null, sw = null, c = null, _a7 = null):
	g.fillStyle = c
	g.beginPath()
	g.moveTo((cx - (w / 2.0)), by)
	g.quadraticCurveTo((cx - (w / 2.0)), (by - (h * 0.55)), _add(cx, sw), (by - h))
	g.quadraticCurveTo((cx + (w / 2.0)), (by - (h * 0.55)), (cx + (w / 2.0)), by)
	g.closePath()
	g.fill()

func P_fire(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var w; var hm; var by; var n; var cw; var gr; var LAY; var ph; var cx; var fh; var et; var ex; var ey
	w = _or(_g(p, "w"), 30.0)
	hm = _or(_g(p, "h"), 30.0)
	by = _or(_g(p, "base"), 151.0)
	n = max(3.0, roundf((w / 7.0)))
	cw = (w / float(n))
	gr = g.createRadialGradient((_g(p, "x") + (w / 2.0)), (by - 4.0), 0.0, (_g(p, "x") + (w / 2.0)), (by - 4.0), ((w * 0.6) + 14.0))
	gr.addColorStop(0.0, "rgba(255,110,30,0.35)")
	gr.addColorStop(1.0, "rgba(255,60,10,0)")
	g.fillStyle = gr
	g.fillRect(((_g(p, "x") - (w * 0.1)) - 14.0), ((by - (w * 0.6)) - 18.0), ((w * 1.2) + 28.0), ((w * 0.6) + 22.0))
	LAY = [["#7a1606", 1.0, 1.25], ["#c83a0c", 0.82, 1.0], ["#ee8a1c", 0.58, 0.72], ["#ffd870", 0.32, 0.42]]
	for l in range(0, int(ceilf(_len(LAY)))):
		for i in range(0, int(ceilf(n))):
			ph = ((t * (5.0 + (hash_(i) * 4.0))) + (i * 1.9))
			cx = ((_g(p, "x") + ((i + 0.5) * cw)) + (sin(((t * 4.0) + (i * 2.1))) * 1.2))
			fh = ((hm * (0.5 + ((0.5 * absf(sin(ph))) * (0.7 + (hash_((i + 3.0)) * 0.3))))) * LAY[l][1])
			tongue(g, cx, by, ((cw * LAY[l][2]) * 1.3), fh, ((sin(((t * 7.0) + (i * 1.3))) * cw) * 0.45), LAY[l][0])
	for i in range(0, int(ceilf((6.0 + (w / 10.0))))):
		et = fmod(((t * 0.7) + hash_((i * 7.0))), 1.0)
		ex = ((_g(p, "x") + (hash_(i) * w)) + (sin(((t * 3.0) + i)) * 3.0))
		ey = ((by - (hm * 0.6)) - ((et * hm) * 1.6))
		R(g, ex, ey, 1.0, 1.0, ("#ffc060" if (et < 0.5) else "#c05020"))
	R(g, (_g(p, "x") - 2.0), (by - 1.0), (w + 4.0), 2.0, "#1a0a06")

func L_fire(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + (_n(_or(_g(p, "w"), 30.0)) / 2.0)), "y": 132.0, "r": (70.0 + (randf() * 10.0)), "a": 1.0, "c": "fire"}

func P_smoke(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	for i in range(0, 12):
		g.fillStyle = "rgba(30,26,24,0.35)"
		g.beginPath()
		g.arc(((_g(p, "x") + (hash_(i) * _n(_or(_g(p, "w"), 100.0)))) + (sin((t + i)) * 8.0)), (30.0 + (hash_((i + 3.0)) * 40.0)), (14.0 + (hash_((i + 5.0)) * 10.0)), 0.0, 6.28)
		g.fill()

func P_tank(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x; var w; var lv; var wy; var py
	x = _g(p, "x")
	w = _or(_g(p, "w"), 60.0)
	lv = (0.5 if (_g(p, "level") == null) else _g(p, "level"))
	R(g, (x - 2.0), 40.0, (w + 4.0), 104.0, "#2a3230")
	R(g, x, 42.0, w, 100.0, "#0c1416")
	wy = (142.0 - (100.0 * lv))
	R(g, x, wy, w, (142.0 - wy), "#16343a")
	for i in range(0, int(ceilf((w / 6.0)))):
		R(g, (x + (i * 6.0)), (wy + (sin(((t * 3.0) + i)) * 1.0)), 4.0, 1.0, "#2a5a64")
	for i in range(0, 6):
		R(g, (x + (hash_(i) * w)), (wy + fmod(((t * 20.0) + (i * 15.0)), (142.0 - wy))), 1.0, 1.0, "#4a8a94")
	if _g(p, "person"):
		py = min(142.0, (wy + 32.0))
		person(g, (x + (w / 2.0)), py, _assign({}, REYES, {"dir": -1.0}), t)
	R(g, (x + 6.0), 42.0, 1.0, 100.0, "rgba(255,255,255,0.06)")
	for i in range(0, 4):
		R(g, (x - 2.0), (50.0 + (i * 26.0)), (w + 4.0), 2.0, "#3a4442")

func P_valve(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, (_g(p, "x") + 4.0), 100.0, 3.0, 44.0, "#2a2e2c")
	g.strokeStyle = _or(_g(p, "c"), "#8a2020")
	g.line_width = 2.0
	g.beginPath()
	g.arc((_g(p, "x") + 5.0), 100.0, 6.0, 0.0, 6.28)
	g.stroke()
	g.line_width = 1.0
	R(g, (_g(p, "x") - 1.0), 99.0, 12.0, 2.0, _or(_g(p, "c"), "#8a2020"))
	R(g, (_g(p, "x") + 4.0), 94.0, 2.0, 12.0, _or(_g(p, "c"), "#8a2020"))

func P_monitors(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var cols; var rows; var x; var y; var k
	cols = _or(_g(p, "cols"), 4.0)
	rows = _or(_g(p, "rows"), 3.0)
	for cx in range(0, int(ceilf(cols))):
		for cy in range(0, int(ceilf(rows))):
			x = (_g(p, "x") + (cx * 20.0))
			y = (50.0 + (cy * 18.0))
			R(g, x, y, 18.0, 16.0, "#1a1a1a")
			R(g, (x + 2.0), (y + 2.0), 14.0, 11.0, "#3a3e3a")
			staticNoise(g, 0.7, (x + 2.0), (y + 2.0), 14.0, 11.0)
			k = fmod(((cx + (cy * cols)) + int((t * 0.5))), 5.0)
			if (k == 0.0):
				R(g, (x + 6.0), (y + 5.0), 6.0, 3.0, "#ddd")
				R(g, (x + 8.0), (y + 5.0), 2.0, 3.0, "#100")
			if (k == 2.0):
				R(g, (x + 7.0), (y + 3.0), 4.0, 2.0, "#0a0a0a")
				R(g, (x + 8.0), (y + 5.0), 2.0, 2.0, "#1a1a1a")
				R(g, (x + 6.0), (y + 7.0), 6.0, 6.0, "#0e0e0e")

func L_monitors(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + (_n(_or(_g(p, "cols"), 4.0)) * 10.0)), "y": 70.0, "r": 70.0, "a": 0.7, "c": "cool", "flick": true}

func P_car(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	x = _g(p, "x")
	R(g, x, 124.0, 70.0, 14.0, _or(_g(p, "c"), "#2a2a34"))
	R(g, (x + 14.0), 112.0, 36.0, 12.0, _or(_g(p, "c"), "#2a2a34"))
	R(g, (x + 17.0), 114.0, 14.0, 9.0, "#0a0e14")
	R(g, (x + 33.0), 114.0, 14.0, 9.0, "#0a0e14")
	E(g, (x + 14.0), 139.0, 6.0, 6.0, "#0a0a0a")
	E(g, (x + 56.0), 139.0, 6.0, 6.0, "#0a0a0a")
	E(g, (x + 14.0), 139.0, 2.0, 2.0, "#444")
	E(g, (x + 56.0), 139.0, 2.0, 2.0, "#444")
	R(g, (x + 68.0), 126.0, 3.0, 3.0, ("#ffeab0" if _g(p, "lights") else "#555"))
	R(g, (x - 1.0), 126.0, 2.0, 3.0, "#5a1010")

func L_car(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return ({"x": (_g(p, "x") + 90.0), "y": 128.0, "r": 46.0, "a": 0.8, "c": "warm"} if _g(p, "lights") else null)

func P_streetlamp(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 50.0, 3.0, 94.0, "#1a1a1c")
	R(g, _g(p, "x"), 50.0, 14.0, 2.0, "#1a1a1c")
	R(g, (_g(p, "x") + 10.0), 52.0, 6.0, 3.0, ("#333" if _g(p, "off") else "#e8d8a0"))

func L_streetlamp(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return (null if _g(p, "off") else {"x": (_g(p, "x") + 13.0), "y": 56.0, "r": 64.0, "a": 0.9, "c": "sodium", "flick": _g(p, "flick"), "shaft": "down"})

func P_booth(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 90.0, 24.0, 54.0, "#3a1414")
	R(g, (_g(p, "x") + 3.0), 96.0, 18.0, 40.0, "#10141a")
	R(g, (_g(p, "x") + 8.0), 108.0, 6.0, 10.0, "#111")
	R(g, _g(p, "x"), 88.0, 24.0, 4.0, "#5a1c1c")

func L_booth(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + 12.0), "y": 100.0, "r": 30.0, "a": 0.6, "c": "cool"}

func P_fence(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	for i in range(0, int(ceilf(_or(_g(p, "w"), 80.0))), 6):
		R(g, (_g(p, "x") + i), 112.0, 2.0, 32.0, "#1a1a1a")
	R(g, _g(p, "x"), 116.0, _or(_g(p, "w"), 80.0), 1.0, "#222")
	R(g, _g(p, "x"), 130.0, _or(_g(p, "w"), 80.0), 1.0, "#222")

func P_poster(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), _or(_g(p, "y"), 60.0), 16.0, 22.0, _or(_g(p, "c"), "#6a5a40"))
	R(g, (_g(p, "x") + 3.0), (_n(_or(_g(p, "y"), 60.0)) + 3.0), 10.0, 8.0, "#2a2018")
	R(g, (_g(p, "x") + 3.0), (_n(_or(_g(p, "y"), 60.0)) + 14.0), 10.0, 1.0, "#2a2018")
	R(g, (_g(p, "x") + 3.0), (_n(_or(_g(p, "y"), 60.0)) + 17.0), 7.0, 1.0, "#2a2018")

func P_frame(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), _or(_g(p, "y"), 56.0), 22.0, 18.0, "#3a2a14")
	R(g, (_g(p, "x") + 2.0), (_n(_or(_g(p, "y"), 56.0)) + 2.0), 18.0, 14.0, _or(_g(p, "c"), "#2a3028"))
	if _g(p, "face"):
		R(g, (_g(p, "x") + 8.0), (_n(_or(_g(p, "y"), 56.0)) + 4.0), 6.0, 7.0, "#8a7a6a")
		R(g, (_g(p, "x") + 6.0), (_n(_or(_g(p, "y"), 56.0)) + 11.0), 10.0, 5.0, "#3a3030")
		if _g(p, "scratched"):
			R(g, (_g(p, "x") + 7.0), (_n(_or(_g(p, "y"), 56.0)) + 6.0), 8.0, 2.0, "#111")

func P_board(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var pts; var q; var i
	R(g, _g(p, "x"), 52.0, 50.0, 36.0, "#4a3420")
	R(g, (_g(p, "x") + 2.0), 54.0, 46.0, 32.0, "#7a5a38")
	pts = [[8.0, 60.0], [22.0, 58.0], [40.0, 62.0], [14.0, 76.0], [32.0, 78.0], [44.0, 80.0]]
	g.strokeStyle = "#a01818"
	g.beginPath()
	g.moveTo((_g(p, "x") + 10.0), 62.0)
	var _arr2 = pts
	for _i2_k in range(_arr2.size()):
		q = _arr2[_i2_k]
		g.lineTo((_add(_g(p, "x"), q[0]) + 2.0), (q[1] + 2.0))
	g.stroke()
	var _arr3 = pts
	for i_k in range(_arr3.size()):
		i = i_k
		q = _arr3[i_k]
		R(g, _add(_g(p, "x"), q[0]), q[1], 6.0, 7.0, ("#c8c0b0" if fmod(i, 2.0) else "#9a9890"))
		R(g, (_add(_g(p, "x"), q[0]) + 2.0), (q[1] - 1.0), 1.0, 1.0, "#c01010")

func P_switchbox(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 96.0, 18.0, 26.0, "#3a3e3a")
	R(g, (_g(p, "x") + 2.0), 98.0, 14.0, 22.0, "#2a2e2a")
	for i in range(0, 4):
		R(g, (_g(p, "x") + 4.0), (100.0 + (i * 5.0)), 10.0, 3.0, ("#1a1a1a" if _g(p, "off") else "#6a2020"))
	R(g, (_g(p, "x") + 8.0), 122.0, 2.0, 20.0, "#222")

func P_radio(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 116.0, 20.0, 12.0, "#4a3020")
	R(g, (_g(p, "x") + 2.0), 118.0, 9.0, 8.0, "#2a1a10")
	E(g, (_g(p, "x") + 15.0), 122.0, 3.0, 3.0, "#a08050")
	R(g, (_g(p, "x") + 2.0), 128.0, 16.0, 16.0, "#2a1e14")

func P_table(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 126.0, _or(_g(p, "w"), 30.0), 3.0, "#3a2a1c")
	R(g, (_g(p, "x") + 2.0), 129.0, 2.0, 15.0, "#2a1e14")
	R(g, ((_g(p, "x") + _n(_or(_g(p, "w"), 30.0))) - 4.0), 129.0, 2.0, 15.0, "#2a1e14")

func P_candle(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), _or(_g(p, "y"), 120.0), 2.0, 6.0, "#c8c0a0")
	R(g, _g(p, "x"), ((_n(_or(_g(p, "y"), 120.0)) - 3.0) + sin((t * 12.0))), 2.0, 3.0, "#ffb040")

func L_candle(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(p, "x") + 1.0), "y": (_n(_or(_g(p, "y"), 120.0)) - 3.0), "r": (26.0 + (randf() * 3.0)), "a": 0.8, "c": "fire"}

func P_cassette(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 146.0, 9.0, 6.0, "#1a1a1a")
	R(g, (_g(p, "x") + 1.0), 147.0, 7.0, 2.0, "#c8c0a8")
	R(g, (_g(p, "x") + 2.0), 150.0, 2.0, 1.0, "#444")
	R(g, (_g(p, "x") + 5.0), 150.0, 2.0, 1.0, "#444")
	if (sin((t * 4.0)) > 0.5):
		R(g, (_g(p, "x") + 4.0), 144.0, 1.0, 1.0, "#fff")

func P_item(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	if (sin((t * 4.0)) > 0.2):
		R(g, _g(p, "x"), (_n(_or(_g(p, "y"), 146.0)) - 2.0), 1.0, 1.0, "#fff")
		R(g, (_g(p, "x") - 1.0), (_n(_or(_g(p, "y"), 146.0)) - 1.0), 3.0, 1.0, "rgba(255,255,255,0.4)")
	R(g, (_g(p, "x") - 2.0), _or(_g(p, "y"), 146.0), 4.0, 3.0, _or(_g(p, "c"), "#b8a060"))

func P_note(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), _or(_g(p, "y"), 96.0), 8.0, 10.0, "#c8c0a8")
	R(g, (_g(p, "x") + 1.0), (_n(_or(_g(p, "y"), 96.0)) + 2.0), 6.0, 1.0, "#555")
	R(g, (_g(p, "x") + 1.0), (_n(_or(_g(p, "y"), 96.0)) + 4.0), 5.0, 1.0, "#555")
	R(g, (_g(p, "x") + 1.0), (_n(_or(_g(p, "y"), 96.0)) + 6.0), 6.0, 1.0, "#555")

func P_keypad(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 106.0, 10.0, 14.0, "#2a2a2a")
	for i in range(0, 9):
		R(g, ((_g(p, "x") + 2.0) + (fmod(i, 3.0) * 2.0)), (108.0 + (int((i / 3.0)) * 3.0)), 1.0, 2.0, "#777")
	R(g, (_g(p, "x") + 7.0), 107.0, 1.0, 1.0, ("#f22" if (sin((t * 3.0)) > 0.0) else "#400"))

func P_safe(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 116.0, 24.0, 28.0, "#2a2c2e")
	R(g, (_g(p, "x") + 2.0), 118.0, 20.0, 24.0, "#33363a")
	E(g, (_g(p, "x") + 12.0), 128.0, 5.0, 5.0, "#1a1a1a")
	E(g, (_g(p, "x") + 12.0), 128.0, 2.0, 2.0, "#888")
	R(g, (_g(p, "x") + 19.0), 126.0, 2.0, 6.0, "#555")

func P_hide(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 98.0, 22.0, 46.0, "#2a2018")
	R(g, (_g(p, "x") + 1.0), 100.0, 20.0, 42.0, "#33281e")
	R(g, (_g(p, "x") + 10.0), 100.0, 1.0, 42.0, "#1a120c")
	R(g, (_g(p, "x") + 8.0), 120.0, 1.0, 3.0, "#888")
	R(g, (_g(p, "x") + 12.0), 120.0, 1.0, 3.0, "#888")
	for i in range(0, 4):
		R(g, (_g(p, "x") + 3.0), (104.0 + (i * 3.0)), 6.0, 1.0, "#1a120c")

func P_vent(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 30.0, 20.0, 10.0, "#1a1a1a")
	for i in range(0, 4):
		R(g, (_g(p, "x") + 1.0), (31.0 + (i * 2.0)), 18.0, 1.0, "#333")

func P_cross(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, (_g(p, "x") + 4.0), 50.0, 3.0, 26.0, "#2a2016")
	R(g, _g(p, "x"), 56.0, 11.0, 3.0, "#2a2016")

func P_press(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var y
	y = (80.0 + (absf(sin((t * _n(_or(_g(p, "spd"), 0.0))))) * 40.0))
	R(g, _g(p, "x"), 40.0, 4.0, 104.0, "#2a2a2a")
	R(g, (_g(p, "x") + 36.0), 40.0, 4.0, 104.0, "#2a2a2a")
	R(g, _g(p, "x"), 36.0, 40.0, 6.0, "#3a3a3a")
	R(g, (_g(p, "x") + 4.0), y, 32.0, 8.0, "#4a4a4a")
	R(g, (_g(p, "x") + 18.0), 42.0, 4.0, (y - 42.0), "#5a5a5a")
	R(g, (_g(p, "x") + 4.0), 140.0, 32.0, 4.0, "#3a3a3a")

func P_clock(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 100.0, 14.0, 44.0, "#2a1a10")
	E(g, (_g(p, "x") + 7.0), 108.0, 5.0, 5.0, "#c8c0a0")
	R(g, (_g(p, "x") + 6.0), 104.0, 1.0, 4.0, "#111")
	R(g, ((_g(p, "x") + 6.0) + (sin((t * 3.0)) * 3.0)), 124.0, 2.0, 10.0, "#8a7030")

func P_dollhouse(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, _g(p, "x"), 122.0, 22.0, 16.0, "#5a3a2a")
	g.fillStyle = "#4a2a20"
	g.beginPath()
	g.moveTo((_g(p, "x") - 2.0), 123.0)
	g.lineTo((_g(p, "x") + 11.0), 114.0)
	g.lineTo((_g(p, "x") + 24.0), 123.0)
	g.fill()
	R(g, (_g(p, "x") + 3.0), 126.0, 5.0, 5.0, "#1a1410")
	R(g, (_g(p, "x") + 13.0), 126.0, 5.0, 5.0, "#3a3010")
	R(g, _g(p, "x"), 138.0, 22.0, 6.0, "#2a1e14")

func P_lightrect(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	pass

func L_lightrect(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": _g(p, "x"), "y": _or(_g(p, "y"), 80.0), "r": _or(_g(p, "r"), 60.0), "a": _or(_g(p, "a"), 0.6), "c": _or(_g(p, "c"), "warm")}

func propShadow(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var w; var cx
	w = _at(SHW, _g(p, "k"))
	if _eq(_g(p, "k"), "crate"):
		w = (_n(_or(_g(p, "s"), 16.0)) + 2.0)
	if ((_eq(_g(p, "k"), "table") or _eq(_g(p, "k"), "tapeshelf")) or _eq(_g(p, "k"), "tank")):
		w = (_n(_or(_g(p, "w"), 30.0)) + 2.0)
	if not w:
		return
	cx = ((_g(p, "x") + (w / 2.0)) - 1.0)
	g.fillStyle = "rgba(0,0,0,0.38)"
	g.beginPath()
	g.ellipse(cx, 145.0, ((w / 2.0) + 2.0), 2.5, 0.0, 0.0, 6.2832)
	g.fill()
	g.fillStyle = "rgba(0,0,0,0.2)"
	g.beginPath()
	g.ellipse(cx, 146.0, ((w / 2.0) + 7.0), 4.0, 0.0, 0.0, 6.2832)
	g.fill()

func facade(g = null, o = null, style = null, t = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var cx; var w; var x0; var top; var wy; var r; var wx; var lit; var gx; var lx
	cx = (_g(o, "x") + 11.0)
	w = _or(_g(o, "fw"), 96.0)
	x0 = roundf((cx - (w / 2.0)))
	top = _or(_g(o, "ftop"), (60.0 if _eq(style, "tent") else (62.0 if _eq(style, "wood") else 26.0)))
	if _eq(style, "brick"):
		R(g, x0, top, w, (WALLB - top), "#2a1915")
		for y in range(int((top + 2.0)), int(ceilf(WALLB)), 5):
			R(g, x0, y, w, 1.0, "#1e120f")
			for i in range(int((x0 + (fmod((y / 5.0), 2.0) * 5.0))), int(ceilf(_add(x0, w))), 10):
				R(g, i, (y - 4.0), 1.0, 4.0, "#1e120f")
		R(g, (x0 - 3.0), (top - 5.0), (w + 6.0), 6.0, "#160e0b")
		R(g, (x0 - 3.0), (top - 5.0), (w + 6.0), 1.0, "#3a2a22")
		R(g, (x0 - 2.0), (top + 30.0), (w + 4.0), 2.0, "#1a100d")
		var _arr4 = [(top + 8.0), (top + 38.0)]
		for r_k in range(_arr4.size()):
			r = r_k
			wy = _arr4[r_k]
			for k in range(0, 4):
				wx = ((x0 + 8.0) + (k * ((w - 24.0) / 3.0)))
				if ((r == 1.0) and (absf(((wx + 6.0) - cx)) < 16.0)):
					continue
				lit = (hash_((((_g(o, "x") * 3.0) + k) + (r * 7.0))) > 0.55)
				R(g, (wx - 1.0), (wy - 1.0), 14.0, 20.0, "#120b09")
				R(g, wx, wy, 12.0, 18.0, ("#6a5424" if lit else "#0b0f18"))
				if lit:
					R(g, wx, wy, 12.0, 6.0, "#7a6430")
				R(g, (wx + 5.0), wy, 2.0, 18.0, "#120b09")
				R(g, wx, (wy + 8.0), 12.0, 2.0, "#120b09")
				R(g, (wx - 2.0), (wy + 18.0), 16.0, 2.0, "#3a2a22")
		g.fillStyle = "#1a0d0d"
		g.beginPath()
		g.moveTo((cx - 17.0), 86.0)
		g.lineTo((cx + 17.0), 86.0)
		g.lineTo((cx + 20.0), 92.0)
		g.lineTo((cx - 20.0), 92.0)
		g.fill()
		for i in range(0, 8):
			R(g, ((cx - 18.0) + (i * 5.0)), 88.0, 2.0, 4.0, ("#1e4a4a" if _g(o, "sign") else "#4a1616"))
		R(g, (cx - 16.0), 72.0, 32.0, 9.0, "#0c0c0c")
		R(g, (cx - 15.0), 73.0, 30.0, 7.0, _or(_g(o, "sign"), "#7a2020"))
		if (sin(((t * 7.0) + _g(o, "x"))) > -0.85):
			R(g, (cx - 12.0), 75.0, 24.0, 3.0, shade(_or(_g(o, "sign"), "#7a2020"), 0.5))
		R(g, (cx - 16.0), WALLB, 32.0, 2.0, "#2a2626")
		R(g, (cx - 14.0), (WALLB + 2.0), 28.0, 2.0, "#222")
	elif _eq(style, "concrete"):
		R(g, x0, top, w, (WALLB - top), "#2a2c2c")
		for i in range(int(x0), int(ceilf(_add(x0, w))), 24):
			R(g, i, top, 1.0, (WALLB - top), "#1c1e1e")
		R(g, x0, (top + 46.0), w, 1.0, "#1c1e1e")
		R(g, (x0 - 2.0), (top - 3.0), (w + 4.0), 4.0, "#1a1c1c")
		for i in range(0, int(ceilf(floorf((w / 24.0))))):
			gx = ((x0 + 6.0) + (i * 24.0))
			if (absf(((gx + 6.0) - cx)) < 18.0):
				continue
			R(g, gx, (top + 10.0), 12.0, 8.0, ("#4a5040" if (hash_(gx) > 0.6) else "#0c1012"))
			for b in range(0, 3):
				R(g, ((gx + 3.0) + (b * 3.0)), (top + 10.0), 1.0, 8.0, "#1a1c1c")
		R(g, (x0 + 4.0), (top + 4.0), 3.0, ((WALLB - top) - 4.0), "#202222")
		R(g, (x0 + 3.0), (top + 60.0), 5.0, 2.0, "#303434")
		R(g, (cx - 18.0), 70.0, 36.0, 7.0, "#1a1c1c")
		R(g, (cx - 17.0), 71.0, 34.0, 5.0, "#c8c0a0")
		for i in range(0, 5):
			R(g, ((cx - 14.0) + (i * 6.0)), 72.0, 4.0, 3.0, "#2a2a2a")
		R(g, (cx - 3.0), 82.0, 6.0, 3.0, "#333")
		for i in range(0, int(ceilf(w)), 8):
			R(g, (x0 + i), (WALLB - 6.0), 6.0, 1.0, "rgba(0,0,0,0.3)")
	elif _eq(style, "tent"):
		for i in range(0, int(ceilf(w)), 8):
			R(g, (x0 + i), (top + 12.0), 8.0, ((WALLB - top) - 12.0), ("#c8b898" if fmod((i / 8.0), 2.0) else "#6a1a22"))
		g.fillStyle = "#4a1218"
		g.beginPath()
		g.moveTo((x0 - 4.0), (top + 14.0))
		g.lineTo(cx, (top - 14.0))
		g.lineTo((_add(x0, w) + 4.0), (top + 14.0))
		g.fill()
		for i in range(0, 9):
			lx = ((x0 - 2.0) + ((i * (w + 4.0)) / 8.0))
			R(g, lx, (top + 13.0), 2.0, 2.0, ("#ffd070" if (sin(((t * 4.0) + i)) > 0.0) else "#5a4020"))
		R(g, (cx - 1.0), (top - 22.0), 2.0, 10.0, "#2a2a2a")
		g.fillStyle = "#8a1a1a"
		g.beginPath()
		g.moveTo((cx + 1.0), (top - 22.0))
		g.lineTo(((cx + 9.0) + (sin((t * 3.0)) * 2.0)), (top - 19.0))
		g.lineTo((cx + 1.0), (top - 16.0))
		g.fill()
		g.fillStyle = "rgba(0,0,0,0.35)"
		g.fillRect(x0, (top + 12.0), w, 4.0)
	else:
		R(g, x0, top, w, (WALLB - top), "#2a1e16")
		for y in range(int((top + 3.0)), int(ceilf(WALLB)), 5):
			R(g, x0, y, w, 1.0, "#1a120c")
			R(g, x0, (y + 1.0), w, 1.0, "#33251b")
		g.fillStyle = "#17110d"
		g.beginPath()
		g.moveTo((x0 - 8.0), (top + 2.0))
		g.lineTo(cx, (top - 26.0))
		g.lineTo((_add(x0, w) + 8.0), (top + 2.0))
		g.fill()
		R(g, (x0 - 8.0), top, (w + 16.0), 3.0, "#120d0a")
		if (w > 70.0):
			var _arr5 = [(x0 + 10.0), (_add(x0, w) - 24.0)]
			for _i5_k in range(_arr5.size()):
				wx = _arr5[_i5_k]
				lit = (hash_(_add(wx, _g(o, "x"))) > 0.4)
				R(g, (wx - 1.0), 99.0, 16.0, 16.0, "#120d0a")
				R(g, wx, 100.0, 14.0, 14.0, ("#6a4e20" if lit else "#0a0c10"))
				R(g, (wx + 6.0), 100.0, 2.0, 14.0, "#120d0a")
				R(g, wx, 106.0, 14.0, 2.0, "#120d0a")
		R(g, (cx - 18.0), 88.0, 36.0, 3.0, "#1a120c")
		R(g, (cx - 18.0), 91.0, 2.0, 49.0, "#1a120c")
		R(g, (cx + 16.0), 91.0, 2.0, 49.0, "#1a120c")
		R(g, (cx - 20.0), WALLB, 40.0, 3.0, "#22180f")
	R(g, (cx - 1.0), 80.0, 3.0, 4.0, "#222")
	R(g, (cx - 2.0), 84.0, 5.0, 3.0, "#ffe6a0")

func facadeLight(o = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return {"x": (_g(o, "x") + 11.0), "y": 86.0, "r": 44.0, "a": 0.85, "c": "warm", "shaft": "down", "flick": _eq(_g(o, "lock"), "never")}

func L_moonglow(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c
	c = _or(cam, 0.0)
	return {"x": ((c + 236.0) - (c * 0.03)), "y": 30.0, "r": 130.0, "a": 0.7, "c": "cool", "nohalo": true}

func P_moonglow(_a0 = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	pass

func P_lantern(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var y
	y = _or(_g(p, "y"), 128.0)
	R(g, _g(p, "x"), (y - 6.0), 1.0, 6.0, "#1a1410")
	R(g, (_g(p, "x") - 3.0), y, 7.0, 9.0, "#2a2016")
	R(g, (_g(p, "x") - 2.0), (y + 1.0), 5.0, 7.0, ("#2a2418" if _g(p, "off") else "#ffcf7a"))
	R(g, (_g(p, "x") - 3.0), (y + 4.0), 7.0, 1.0, "#2a2016")
	R(g, (_g(p, "x") - 2.0), (y - 1.0), 5.0, 1.0, "#3a2c1c")

func L_lantern(p = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	return (null if _g(p, "off") else {"x": _g(p, "x"), "y": (_n(_or(_g(p, "y"), 128.0)) + 4.0), "r": 46.0, "a": 0.85, "c": "warm", "flick": true})

func P_bench(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	x = _g(p, "x")
	R(g, x, 136.0, 34.0, 3.0, "#2a1e14")
	R(g, x, 136.0, 34.0, 1.0, "#3e2e20")
	R(g, x, 128.0, 34.0, 2.0, "#241a12")
	R(g, x, 124.0, 34.0, 2.0, "#241a12")
	R(g, (x + 3.0), 124.0, 2.0, 26.0, "#1a120c")
	R(g, (x + 29.0), 124.0, 2.0, 26.0, "#1a120c")
	R(g, (x + 3.0), 139.0, 2.0, 11.0, "#1a120c")
	R(g, (x + 29.0), 139.0, 2.0, 11.0, "#1a120c")

func P_signpost(g = null, p = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	x = _g(p, "x")
	R(g, (x + 9.0), 110.0, 2.0, 40.0, "#1e160e")
	R(g, x, 104.0, 22.0, 12.0, "#3a2c1c")
	R(g, (x + 1.0), 105.0, 20.0, 1.0, "#4e3c28")
	R(g, (x + 3.0), 108.0, 16.0, 1.0, "#1a120a")
	R(g, (x + 3.0), 111.0, 12.0, 1.0, "#1a120a")

func drawProp(g = null, p = null, t = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var f
	f = _at(P, _g(p, "k"))
	if f:
		f.call(g, p, t)

func propLight(p = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var f
	f = _at(L, _g(p, "k"))
	return (f.call(p, t) if f else null)

func S_black(g = null, _a1 = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#000")

func S_static(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#222")
	staticNoise(g, 1.0)

func S_rain_city(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	sky(g, "#04050a", "#161828", 0.0, H)
	moon(g, 260.0, 18.0, 7.0)
	city(g, (t * 3.0), 120.0, "#0c0d14", 1.0, true, t)
	city(g, (t * 8.0), 150.0, "#07070b", 7.0, true, t)
	R(g, 0.0, 150.0, W, 30.0, "#0a0a0d")
	for i in range(0, 20):
		R(g, fmod(((i * 37.0) - (t * 30.0)), 340.0), (160.0 + (fmod(i, 3.0) * 5.0)), 14.0, 1.0, "#2a2a20")
	if (lightning > 0.0):
		g.fillStyle = "rgba(200,210,255,0.25)"
		g.fillRect(0.0, 0.0, W, H)
	rain(g, t, 160.0, 0.3)

func S_apartment_tv(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var fl; var tx; var ty; var gr; var cx; var hx; var hy; var vg
	fl = (((0.78 + (sin((t * 23.0)) * 0.07)) + (sin((t * 7.3)) * 0.08)) + ((hash_(floorf((t * 12.0))) - 0.5) * 0.16))
	R(g, 0.0, 0.0, W, H, "#09070b")
	R(g, 0.0, 118.0, W, 62.0, "#0e0a08")
	R(g, 0.0, 118.0, W, 1.0, "#16100c")
	for x in range(8, int(ceilf(W)), 16):
		R(g, x, 0.0, 1.0, 118.0, "#0c0a0e")
	for x in range(0, int(ceilf(W)), 22):
		R(g, x, (126.0 + fmod(x, 3.0)), 20.0, 1.0, "#120d0a")
	R(g, 20.0, 20.0, 54.0, 63.0, "#18141a")
	R(g, 22.0, 22.0, 50.0, 58.0, "#0d0f16")
	for y in range(24, 80, 4):
		R(g, 22.0, y, 50.0, 2.0, "#161922")
	R(g, 22.0, 50.0, 50.0, 1.0, "rgba(230,190,120,0.18)")
	tx = 170.0
	ty = 44.0
	R(g, (tx - 16.0), 108.0, 124.0, 30.0, "#1a120c")
	R(g, (tx - 16.0), 108.0, 124.0, 2.0, "#2a1e14")
	R(g, (tx - 10.0), 116.0, 52.0, 18.0, "#140e09")
	R(g, (tx + 50.0), 116.0, 52.0, 18.0, "#140e09")
	R(g, (tx + 14.0), 124.0, 6.0, 2.0, "#3a2a1a")
	R(g, (tx + 74.0), 124.0, 6.0, 2.0, "#3a2a1a")
	g.strokeStyle = "#2c2c2c"
	g.line_width = 1.0
	g.beginPath()
	g.moveTo((tx + 46.0), ty)
	g.lineTo((tx + 28.0), (ty - 26.0))
	g.moveTo((tx + 46.0), ty)
	g.lineTo((tx + 68.0), (ty - 22.0))
	g.stroke()
	E(g, (tx + 46.0), (ty - 1.0), 6.0, 3.0, "#1a1918")
	R(g, tx, ty, 92.0, 64.0, "#1c1b1a")
	R(g, tx, ty, 92.0, 2.0, "#2c2a28")
	R(g, tx, (ty + 62.0), 92.0, 2.0, "#121110")
	R(g, (tx + 5.0), (ty + 5.0), 66.0, 54.0, "#0c0c0c")
	R(g, (tx + 7.0), (ty + 7.0), 62.0, 50.0, "#4a4a4c")
	staticNoise(g, 0.95, (tx + 7.0), (ty + 7.0), 62.0, 50.0)
	R(g, (tx + 76.0), (ty + 10.0), 9.0, 9.0, "#2e241a")
	R(g, (tx + 78.0), (ty + 12.0), 5.0, 5.0, "#3e3024")
	R(g, (tx + 76.0), (ty + 26.0), 9.0, 9.0, "#2e241a")
	R(g, (tx + 78.0), (ty + 28.0), 5.0, 5.0, "#3e3024")
	for k in range(0, 4):
		R(g, (tx + 76.0), ((ty + 42.0) + (k * 3.0)), 9.0, 1.0, "#2a2a2a")
	R(g, (tx - 8.0), 99.0, 24.0, 9.0, "#0c0a0a")
	R(g, (tx - 8.0), 99.0, 24.0, 1.0, "#1c1816")
	g.fillStyle = ("#c01818" if fmod(floorf((t * 1.2)), 2.0) else "#8a1010")
	g.set_font("6px monospace")
	g.fillText("3:12", (tx - 6.0), 106.0)
	gr = g.createRadialGradient((tx + 38.0), (ty + 32.0), 4.0, (tx + 38.0), (ty + 60.0), 200.0)
	gr.addColorStop(0.0, ("rgba(150,165,190," + _s((0.34 * fl)) + ")"))
	gr.addColorStop(0.35, ("rgba(90,100,130," + _s((0.13 * fl)) + ")"))
	gr.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = gr
	g.fillRect(0.0, 0.0, W, H)
	Q(g, ("rgba(150,165,190," + _s((0.07 * fl)) + ")"), [(tx + 6.0), 138.0, (tx + 72.0), 138.0, (tx + 140.0), H, (tx - 80.0), H])
	cx = 92.0
	R(g, (cx - 60.0), 114.0, 20.0, 66.0, "#1c1111")
	R(g, (cx + 40.0), 114.0, 20.0, 66.0, "#1c1111")
	E(g, (cx - 50.0), 114.0, 11.0, 5.0, "#271717")
	E(g, (cx + 50.0), 114.0, 11.0, 5.0, "#271717")
	R(g, (cx + 58.0), 114.0, 2.0, 66.0, ("rgba(150,165,190," + _s((0.18 * fl)) + ")"))
	R(g, (cx + 47.0), 102.0, 7.0, 10.0, "rgba(190,180,160,0.30)")
	R(g, (cx + 47.0), 107.0, 7.0, 5.0, "rgba(150,90,30,0.55)")
	R(g, (cx + 53.0), 102.0, 1.0, 10.0, ("rgba(210,220,240," + _s((0.5 * fl)) + ")"))
	hx = ((cx + 3.0) + (sin((t * 0.6)) * 0.5))
	hy = (70.0 + (sin((t * 1.1)) * 0.4))
	E(g, hx, (hy + 34.0), 30.0, 13.0, "#3a3029")
	E(g, hx, (hy + 31.0), 27.0, 9.0, "#463a31")
	R(g, (hx - 7.0), (hy + 12.0), 14.0, 16.0, "#8e6e5c")
	R(g, (hx + 4.0), (hy + 12.0), 3.0, 16.0, "#a6826c")
	E(g, (hx - 14.0), (hy + 2.0), 3.0, 5.0, "#8e6e5c")
	E(g, (hx + 14.0), (hy + 2.0), 3.0, 5.0, "#b48c74")
	E(g, hx, (hy - 1.0), 14.0, 16.0, "#1b1410")
	E(g, (hx - 1.0), (hy - 4.0), 12.0, 12.0, "#211812")
	for k in range(0, 7):
		R(g, ((hx - 10.0) + (k * 3.0)), ((hy + 8.0) + fmod(k, 2.0)), 1.0, 5.0, "#140f0c")
	g.strokeStyle = ("rgba(175,190,215," + _s((0.55 * fl)) + ")")
	g.line_width = 1.0
	g.beginPath()
	g.ellipse(hx, (hy - 1.0), 14.0, 16.0, 0.0, -1.3, 0.7)
	g.stroke()
	g.beginPath()
	g.ellipse(hx, (hy + 31.0), 27.0, 9.0, 0.0, -1.2, -0.1)
	g.stroke()
	g.fillStyle = "#170e0e"
	g.beginPath()
	g.moveTo((cx - 46.0), H)
	g.lineTo((cx - 46.0), 112.0)
	g.quadraticCurveTo(cx, 92.0, (cx + 46.0), 112.0)
	g.lineTo((cx + 46.0), H)
	g.fill()
	for k in range(0, 5):
		R(g, ((cx - 36.0) + (k * 18.0)), 118.0, 1.0, 62.0, "#120a0a")
	g.strokeStyle = ("rgba(150,165,190," + _s((0.32 * fl)) + ")")
	g.beginPath()
	g.moveTo((cx - 40.0), 110.0)
	g.quadraticCurveTo(cx, 93.0, (cx + 45.0), 111.0)
	g.stroke()
	vg = g.createRadialGradient(170.0, 90.0, 60.0, 160.0, 90.0, 230.0)
	vg.addColorStop(0.0, "rgba(0,0,0,0)")
	vg.addColorStop(1.0, "rgba(0,0,0,0.75)")
	g.fillStyle = vg
	g.fillRect(0.0, 0.0, W, H)

func S_car_night(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var hz; var vx; var z; var z2; var flash; var zl; var zq; var sd; var px; var top; var pw; var hl; var rx; var ry; var age; var ph; var sw; var wa; var dg; var bob; var hx; var hy; var sg; var vg
	hz = 66.0
	vx = 160.0
	sky(g, "#05060a", "#17141b", 0.0, hz)
	city(g, (t * 3.0), (hz + 28.0), "#08090e", 11.0, false, t)
	city(g, (t * 6.0), (hz + 44.0), "#0c0d13", 4.0, true, t)
	R(g, 0.0, hz, W, 40.0, "#09090b")
	Q(g, "#121215", [(vx - 5.0), hz, (vx + 5.0), hz, (W + 80.0), 104.0, -80.0, 104.0])
	for k in range(0, 7):
		z = fmod(((k / 7.0) + (t * 0.9)), 1.0)
		z2 = (z * z)
		R(g, (vx - (z2 * 90.0)), (hz + (z2 * 38.0)), (1.0 + (z2 * 4.0)), (1.0 + (z2 * 3.0)), ("rgba(200,190,150," + _s(0.25) + _s((z * 0.5)) + ")"))
	flash = 0.0
	for k in range(0, 4):
		zl = fmod(((k / 4.0) + (t * 0.45)), 1.0)
		zq = (zl * zl)
		sd = (1.0 if fmod(k, 2.0) else -1.0)
		px = (vx + (sd * (12.0 + (zq * 320.0))))
		top = ((hz - 3.0) - (zq * 100.0))
		pw = max(1.0, (zq * 5.0))
		R(g, px, top, pw, ((hz + (zq * 38.0)) - top), "#15151b")
		R(g, (px - ((sd * zq) * 18.0)), top, ((zq * 18.0) + pw), max(1.0, (zq * 3.0)), "#15151b")
		E(g, (px - ((sd * zq) * 18.0)), (top + 2.0), (2.0 + (zq * 12.0)), (1.0 + (zq * 5.0)), ("rgba(255,205,130," + _s(0.35) + _s((zl * 0.55)) + ")"))
		if (zl > 0.8):
			flash = max(flash, ((zl - 0.8) / 0.2))
	hl = g.createRadialGradient(vx, 100.0, 4.0, vx, 96.0, 110.0)
	hl.addColorStop(0.0, "rgba(255,230,180,0.18)")
	hl.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = hl
	g.fillRect(0.0, hz, W, 40.0)
	g.fillStyle = "#0e0e12"
	g.beginPath()
	g.moveTo(20.0, 104.0)
	g.quadraticCurveTo(160.0, 82.0, 300.0, 104.0)
	g.fill()
	g.strokeStyle = ("rgba(255,210,150," + _s(0.16) + _s((flash * 0.4)) + ")")
	g.line_width = 1.0
	g.beginPath()
	g.moveTo(40.0, 100.0)
	g.quadraticCurveTo(160.0, 82.0, 280.0, 100.0)
	g.stroke()
	R(g, 159.0, 88.0, 2.0, 4.0, "#8a8a90")
	R(g, 158.0, 91.0, 4.0, 1.0, "#5a5a60")
	for i in range(0, 80):
		rx = (hash_((i * 3.0)) * W)
		ry = (18.0 + (hash_((i * 7.0)) * 84.0))
		age = fmod(((t * 0.7) + hash_((i * 5.0))), 1.0)
		g.fillStyle = ("rgba(190,190,200," + _s(0.1) + _s((age * 0.22)) + ")")
		g.fillRect(roundf(rx), roundf(ry), 1.0, roundf((1.0 + (age * 5.0))))
	ph = (fmod(t, 2.0) / 2.0)
	sw = ((ph * 2.0) if (ph < 0.5) else (2.0 - (ph * 2.0)))
	wa = ((PI * 1.03) + ((sw * PI) * 0.55))
	g.strokeStyle = "#050505"
	g.line_width = 2.0
	g.beginPath()
	g.moveTo(112.0, 101.0)
	g.lineTo((112.0 + (cos(wa) * 62.0)), (101.0 + (sin(wa) * 56.0)))
	g.moveTo(206.0, 101.0)
	g.lineTo((206.0 + (cos(wa) * 62.0)), (101.0 + (sin(wa) * 56.0)))
	g.stroke()
	R(g, 0.0, 0.0, W, 18.0, "#0b0a0a")
	R(g, 0.0, 17.0, W, 2.0, "#141211")
	Q(g, "#070707", [0.0, 0.0, 62.0, 0.0, 62.0, 18.0, 24.0, 108.0, 0.0, 108.0])
	Q(g, "#070707", [W, 0.0, (W - 62.0), 0.0, (W - 62.0), 18.0, (W - 24.0), 108.0, W, 108.0])
	R(g, 0.0, 40.0, 14.0, 60.0, "#0b0c12")
	R(g, (W - 14.0), 40.0, 14.0, 60.0, "#0b0c12")
	Q(g, "#15120f", [64.0, 18.0, 132.0, 18.0, 128.0, 30.0, 70.0, 30.0])
	Q(g, "#15120f", [(W - 64.0), 18.0, (W - 132.0), 18.0, (W - 128.0), 30.0, (W - 70.0), 30.0])
	R(g, 158.0, 18.0, 4.0, 5.0, "#0b0b0b")
	R(g, 134.0, 22.0, 52.0, 13.0, "#0b0b0b")
	R(g, 136.0, 24.0, 48.0, 9.0, "#1a1816")
	R(g, 140.0, 26.0, 40.0, 5.0, "#6a5040")
	R(g, 148.0, 27.0, 5.0, 2.0, "#d8d0c0")
	R(g, 166.0, 27.0, 5.0, 2.0, "#d8d0c0")
	R(g, 150.0, 27.0, 2.0, 2.0, "#140e0a")
	R(g, 168.0, 27.0, 2.0, 2.0, "#140e0a")
	R(g, 140.0, 26.0, 40.0, 1.0, "#2a2018")
	dg = g.createLinearGradient(0.0, 100.0, 0.0, 140.0)
	dg.addColorStop(0.0, "#1c1915")
	dg.addColorStop(0.15, "#110f0d")
	dg.addColorStop(1.0, "#070605")
	g.fillStyle = dg
	g.beginPath()
	g.moveTo(0.0, 106.0)
	g.lineTo(60.0, 102.0)
	g.quadraticCurveTo(104.0, 94.0, 148.0, 102.0)
	g.lineTo(W, 104.0)
	g.lineTo(W, 150.0)
	g.lineTo(0.0, 150.0)
	g.fill()
	g.strokeStyle = ("rgba(255,190,110," + _s(0.14) + _s((flash * 0.25)) + ")")
	g.line_width = 1.0
	g.beginPath()
	g.moveTo(148.0, 102.0)
	g.lineTo((W - 20.0), 104.0)
	g.stroke()
	R(g, 196.0, 112.0, 44.0, 6.0, "#0a0908")
	R(g, 200.0, 113.0, 14.0, 3.0, "rgba(255,170,80,0.5)")
	R(g, 222.0, 113.0, 3.0, 3.0, "rgba(255,170,80,0.5)")
	R(g, 250.0, 104.0, 30.0, 3.0, "#2a2418")
	R(g, 252.0, 103.0, 24.0, 1.0, "#3a3222")
	g.strokeStyle = "#181512"
	g.line_width = 5.0
	g.beginPath()
	g.ellipse(104.0, 115.0, 48.0, 12.0, 0.0, 0.0, 6.2832)
	g.stroke()
	g.strokeStyle = ("rgba(255,190,120," + _s(0.22) + _s((flash * 0.3)) + ")")
	g.line_width = 1.0
	g.beginPath()
	g.ellipse(104.0, 113.0, 48.0, 12.0, 0.0, (PI * 0.85), (PI * 2.15))
	g.stroke()
	R(g, 152.0, 108.0, 10.0, 2.0, "#18160f")
	E(g, 163.0, 109.0, 2.0, 2.0, "#2a2620")
	bob = ((sin((t * 9.0)) * 0.4) + (sin((t * 2.3)) * 0.5))
	hx = 104.0
	hy = (92.0 + bob)
	Q(g, "#3e3326", [(hx - 34.0), (hy + 36.0), (hx - 44.0), (hy + 27.0), (hx - 42.0), (hy + 21.0), (hx - 32.0), (hy + 26.0)])
	Q(g, "#3e3326", [(hx + 34.0), (hy + 36.0), (hx + 44.0), (hy + 27.0), (hx + 42.0), (hy + 21.0), (hx + 32.0), (hy + 26.0)])
	E(g, (hx - 47.0), (hy + 23.0), 4.0, 4.0, "#a07e6a")
	E(g, (hx + 47.0), (hy + 23.0), 4.0, 4.0, "#b48c74")
	g.strokeStyle = "#141210"
	g.line_width = 3.0
	g.beginPath()
	g.moveTo((hx - 48.0), (hy + 19.0))
	g.lineTo((hx - 48.0), (hy + 27.0))
	g.moveTo((hx + 48.0), (hy + 19.0))
	g.lineTo((hx + 48.0), (hy + 27.0))
	g.stroke()
	R(g, (hx - 50.0), (hy + 21.0), 4.0, 2.0, "#8e6e5c")
	R(g, (hx + 46.0), (hy + 21.0), 4.0, 2.0, "#c49c84")
	Q(g, "#3e3326", [(hx - 40.0), 150.0, (hx - 38.0), (hy + 28.0), (hx - 26.0), (hy + 20.0), (hx + 26.0), (hy + 20.0), (hx + 38.0), (hy + 28.0), (hx + 40.0), 150.0])
	Q(g, "#4a3d2e", [(hx - 30.0), 150.0, (hx - 30.0), (hy + 30.0), (hx - 22.0), (hy + 23.0), (hx + 22.0), (hy + 23.0), (hx + 30.0), (hy + 30.0), (hx + 30.0), 150.0])
	R(g, (hx - 7.0), (hy + 9.0), 14.0, 13.0, "#8e6e5c")
	R(g, (hx + 4.0), (hy + 9.0), 3.0, 13.0, "#a6826c")
	Q(g, "#382e22", [(hx - 16.0), (hy + 20.0), (hx - 5.0), (hy + 14.0), (hx - 6.0), (hy + 30.0), (hx - 22.0), (hy + 32.0)])
	Q(g, "#382e22", [(hx + 16.0), (hy + 20.0), (hx + 5.0), (hy + 14.0), (hx + 6.0), (hy + 30.0), (hx + 22.0), (hy + 32.0)])
	E(g, hx, (hy + 2.0), 13.0, 13.0, "#1b1410")
	E(g, (hx - 13.0), (hy + 4.0), 2.0, 4.0, "#8e6e5c")
	E(g, (hx + 13.0), (hy + 4.0), 2.0, 4.0, "#b48c74")
	for k in range(0, 7):
		R(g, ((hx - 10.0) + (k * 3.0)), ((hy + 10.0) + fmod(k, 2.0)), 1.0, 4.0, "#140f0c")
	E(g, hx, (hy - 7.0), 14.0, 9.0, "#262019")
	R(g, (hx - 14.0), (hy - 6.0), 28.0, 3.0, "#120e0a")
	E(g, hx, (hy - 3.0), 26.0, 5.0, "#1e1914")
	E(g, hx, (hy - 4.0), 24.0, 3.0, "#2a231b")
	R(g, (hx - 3.0), (hy - 16.0), 6.0, 2.0, "#1e1914")
	g.strokeStyle = ("rgba(255,200,140," + _s(0.22) + _s((flash * 0.5)) + ")")
	g.line_width = 1.0
	g.beginPath()
	g.ellipse(hx, (hy + 2.0), 13.0, 13.0, 0.0, -0.6, 1.0)
	g.stroke()
	g.beginPath()
	g.ellipse(hx, (hy - 3.0), 26.0, 5.0, 0.0, -0.5, 0.5)
	g.stroke()
	sg = g.createLinearGradient(0.0, 134.0, 0.0, H)
	sg.addColorStop(0.0, "#3a1e18")
	sg.addColorStop(0.12, "#2a1410")
	sg.addColorStop(1.0, "#100605")
	g.fillStyle = sg
	g.beginPath()
	g.moveTo(-4.0, H)
	g.lineTo(-4.0, 142.0)
	g.quadraticCurveTo(2.0, 132.0, 20.0, 132.0)
	g.lineTo((W - 20.0), 132.0)
	g.quadraticCurveTo((W - 2.0), 132.0, (W + 4.0), 142.0)
	g.lineTo((W + 4.0), H)
	g.fill()
	for k in range(0, 15):
		R(g, (14.0 + (k * 21.0)), 138.0, 1.0, 42.0, "#1a0b08")
	R(g, 20.0, 136.0, (W - 40.0), 1.0, "#1e0c09")
	g.strokeStyle = ("rgba(255,200,140," + _s(0.12) + _s((flash * 0.35)) + ")")
	g.beginPath()
	g.moveTo(4.0, 136.0)
	g.quadraticCurveTo(8.0, 133.0, 22.0, 133.0)
	g.lineTo((W - 22.0), 133.0)
	g.stroke()
	vg = g.createRadialGradient(160.0, 80.0, 70.0, 160.0, 90.0, 220.0)
	vg.addColorStop(0.0, "rgba(0,0,0,0)")
	vg.addColorStop(1.0, "rgba(0,0,0,0.6)")
	g.fillStyle = vg
	g.fillRect(0.0, 0.0, W, H)
	if (flash > 0.0):
		g.fillStyle = ("rgba(255,190,110," + _s((flash * 0.09)) + ")")
		g.fillRect(0.0, 0.0, W, H)

func S_bathhouse(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#0f1818")
	for x in range(0, int(ceilf(W)), 12):
		R(g, x, 0.0, 1.0, 120.0, "#1a2828")
	R(g, 0.0, 120.0, W, 60.0, "#0c1e22")
	for i in range(0, 30):
		R(g, ((hash_(i) * W) + (sin((t + i)) * 6.0)), (125.0 + (hash_((i + 1.0)) * 50.0)), 8.0, 1.0, "#1c3a40")
	if (randf() < 0.2):
		g.fillStyle = "rgba(200,230,255,0.15)"
		g.fillRect(0.0, 0.0, W, H)
	P_body(g, {"x": 150.0}, t)

func S_precinct(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var d; var hi; var lit; var lx; var lg
	sky(g, "#06060a", "#16151a", 0.0, H)
	city(g, 0.0, 120.0, "#0a0a0c", 30.0, true, t)
	c = "#262219"
	d = "#1a1712"
	hi = "#3a3428"
	R(g, 80.0, 34.0, 160.0, 106.0, c)
	for y in range(38, 140, 4):
		R(g, 80.0, y, 160.0, 1.0, d)
	R(g, 76.0, 30.0, 168.0, 5.0, hi)
	R(g, 78.0, 35.0, 164.0, 2.0, d)
	for k in range(0, 28):
		R(g, (80.0 + (k * 6.0)), 37.0, 3.0, 2.0, hi)
	R(g, 80.0, 34.0, 6.0, 106.0, hi)
	R(g, 234.0, 34.0, 6.0, 106.0, hi)
	R(g, 156.0, 34.0, 8.0, 106.0, hi)
	R(g, 120.0, 40.0, 80.0, 9.0, "#14120e")
	for k in range(0, 9):
		R(g, (125.0 + (k * 8.0)), 42.0, 5.0, 5.0, "#8a7a50")
	for y in range(56, 118, 20):
		for x in range(92, 232, 22):
			if ((x > 148.0) and (x < 166.0)):
				continue
			lit = (hash_((x + y)) > 0.5)
			R(g, (x - 1.0), (y - 1.0), 16.0, 14.0, d)
			R(g, x, y, 14.0, 12.0, ("#6a5a2a" if lit else "#121210"))
			R(g, (x + 7.0), y, 1.0, 12.0, d)
			R(g, x, (y + 5.0), 14.0, 1.0, d)
			if lit:
				R(g, x, (y + 6.0), 7.0, 6.0, "#5a4a22")
			R(g, (x - 2.0), (y + 12.0), 18.0, 2.0, hi)
	R(g, 144.0, 112.0, 32.0, 28.0, "#14120e")
	R(g, 140.0, 108.0, 40.0, 4.0, hi)
	R(g, 148.0, 116.0, 11.0, 24.0, "#3a3020")
	R(g, 161.0, 116.0, 11.0, 24.0, "#3a3020")
	R(g, 149.0, 117.0, 9.0, 10.0, "#6a5a2a")
	R(g, 162.0, 117.0, 9.0, 10.0, "#6a5a2a")
	for k in range(0, 3):
		R(g, (136.0 - (k * 3.0)), (140.0 + (k * 2.0)), (48.0 + (k * 6.0)), 2.0, (d if fmod(k, 2.0) else hi))
	for k in range(0, 2):
		lx = (138.0 + (k * 44.0))
		R(g, lx, 114.0, 1.0, 10.0, "#0a0a08")
		E(g, (lx + 0.5), 112.0, 3.0, 3.0, "#9ac0a0")
		lg = g.createRadialGradient(lx, 112.0, 0.0, lx, 112.0, 14.0)
		lg.addColorStop(0.0, "rgba(140,220,170,0.35)")
		lg.addColorStop(1.0, "rgba(0,0,0,0)")
		g.fillStyle = lg
		g.fillRect((lx - 14.0), 98.0, 28.0, 28.0)
	R(g, 236.0, 6.0, 1.0, 26.0, "#4a4438")
	g.fillStyle = "#2a3a5a"
	g.beginPath()
	g.moveTo(237.0, 7.0)
	g.quadraticCurveTo(244.0, (6.0 + (sin((t * 3.0)) * 2.0)), 250.0, 9.0)
	g.lineTo(250.0, 17.0)
	g.quadraticCurveTo(244.0, (14.0 + (sin(((t * 3.0) + 1.0)) * 2.0)), 237.0, 15.0)
	g.fill()
	R(g, 0.0, 140.0, W, 40.0, "#0e0e10")
	R(g, 0.0, 146.0, W, 1.0, "#1a1a1e")
	P_streetlamp(g, {"x": 50.0})
	P_car(g, {"x": 220.0, "c": "#1a2238"})
	rain(g, t, 80.0, 0.2)

func S_clinic(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var sw
	R(g, 0.0, 0.0, W, H, "#1e1b19")
	P_window(g, {"x": 220.0, "y": 30.0, "w": 50.0, "h": 60.0}, t)
	P_shelf(g, {"x": 30.0})
	P_chair(g, {"x": 160.0})
	R(g, 100.0, 126.0, 50.0, 10.0, "#4a2a2a")
	person(g, 170.0, 150.0, _assign({"dir": -1.0}, HALLOWAY), t)
	person(g, 120.0, 150.0, _assign({"dir": 1.0}, ELIAS, {"hat": false}), t)
	sw = (sin((t * 2.0)) * 10.0)
	g.strokeStyle = "#aaa"
	g.beginPath()
	g.moveTo(140.0, 50.0)
	g.lineTo((140.0 + sw), 80.0)
	g.stroke()
	E(g, (140.0 + sw), 82.0, 3.0, 3.0, "#c8a050")
	R(g, 0.0, 150.0, W, 30.0, "#151210")

func S_clocktower(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var d; var hi; var wx; var px; var gl
	sky(g, "#05050a", "#1a1a28", 0.0, H)
	city(g, 0.0, 160.0, "#08080c", 40.0, true, t)
	c = "#100e0c"
	d = "#0a0908"
	hi = "#1c1916"
	R(g, 128.0, 96.0, 64.0, 84.0, c)
	R(g, 124.0, 94.0, 72.0, 3.0, hi)
	R(g, 134.0, 30.0, 52.0, 66.0, c)
	R(g, 130.0, 28.0, 60.0, 3.0, hi)
	R(g, 130.0, 86.0, 60.0, 3.0, hi)
	for y in range(100, 180, 6):
		for x in range(int((128.0 + (fmod((y / 6.0), 2.0) * 4.0))), 192, 8):
			R(g, x, y, 1.0, 6.0, d)
	for k in range(0, 3):
		wx = (140.0 + (k * 16.0))
		R(g, wx, 112.0, 8.0, 18.0, "#060505")
		g.fillStyle = "#060505"
		g.beginPath()
		g.moveTo(wx, 112.0)
		g.lineTo((wx + 4.0), 106.0)
		g.lineTo((wx + 8.0), 112.0)
		g.fill()
		R(g, (wx + 4.0), 106.0, 1.0, 24.0, hi)
	R(g, 134.0, 30.0, 3.0, 66.0, d)
	R(g, 183.0, 30.0, 3.0, 66.0, d)
	g.fillStyle = c
	g.beginPath()
	g.moveTo(128.0, 28.0)
	g.lineTo(160.0, -14.0)
	g.lineTo(192.0, 28.0)
	g.fill()
	g.fillStyle = hi
	g.beginPath()
	g.moveTo(160.0, -14.0)
	g.lineTo(192.0, 28.0)
	g.lineTo(188.0, 28.0)
	g.lineTo(160.0, -8.0)
	g.fill()
	for k in range(0, 4):
		px = (128.0 + (k * 21.3))
		g.fillStyle = c
		g.beginPath()
		g.moveTo((px - 3.0), 28.0)
		g.lineTo(px, 14.0)
		g.lineTo((px + 3.0), 28.0)
		g.fill()
	P_clockface(g, {"x": 160.0, "y": 60.0, "r": 21.0}, t)
	gl = g.createRadialGradient(160.0, 60.0, 18.0, 160.0, 60.0, 46.0)
	gl.addColorStop(0.0, "rgba(230,220,180,0.12)")
	gl.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = gl
	g.fillRect(110.0, 10.0, 100.0, 100.0)
	if (lightning > 0.0):
		g.fillStyle = "rgba(220,220,255,0.3)"
		g.fillRect(0.0, 0.0, W, H)
	rain(g, t, 120.0, 0.25)

func S_radio_tower(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var rg; var bl; var bg
	sky(g, "#06050a", "#2a1824", 0.0, H)
	rg = g.createRadialGradient(160.0, 120.0, 10.0, 160.0, 120.0, 170.0)
	rg.addColorStop(0.0, "rgba(90,40,60,0.35)")
	rg.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = rg
	g.fillRect(0.0, 0.0, W, H)
	bl = (sin((t * 3.0)) > 0.0)
	if bl:
		bg = g.createRadialGradient(160.0, 10.0, 0.0, 160.0, 10.0, 24.0)
		bg.addColorStop(0.0, "rgba(255,40,40,0.5)")
		bg.addColorStop(1.0, "rgba(255,0,0,0)")
		g.fillStyle = bg
		g.fillRect(136.0, -14.0, 48.0, 48.0)
	R(g, 158.0, 10.0, 4.0, 150.0, "#080608")
	for y in range(20, 160, 14):
		g.strokeStyle = "#080608"
		g.beginPath()
		g.moveTo((150.0 - (y / 10.0)), y)
		g.lineTo((170.0 + (y / 10.0)), (y + 14.0))
		g.moveTo((170.0 + (y / 10.0)), y)
		g.lineTo((150.0 - (y / 10.0)), (y + 14.0))
		g.stroke()
	R(g, 158.0, 8.0, 4.0, 4.0, ("#f22" if (sin((t * 3.0)) > 0.0) else "#400"))
	R(g, 60.0, 130.0, 70.0, 30.0, "#18141a")
	R(g, 70.0, 140.0, 10.0, 8.0, "#5a4a20")
	R(g, 0.0, 160.0, W, 20.0, "#0c0a0c")

func S_freezer(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#2a343c")
	for x in range(0, int(ceilf(W)), 10):
		R(g, x, 0.0, 1.0, H, "#344048")
	for i in range(0, 5):
		P_hook(g, {"x": (40.0 + (i * 60.0)), "frost": true, "human": (i == 2.0)}, t)
	R(g, 0.0, 150.0, W, 30.0, "#1e262c")
	g.fillStyle = "rgba(200,220,240,0.08)"
	g.fillRect(0.0, 0.0, W, H)

func S_lake(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	sky(g, "#04050a", "#121a26", 0.0, 110.0)
	moon(g, 240.0, 30.0, 8.0)
	trees(g, 0.0, 108.0, "#06080a", 50.0, 0.6)
	R(g, 0.0, 108.0, W, 72.0, "#0a0f16")
	for i in range(0, 40):
		R(g, ((hash_(i) * W) + (sin((t + i)) * 4.0)), (112.0 + (hash_((i + 4.0)) * 60.0)), (6.0 + (hash_(i) * 12.0)), 1.0, "#1a2430")
	for i in range(0, 16):
		R(g, (((240.0 - 3.0) - (hash_(i) * 3.0)) + (sin(((t * 2.0) + i)) * 2.0)), (110.0 + (i * 3.5)), ((6.0 + (hash_(i) * 6.0)) - (i * 0.2)), 1.0, ("rgba(210,210,190," + _s((0.32 - (i * 0.017))) + ")"))
	P_dock(g, {"x": 0.0, "w": 120.0}, t)

func S_lake_1971(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	sky(g, "#a89070", "#d8c098", 0.0, 110.0)
	trees(g, 0.0, 108.0, "#5a5a3a", 50.0, 0.6)
	R(g, 0.0, 108.0, W, 72.0, "#6a7068")
	for i in range(0, 30):
		R(g, ((hash_(i) * W) + (sin((t + i)) * 4.0)), (112.0 + (hash_((i + 4.0)) * 60.0)), 8.0, 1.0, "#8a9088")
	P_dock(g, {"x": 0.0, "w": 140.0})
	child(g, 120.0, 140.0, {}, t)
	child(g, 40.0, 140.0, {"coat": "#3a4a6a", "hair": "#2a1a10"}, t)
	person(g, 230.0, 140.0, {"coat": "#6a5a40", "skin": "#c8a888", "hair": "#4a3a2a"}, t)
	g.fillStyle = "rgba(120,90,50,0.25)"
	g.fillRect(0.0, 0.0, W, H)

func palmHand(g = null, cx = null, wy = null, side = null, sc = null, tilt = null, t = null, mud = null):
	var SK; var SH; var HI; var OL; var F; var curl; var finger; var thumb; var palmPath; var f; var n; var hg
	SK = "#a07e66"
	SH = "#76584a"
	HI = "#c4a088"
	OL = "#2a1a12"
	g.save()
	g.translate(cx, wy)
	g.rotate(tilt)
	g.scale((side * sc), sc)
	g.fillStyle = "#2c2622"
	g.beginPath()
	g.moveTo(-15.0, 4.0)
	g.lineTo(15.0, 4.0)
	g.lineTo(19.0, 60.0)
	g.lineTo(-19.0, 60.0)
	g.closePath()
	g.fill()
	g.fillStyle = "#3a332c"
	g.fillRect(-15.0, 4.0, 30.0, 3.0)
	g.fillStyle = "#1c1814"
	g.fillRect(6.0, 10.0, 2.0, 50.0)
	g.fillStyle = "#8a8476"
	g.beginPath()
	g.moveTo(-11.0, -1.0)
	g.lineTo(11.0, -1.0)
	g.lineTo(13.0, 5.0)
	g.lineTo(-13.0, 5.0)
	g.closePath()
	g.fill()
	g.fillStyle = "#5a564c"
	g.fillRect(-12.0, 4.0, 24.0, 1.0)
	F = [{"x": 8.6, "l": 21.0, "w": 6.1, "a": 0.1}, {"x": 2.6, "l": 24.5, "w": 6.4, "a": 0.02}, {"x": -3.4, "l": 22.5, "w": 6.0, "a": -0.05}, {"x": -9.2, "l": 17.5, "w": 5.2, "a": -0.14}]
	curl = _mapi([0.0, 0.0, 0.0, 0.0], func(v = null, n = null):
			return (0.06 * sin(((t * 1.7) + (n * 1.1)))))
	finger = func(f = null, n = null, pass_ = null):
		var bx; var by; var a; var ex; var ey; var J; var jx; var jy
		bx = _g(f, "x")
		by = -29.0
		a = _add(_g(f, "a"), _at(curl, n))
		ex = (bx + (sin(a) * _g(f, "l")))
		ey = (by - (cos(a) * _g(f, "l")))
		g.line_cap = "round"
		if (pass_ == 0.0):
			g.strokeStyle = OL
			g.line_width = (_g(f, "w") + 1.6)
		elif (pass_ == 1.0):
			g.strokeStyle = SK
			g.line_width = _g(f, "w")
		elif (pass_ == 2.0):
			g.strokeStyle = SH
			g.line_width = (_g(f, "w") * 0.35)
			g.beginPath()
			g.moveTo((bx - (_g(f, "w") * 0.32)), by)
			g.lineTo((ex - (_g(f, "w") * 0.32)), (ey + 1.0))
			g.stroke()
			g.strokeStyle = HI
			g.line_width = (_g(f, "w") * 0.3)
			g.beginPath()
			g.moveTo((bx + (_g(f, "w") * 0.18)), (by - 2.0))
			g.lineTo((ex + (_g(f, "w") * 0.15)), (ey + 1.5))
			g.stroke()
			J = [0.44, 0.74]
			for j in range(0, 2):
				jx = (bx + ((ex - bx) * J[j]))
				jy = (by + ((ey - by) * J[j]))
				g.strokeStyle = "rgba(70,44,32,0.85)"
				g.line_width = 0.8
				g.beginPath()
				g.moveTo((jx - ((cos(a) * _g(f, "w")) * 0.42)), (jy - ((sin(a) * _g(f, "w")) * 0.42)))
				g.lineTo((jx + ((cos(a) * _g(f, "w")) * 0.42)), (jy + ((sin(a) * _g(f, "w")) * 0.42)))
				g.stroke()
			E(g, (ex - (sin(a) * 2.6)), (ey + (cos(a) * 2.6)), (_g(f, "w") * 0.32), (_g(f, "w") * 0.42), "rgba(200,164,140,0.45)")
			return
		g.beginPath()
		g.moveTo(bx, by)
		g.lineTo(ex, ey)
		g.stroke()
	thumb = func(pass_ = null):
		var bx; var by; var a; var l1; var l2; var a2; var mx; var my; var ex; var ey
		bx = 10.0
		by = -12.0
		a = (0.78 + (0.05 * sin((t * 1.3))))
		l1 = 10.0
		l2 = 9.0
		a2 = (a - 0.35)
		mx = (bx + (sin(a) * l1))
		my = (by - (cos(a) * l1))
		ex = (mx + (sin(a2) * l2))
		ey = (my - (cos(a2) * l2))
		g.line_cap = "round"
		g.line_join = "round"
		if (pass_ == 2.0):
			g.strokeStyle = "rgba(70,44,32,0.85)"
			g.line_width = 0.8
			g.beginPath()
			g.moveTo((mx - 3.0), (my - 1.5))
			g.lineTo((mx + 2.0), (my + 2.5))
			g.stroke()
			E(g, (ex - (sin(a2) * 2.4)), (ey + (cos(a2) * 2.4)), 2.4, 3.0, "rgba(200,164,140,0.45)")
			return
		g.strokeStyle = (OL if (pass_ == 0.0) else SK)
		g.line_width = (9.0 if (pass_ == 0.0) else 7.4)
		g.beginPath()
		g.moveTo(bx, by)
		g.lineTo(mx, my)
		g.lineTo(ex, ey)
		g.stroke()
	palmPath = func():
		g.beginPath()
		g.moveTo(-9.0, 0.0)
		g.quadraticCurveTo(-13.5, -8.0, -12.5, -18.0)
		g.quadraticCurveTo(-12.6, -27.0, -11.6, -31.0)
		g.quadraticCurveTo(0.0, -34.0, 11.6, -31.5)
		g.quadraticCurveTo(15.5, -20.0, 14.0, -10.0)
		g.quadraticCurveTo(12.0, -2.0, 9.0, 0.0)
		g.closePath()
	var _arr6 = F
	for n_k in range(_arr6.size()):
		n = n_k
		f = _arr6[n_k]
		finger.call(f, n, 0.0)
	thumb.call(0.0)
	g.fillStyle = OL
	palmPath.call()
	g.save()
	g.line_width = 1.6
	g.strokeStyle = OL
	g.stroke()
	g.restore()
	var _arr7 = F
	for n_k in range(_arr7.size()):
		n = n_k
		f = _arr7[n_k]
		finger.call(f, n, 1.0)
	thumb.call(1.0)
	g.fillStyle = SK
	palmPath.call()
	g.fill()
	hg = g.createRadialGradient(1.0, -14.0, 1.0, 1.0, -14.0, 12.0)
	hg.addColorStop(0.0, "rgba(90,64,50,0.55)")
	hg.addColorStop(1.0, "rgba(90,64,50,0)")
	g.fillStyle = hg
	g.fillRect(-12.0, -28.0, 26.0, 28.0)
	E(g, 8.0, -9.0, 5.5, 7.5, "rgba(196,160,136,0.55)")
	E(g, -8.0, -11.0, 4.0, 8.0, "rgba(190,154,130,0.4)")
	E(g, 0.0, -29.5, 11.0, 2.2, "rgba(196,160,136,0.4)")
	g.strokeStyle = "rgba(78,50,36,0.85)"
	g.line_width = 0.8
	g.beginPath()
	g.moveTo(-12.0, -22.0)
	g.bezierCurveTo(-5.0, -25.0, 3.0, -25.0, 9.0, -27.0)
	g.stroke()
	g.beginPath()
	g.moveTo(-12.5, -16.0)
	g.bezierCurveTo(-4.0, -18.0, 4.0, -20.0, 10.0, -24.0)
	g.stroke()
	g.beginPath()
	g.moveTo(10.0, -24.0)
	g.bezierCurveTo(4.0, -18.0, 3.0, -8.0, 6.0, 0.0)
	g.stroke()
	g.strokeStyle = "rgba(78,50,36,0.4)"
	g.beginPath()
	g.moveTo(-1.0, -2.0)
	g.lineTo(0.0, -20.0)
	g.stroke()
	var _arr8 = F
	for n_k in range(_arr8.size()):
		n = n_k
		f = _arr8[n_k]
		finger.call(f, n, 2.0)
	thumb.call(2.0)
	g.strokeStyle = "rgba(78,50,36,0.6)"
	g.beginPath()
	g.moveTo(-8.0, -2.0)
	g.quadraticCurveTo(0.0, 0.0, 8.0, -2.0)
	g.stroke()
	g.restore()

func S_mud_hands(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var lg; var rx; var ry; var sl; var dg; var shake; var lift; var mudT; var hx; var mx; var my; var n; var rr; var an; var r2; var sx; var sy; var sl2; var rim; var vg
	sky(g, "#07070a", "#1a1612", 0.0, 96.0)
	city(g, 0.0, 92.0, "#0c0c0e", 61.0, true, t)
	lg = g.createRadialGradient(232.0, 40.0, 1.0, 232.0, 40.0, 60.0)
	lg.addColorStop(0.0, "rgba(255,170,80,0.55)")
	lg.addColorStop(0.2, "rgba(255,150,60,0.18)")
	lg.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = lg
	g.fillRect(170.0, 0.0, 130.0, 100.0)
	R(g, 231.0, 42.0, 2.0, 54.0, "#0a0908")
	E(g, 232.0, 40.0, 3.0, 2.0, "#ffd8a0")
	for i in range(0, 46):
		rx = (hash_((i * 3.0)) * W)
		ry = (hash_((i * 7.0)) * 90.0)
		sl = ((3.0 + (hash_(i) * 10.0)) + fmod(((t * 8.0) + (i * 5.0)), 12.0))
		g.fillStyle = ("rgba(180,170,160," + _s(0.12) + _s((hash_((i + 2.0)) * 0.14)) + ")")
		g.fillRect(roundf(rx), roundf(ry), 1.0, roundf(sl))
		E(g, (rx + 0.5), _add(ry, sl), 1.2, 1.2, "rgba(200,190,170,0.25)")
	g.fillStyle = "#060606"
	g.beginPath()
	g.moveTo(0.0, 0.0)
	g.lineTo(34.0, 0.0)
	g.lineTo(4.0, 100.0)
	g.lineTo(0.0, 100.0)
	g.fill()
	g.beginPath()
	g.moveTo(W, 0.0)
	g.lineTo((W - 34.0), 0.0)
	g.lineTo((W - 4.0), 100.0)
	g.lineTo(W, 100.0)
	g.fill()
	R(g, 0.0, 0.0, W, 8.0, "#080808")
	dg = g.createLinearGradient(0.0, 92.0, 0.0, H)
	dg.addColorStop(0.0, "#1a1714")
	dg.addColorStop(0.08, "#100e0c")
	dg.addColorStop(1.0, "#050404")
	g.fillStyle = dg
	g.beginPath()
	g.moveTo(0.0, 100.0)
	g.quadraticCurveTo(160.0, 86.0, W, 100.0)
	g.lineTo(W, H)
	g.lineTo(0.0, H)
	g.fill()
	g.strokeStyle = "rgba(255,170,90,0.18)"
	g.line_width = 1.0
	g.beginPath()
	g.moveTo(10.0, 99.0)
	g.quadraticCurveTo(160.0, 86.0, 310.0, 99.0)
	g.stroke()
	E(g, 134.0, 112.0, 12.0, 9.0, "#0c0b0a")
	E(g, 186.0, 112.0, 12.0, 9.0, "#0c0b0a")
	E(g, 134.0, 112.0, 10.0, 7.5, "#14120e")
	E(g, 186.0, 112.0, 10.0, 7.5, "#14120e")
	g.strokeStyle = "rgba(200,120,60,0.5)"
	g.beginPath()
	g.moveTo(134.0, 112.0)
	g.lineTo(130.0, 107.0)
	g.moveTo(186.0, 112.0)
	g.lineTo(190.0, 108.0)
	g.stroke()
	g.strokeStyle = "#0d0c0b"
	g.line_width = 9.0
	g.beginPath()
	g.ellipse(160.0, 168.0, 92.0, 46.0, 0.0, (PI * 1.08), (PI * 1.92))
	g.stroke()
	g.strokeStyle = "rgba(255,170,90,0.14)"
	g.line_width = 1.5
	g.beginPath()
	g.ellipse(160.0, 165.0, 92.0, 46.0, 0.0, (PI * 1.15), (PI * 1.85))
	g.stroke()
	if not HC:
		HC = Canvas.new()
		HC.width = W
		HC.height = H
		HG = HC.getContext("2d")
	HG.clearRect(0.0, 0.0, W, H)
	shake = (sin((t * 13.0)) * 0.4)
	lift = (min(1.0, (t * 0.5)) * 8.0)
	palmHand(HG, (116.0 + shake), (158.0 - lift), -1.0, 1.5, (0.2 + (sin((t * 0.8)) * 0.02)), t, true)
	palmHand(HG, (206.0 - shake), (160.0 - lift), 1.0, 1.5, (-0.18 + (sin(((t * 0.9) + 1.0)) * 0.02)), (t + 2.0), true)
	HG.comp = "source-atop"
	mudT = HG.createLinearGradient(0.0, 60.0, 0.0, 120.0)
	mudT.addColorStop(0.0, "rgba(34,22,10,0.95)")
	mudT.addColorStop(0.3, "rgba(48,32,18,0.55)")
	mudT.addColorStop(1.0, "rgba(48,32,18,0)")
	HG.fillStyle = mudT
	HG.fillRect(0.0, 0.0, W, 120.0)
	for i in range(0, 140):
		hx = (116.0 if fmod(i, 2.0) else 206.0)
		mx = (hx + ((hash_((i * 1.3)) - 0.5) * 60.0))
		my = (56.0 + (pow(hash_((i * 2.1)), 1.6) * 90.0))
		n = (5.0 + fmod(i, 4.0))
		rr = (0.8 + (hash_((i * 5.0)) * 2.6))
		HG.fillStyle = ("rgba(40,28,16,0.75)" if fmod(i, 5.0) else "rgba(84,62,40,0.6)")
		HG.beginPath()
		for v in range(0, int(ceilf(n))):
			an = ((v / float(n)) * 6.2832)
			r2 = (rr * (0.6 + (hash_(((i * 9.0) + v)) * 0.8)))
			if v:
				HG.lineTo((mx + ((cos(an) * r2) * 1.4)), (my + (sin(an) * r2)))
			else:
				HG.moveTo((mx + ((cos(an) * r2) * 1.4)), (my + (sin(an) * r2)))
		HG.closePath()
		HG.fill()
	for i in range(0, 18):
		sx = ((112.0 if fmod(i, 2.0) else 210.0) + ((hash_((i * 4.0)) - 0.5) * 44.0))
		sy = (50.0 + (hash_((i * 6.0)) * 50.0))
		sl2 = (6.0 + (hash_(i) * 12.0))
		HG.fillStyle = "rgba(40,26,14,0.7)"
		HG.fillRect(roundf(sx), roundf(sy), 1.0, roundf(sl2))
	for i in range(0, 26):
		HG.fillStyle = "rgba(230,200,160,0.35)"
		HG.fillRect(roundf(((112.0 if fmod(i, 2.0) else 210.0) + ((hash_((i * 13.0)) - 0.5) * 50.0))), roundf((40.0 + (hash_((i * 17.0)) * 70.0))), 1.0, 1.0)
	rim = HG.createLinearGradient(260.0, 0.0, 140.0, 0.0)
	rim.addColorStop(0.0, "rgba(255,170,90,0.22)")
	rim.addColorStop(1.0, "rgba(255,170,90,0)")
	HG.fillStyle = rim
	HG.fillRect(0.0, 0.0, W, H)
	HG.comp = "source-over"
	g.drawImage(HC, 0.0, 0.0)
	vg = g.createRadialGradient(160.0, 90.0, 50.0, 160.0, 90.0, 190.0)
	vg.addColorStop(0.0, "rgba(0,0,0,0)")
	vg.addColorStop(1.0, "rgba(0,0,0,0.65)")
	g.fillStyle = vg
	g.fillRect(0.0, 0.0, W, H)

func S_carousel(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var gr
	sky(g, "#07050a", "#1c1220", 0.0, H)
	P_carousel(g, {"x": 110.0, "spd": 3.0, "victim": true}, t)
	R(g, 0.0, 140.0, W, 40.0, "#120e12")
	gr = g.createRadialGradient(160.0, 80.0, 10.0, 160.0, 80.0, 140.0)
	gr.addColorStop(0.0, "rgba(200,140,60,0.25)")
	gr.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = gr
	g.fillRect(0.0, 0.0, W, H)

func S_mirror_face(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var x
	R(g, 0.0, 0.0, W, H, "#0a0a10")
	for i in range(0, 5):
		x = (20.0 + (i * 60.0))
		R(g, x, 30.0, 40.0, 120.0, "#2a2418")
		R(g, (x + 3.0), 33.0, 34.0, 114.0, "#111620")
		g.save()
		g.beginPath()
		g.rect((x + 3.0), 33.0, 34.0, 114.0)
		g.clip()
		person(g, (x + 20.0), 150.0, _assign({"dir": (1.0 if fmod(i, 2.0) else -1.0)}, ELIAS), t)
		if (i == 2.0):
			killer(g, (x + 20.0), 150.0, t, {"jitter": true})
		g.restore()

func S_asylum(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var d; var hi; var wing
	sky(g, "#050506", "#161a1a", 0.0, H)
	moon(g, 270.0, 26.0, 7.0)
	c = "#151a16"
	d = "#0e120f"
	hi = "#222a24"
	wing = func(x = null, w = null, y = null):
		var lit
		R(g, x, y, w, (150.0 - y), c)
		R(g, x, y, w, 1.0, hi)
		g.fillStyle = d
		g.beginPath()
		g.moveTo((x - 3.0), y)
		g.lineTo((x + 6.0), (y - 10.0))
		g.lineTo((_add(x, w) - 6.0), (y - 10.0))
		g.lineTo((_add(x, w) + 3.0), y)
		g.fill()
		for wx in range(int((x + 6.0)), int(ceilf((_add(x, w) - 8.0))), 14):
			for wy in range(int((y + 8.0)), 140, 22):
				lit = (hash_(((wx * 7.0) + wy)) > 0.88)
				R(g, wx, (wy + 3.0), 8.0, 11.0, ("#4a4626" if lit else "#070907"))
				g.fillStyle = ("#4a4626" if lit else "#070907")
				g.beginPath()
				g.arc((wx + 4.0), (wy + 3.0), 4.0, PI, 0.0)
				g.fill()
				for b in range(1, 4):
					R(g, (wx + (b * 2.0)), wy, 1.0, 14.0, "#1c221d")
				R(g, (wx - 1.0), (wy + 14.0), 10.0, 1.0, hi)
	wing.call(20.0, 100.0, 70.0)
	wing.call(200.0, 100.0, 70.0)
	R(g, 120.0, 46.0, 80.0, 104.0, c)
	R(g, 120.0, 46.0, 80.0, 1.0, hi)
	g.fillStyle = d
	g.beginPath()
	g.moveTo(114.0, 46.0)
	g.lineTo(160.0, 18.0)
	g.lineTo(206.0, 46.0)
	g.fill()
	R(g, 150.0, 4.0, 20.0, 20.0, d)
	g.beginPath()
	g.moveTo(147.0, 6.0)
	g.lineTo(160.0, -6.0)
	g.lineTo(173.0, 6.0)
	g.fill()
	E(g, 160.0, 32.0, 6.0, 6.0, "#1e2420")
	E(g, 160.0, 32.0, 4.5, 4.5, "#3a3a2c")
	R(g, 160.0, 29.0, 1.0, 3.0, "#0a0a08")
	R(g, 160.0, 32.0, 3.0, 1.0, "#0a0a08")
	R(g, 60.0, 52.0, 5.0, 18.0, d)
	R(g, 250.0, 50.0, 5.0, 20.0, d)
	R(g, 134.0, 30.0, 4.0, 14.0, d)
	R(g, 148.0, 112.0, 24.0, 38.0, "#0a0c0a")
	g.fillStyle = "#0a0c0a"
	g.beginPath()
	g.arc(160.0, 112.0, 12.0, PI, 0.0)
	g.fill()
	R(g, 159.0, 102.0, 1.0, 48.0, "#1a201b")
	for wx in range(128, 196, 18):
		if ((wx < 146.0) or (wx > 172.0)):
			for wy in range(60, 140, 24):
				R(g, wx, wy, 8.0, 12.0, ("#4a4626" if (hash_((wx + wy)) > 0.85) else "#070907"))
	R(g, 140.0, 146.0, 40.0, 4.0, "#1a1e1a")
	trees(g, 0.0, 152.0, "#060807", 300.0, 0.42)
	P_fence(g, {"x": 0.0, "w": 320.0})
	R(g, 0.0, 150.0, W, 30.0, "#0a0c0a")

func S_cinema_fire(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#1a0806")
	P_screen(g, {"x": 60.0, "w": 200.0, "on": true}, t)
	P_fire(g, {"x": 0.0, "w": 320.0, "h": 34.0}, t)
	P_smoke(g, {"x": 0.0, "w": 320.0}, t)
	P_seats(g, {"x": 20.0, "n": 20.0})

func S_reyes_apt(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#1c1820")
	P_window(g, {"x": 230.0, "y": 30.0, "w": 50.0, "h": 60.0}, t)
	P_table(g, {"x": 60.0, "w": 60.0})
	P_chair(g, {"x": 130.0})
	R(g, 150.0, 146.0, 20.0, 4.0, "#3a3030")
	P_cassette(g, {"x": 90.0}, t)
	R(g, 0.0, 150.0, W, 30.0, "#141018")
	R(g, 80.0, 118.0, 14.0, 8.0, "#c8c0a8")

func S_water_tank(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#0e1414")
	P_tank(g, {"x": 110.0, "w": 100.0, "level": (0.6 + (sin((t * 0.2)) * 0.05)), "person": true}, t)
	P_pipes(g, {"x": 20.0, "n": 4.0})
	P_pipes(g, {"x": 260.0, "n": 4.0})
	R(g, 0.0, 144.0, W, 36.0, "#0c1010")

func S_monitors(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#070707")
	P_monitors(g, {"x": 40.0, "cols": 12.0, "rows": 6.0}, t)
	g.save()
	g.translate(0.0, -20.0)
	g.restore()

func S_archive(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var gr
	R(g, 0.0, 0.0, W, H, "#0e0b0a")
	for i in range(0, 8):
		P_tapeshelf(g, {"x": (i * 40.0), "w": 36.0}, t)
	gr = g.createRadialGradient(160.0, 100.0, 10.0, 160.0, 100.0, 120.0)
	gr.addColorStop(0.0, "rgba(0,0,0,0)")
	gr.addColorStop(1.0, "rgba(0,0,0,0.85)")
	g.fillStyle = gr
	g.fillRect(0.0, 0.0, W, H)
	P_bulb(g, {"x": 160.0, "y": 40.0}, t)

func S_dock_final(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	S_lake(g, t)
	person(g, 90.0, 140.0, _assign({"dir": 1.0}, HALLOWAY), t)
	person(g, 30.0, 140.0, _assign({"dir": 1.0, "gun": true}, ELIAS), t)

func S_dawn(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var gr; var gg
	sky(g, "#2a3046", "#c08a6a", 0.0, 110.0)
	gr = g.createRadialGradient(240.0, 110.0, 4.0, 240.0, 110.0, 120.0)
	gr.addColorStop(0.0, "rgba(255,210,150,0.8)")
	gr.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = gr
	g.fillRect(0.0, 0.0, W, H)
	trees(g, 0.0, 108.0, "#2a2630", 50.0, 0.6)
	R(g, 0.0, 108.0, W, 72.0, "#5a5060")
	for i in range(0, 40):
		R(g, ((hash_(i) * W) + (sin((t + i)) * 4.0)), (112.0 + (hash_((i + 4.0)) * 60.0)), 8.0, 1.0, "#a08a88")
	P_dock(g, {"x": 0.0, "w": 140.0})
	person(g, 110.0, 140.0, _assign({"dir": 1.0}, ELIAS, {"hat": false, "coat": "#3a3028"}), t)
	child(g, 260.0, 136.0, {"drip": false}, t)
	gg = g.createRadialGradient(260.0, 122.0, 0.0, 260.0, 122.0, 26.0)
	gg.addColorStop(0.0, ("rgba(255,250,235," + _s(0.32) + _s((sin(t) * 0.08)) + ")"))
	gg.addColorStop(1.0, "rgba(255,250,235,0)")
	g.fillStyle = gg
	g.fillRect(230.0, 92.0, 60.0, 60.0)

func S_killer_close(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var j; var cx; var hg; var face; var mg; var sh; var ex; var ey; var rg; var sx; var sy
	R(g, 0.0, 0.0, W, H, "#020202")
	j = (((randf() * 6.0) - 3.0) if (randf() < 0.2) else 0.0)
	cx = (160.0 + j)
	hg = g.createRadialGradient(cx, 80.0, 20.0, cx, 96.0, 110.0)
	hg.addColorStop(0.0, "#16120f")
	hg.addColorStop(1.0, "#030303")
	g.fillStyle = hg
	g.beginPath()
	g.moveTo((cx - 70.0), H)
	g.bezierCurveTo((cx - 80.0), 100.0, (cx - 66.0), 22.0, cx, 16.0)
	g.bezierCurveTo((cx + 66.0), 22.0, (cx + 80.0), 100.0, (cx + 70.0), H)
	g.closePath()
	g.fill()
	g.strokeStyle = "rgba(40,32,28,0.6)"
	g.line_width = 1.0
	for i in range(0, 5):
		g.beginPath()
		g.moveTo(((cx - 60.0) + (i * 4.0)), (60.0 + (i * 18.0)))
		g.quadraticCurveTo(((cx - 52.0) + (i * 3.0)), 110.0, ((cx - 58.0) + (i * 5.0)), H)
		g.stroke()
		g.beginPath()
		g.moveTo(((cx + 60.0) - (i * 4.0)), (60.0 + (i * 18.0)))
		g.quadraticCurveTo(((cx + 52.0) - (i * 3.0)), 110.0, ((cx + 58.0) - (i * 5.0)), H)
		g.stroke()
	E(g, cx, 92.0, 44.0, 58.0, "#060505")
	face = func():
		g.beginPath()
		g.moveTo(cx, 42.0)
		g.bezierCurveTo((cx + 34.0), 42.0, (cx + 40.0), 74.0, (cx + 36.0), 98.0)
		g.bezierCurveTo((cx + 32.0), 124.0, (cx + 16.0), 140.0, cx, 142.0)
		g.bezierCurveTo((cx - 16.0), 140.0, (cx - 32.0), 124.0, (cx - 36.0), 98.0)
		g.bezierCurveTo((cx - 40.0), 74.0, (cx - 34.0), 42.0, cx, 42.0)
		g.closePath()
	g.save()
	face.call()
	g.clip()
	mg = g.createRadialGradient((cx - 8.0), 76.0, 6.0, cx, 92.0, 56.0)
	mg.addColorStop(0.0, "#e6e0d0")
	mg.addColorStop(0.6, "#c4bca8")
	mg.addColorStop(1.0, "#5a5448")
	g.fillStyle = mg
	g.fillRect((cx - 40.0), 40.0, 80.0, 104.0)
	sh = g.createLinearGradient(0.0, 40.0, 0.0, 70.0)
	sh.addColorStop(0.0, "rgba(0,0,0,0.55)")
	sh.addColorStop(1.0, "rgba(0,0,0,0)")
	g.fillStyle = sh
	g.fillRect((cx - 40.0), 40.0, 80.0, 30.0)
	g.fillStyle = "rgba(60,54,44,0.35)"
	g.beginPath()
	g.moveTo((cx - 2.0), 84.0)
	g.quadraticCurveTo((cx - 6.0), 102.0, (cx - 8.0), 110.0)
	g.lineTo((cx + 2.0), 110.0)
	g.quadraticCurveTo((cx + 1.0), 98.0, (cx + 2.0), 84.0)
	g.fill()
	E(g, (cx - 4.0), 111.0, 6.0, 2.5, "rgba(50,44,36,0.45)")
	g.strokeStyle = "rgba(40,34,28,0.7)"
	g.line_width = 0.8
	g.beginPath()
	g.moveTo((cx + 14.0), 44.0)
	g.lineTo((cx + 10.0), 56.0)
	g.lineTo((cx + 16.0), 64.0)
	g.lineTo((cx + 11.0), 74.0)
	g.moveTo((cx + 10.0), 56.0)
	g.lineTo((cx + 3.0), 60.0)
	g.stroke()
	g.fillStyle = "rgba(90,20,14,0.5)"
	E(g, (cx - 22.0), 120.0, 4.0, 6.0, "rgba(90,20,14,0.45)")
	R(g, (cx - 23.0), 124.0, 1.0, 10.0, "rgba(90,20,14,0.5)")
	R(g, (cx - 20.0), 124.0, 1.0, 6.0, "rgba(90,20,14,0.4)")
	g.restore()
	for sd in range(int(-1.0), 2, 2):
		ex = (cx + (sd * 15.0))
		ey = 84.0
		g.fillStyle = "#000"
		g.beginPath()
		g.moveTo((ex - (sd * 11.0)), (ey - 1.0))
		g.quadraticCurveTo(ex, (ey - 10.0), (ex + (sd * 10.0)), (ey + 3.0))
		g.quadraticCurveTo(ex, (ey + 8.0), (ex - (sd * 11.0)), (ey - 1.0))
		g.fill()
		g.strokeStyle = "rgba(30,26,20,0.8)"
		g.line_width = 1.0
		g.stroke()
		if (sin((t * 2.0)) > 0.8):
			E(g, (ex + sd), (ey + 1.0), 1.6, 1.2, "#ff2010")
			rg = g.createRadialGradient(ex, ey, 0.0, ex, ey, 8.0)
			rg.addColorStop(0.0, "rgba(255,30,10,0.4)")
			rg.addColorStop(1.0, "rgba(255,0,0,0)")
			g.fillStyle = rg
			g.fillRect((ex - 8.0), (ey - 8.0), 16.0, 16.0)
	g.strokeStyle = "#2a2420"
	g.line_width = 1.2
	g.beginPath()
	g.moveTo((cx - 14.0), 124.0)
	g.quadraticCurveTo(cx, 127.0, (cx + 14.0), 123.0)
	g.stroke()
	g.line_width = 1.0
	for i in range(0, 8):
		sx = ((cx - 12.0) + (i * 3.4))
		sy = (124.5 + (sin(((i / 7.0) * PI)) * 1.2))
		g.beginPath()
		g.moveTo((sx - 1.0), (sy - 3.0))
		g.lineTo((sx + 1.0), (sy + 3.0))
		g.stroke()

func S_tape_closeup(g = null, t = null, p = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var cx
	R(g, 0.0, 0.0, W, H, "#0c0a08")
	R(g, 70.0, 40.0, 180.0, 110.0, "#141414")
	R(g, 80.0, 50.0, 160.0, 40.0, "#c8c0a8")
	R(g, 80.0, 58.0, 160.0, 1.0, "#8a8070")
	R(g, 80.0, 70.0, 160.0, 1.0, "#8a8070")
	g.fillStyle = "#7a1010"
	g.set_font("bold 13px monospace")
	g.text_align = "center"
	g.fillText(_or(_and(p, _g(p, "label")), "NO. 001"), 160.0, 68.0)
	g.text_align = "left"
	R(g, 110.0, 100.0, 100.0, 30.0, "#0a0a0a")
	for k in range(0, 2):
		cx = (130.0 + (k * 60.0))
		E(g, cx, 115.0, 11.0, 11.0, "#3a2a1a")
		g.save()
		g.translate(cx, 115.0)
		g.rotate((t * 3.0))
		for s in range(0, 6):
			g.rotate(1.047)
			g.fillStyle = "#ddd"
			g.fillRect(-1.0, -7.0, 2.0, 4.0)
		g.restore()
		E(g, cx, 115.0, 3.0, 3.0, "#ddd")

func bz(a = null, b = null, c = null, d = null, u = null, _a5 = null, _a6 = null, _a7 = null):
	var m
	m = (1.0 - u)
	return ((((((m * m) * m) * a) + ((((3.0 * m) * m) * u) * b)) + ((((3.0 * m) * u) * u) * c)) + (((u * u) * u) * d))

func S_eye(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var sg; var o; var cx; var cy; var hw; var up; var dn; var U; var UY; var L; var LY; var shape; var sc; var side; var x; var y; var a; var ix; var iy; var ir; var ig; var an; var r0; var r1; var pr; var ls; var u; var lx; var ly; var ln; var la
	sg = g.createRadialGradient(160.0, 92.0, 30.0, 160.0, 92.0, 190.0)
	sg.addColorStop(0.0, "#3e2a22")
	sg.addColorStop(0.6, "#1a100c")
	sg.addColorStop(1.0, "#030202")
	g.fillStyle = sg
	g.fillRect(0.0, 0.0, W, H)
	for i in range(0, 260):
		R(g, (hash_(i) * W), (hash_((i + 3.0)) * H), 1.0, 1.0, ("rgba(0,0,0," + _s(0.15) + _s((hash_((i * 7.0)) * 0.2)) + ")"))
	o = max(0.03, min(1.0, (sin((t * 0.8)) * 1.4)))
	cx = 160.0
	cy = 94.0
	hw = 98.0
	up = (46.0 * o)
	dn = (30.0 * o)
	U = [(cx - hw), (cx - (hw * 0.5)), (cx + (hw * 0.42)), _add(cx, hw)]
	UY = [(cy + 5.0), (cy - (up * 1.3)), (cy - (up * 1.34)), (cy - 3.0)]
	L = [_add(cx, hw), (cx + (hw * 0.5)), (cx - (hw * 0.45)), (cx - hw)]
	LY = [(cy - 3.0), (cy + (dn * 1.25)), (cy + (dn * 1.3)), (cy + 5.0)]
	shape = func():
		g.beginPath()
		g.moveTo(U[0], UY[0])
		g.bezierCurveTo(U[1], UY[1], U[2], UY[2], U[3], UY[3])
		g.bezierCurveTo(L[1], LY[1], L[2], LY[2], L[3], LY[3])
		g.closePath()
	g.strokeStyle = "rgba(8,4,3,0.55)"
	g.line_width = 2.0
	g.beginPath()
	g.moveTo(((cx - hw) - 6.0), (cy - 6.0))
	g.bezierCurveTo((cx - 50.0), ((cy - (46.0 * 1.55)) - 6.0), (cx + 46.0), ((cy - (46.0 * 1.6)) - 6.0), (_add(cx, hw) + 8.0), (cy - 12.0))
	g.stroke()
	g.strokeStyle = "rgba(8,4,3,0.35)"
	g.line_width = 1.0
	g.beginPath()
	g.moveTo(((cx - hw) + 10.0), (cy + 30.0))
	g.quadraticCurveTo(cx, (cy + 50.0), (_add(cx, hw) - 6.0), (cy + 26.0))
	g.stroke()
	g.save()
	shape.call()
	g.clip()
	sc = g.createRadialGradient(cx, (cy - 4.0), 8.0, cx, cy, hw)
	sc.addColorStop(0.0, "#ece4d8")
	sc.addColorStop(0.55, "#d4c6b4")
	sc.addColorStop(1.0, "#8a5a50")
	g.fillStyle = sc
	g.fillRect((cx - hw), (cy - 70.0), (hw * 2.0), 140.0)
	g.line_width = 0.7
	for i in range(0, 14):
		side = (1.0 if fmod(i, 2.0) else -1.0)
		x = (cx + (side * (hw - 2.0)))
		y = (cy + ((hash_(i) - 0.5) * 30.0))
		a = (PI if (side > 0.0) else 0.0)
		g.strokeStyle = ("rgba(" + _s(int((150.0 + (hash_((i + 1.0)) * 60.0)))) + ",20,24," + _s(0.35) + _s((hash_((i + 2.0)) * 0.35)) + ")")
		g.beginPath()
		g.moveTo(x, y)
		for sgm in range(0, 9):
			a += ((hash_(((i * 11.0) + sgm)) - 0.5) * 0.9)
			x += (cos(a) * 6.0)
			y += (sin(a) * 4.0)
			g.lineTo(x, y)
			if (sgm == 4.0):
				g.moveTo(x, y)
				g.lineTo((x + (cos((a + 0.9)) * 8.0)), (y + (sin((a + 0.9)) * 6.0)))
				g.moveTo(x, y)
		g.stroke()
	ix = _add((cx + (sin((t * 0.9)) * 14.0)), (((randf() * 8.0) - 4.0) if (randf() < 0.03) else 0.0))
	iy = (cy - 3.0)
	ir = 31.0
	ig = g.createRadialGradient(ix, iy, 3.0, ix, iy, ir)
	ig.addColorStop(0.0, "#2a1a08")
	ig.addColorStop(0.32, "#7a5a26")
	ig.addColorStop(0.7, "#4e3416")
	ig.addColorStop(0.93, "#2a1a0a")
	ig.addColorStop(1.0, "#100804")
	g.fillStyle = ig
	g.beginPath()
	g.arc(ix, iy, ir, 0.0, 6.2832)
	g.fill()
	for i in range(0, 64):
		an = (((i / 64.0) * 6.2832) + (hash_(i) * 0.05))
		r0 = (9.0 + (hash_((i + 5.0)) * 4.0))
		r1 = ((ir - 2.0) - (hash_((i + 9.0)) * 6.0))
		g.strokeStyle = (("rgba(190,140,70," + _s(0.18) + _s((hash_(i) * 0.2)) + ")") if fmod(i, 3.0) else "rgba(20,10,4,0.45)")
		g.beginPath()
		g.moveTo((ix + (cos(an) * r0)), (iy + (sin(an) * r0)))
		g.lineTo((ix + (cos((an + 0.04)) * r1)), (iy + (sin((an + 0.04)) * r1)))
		g.stroke()
	pr = (10.0 + (sin((t * 1.3)) * 3.0))
	g.fillStyle = "#030202"
	g.beginPath()
	g.arc(ix, iy, pr, 0.0, 6.2832)
	g.fill()
	E(g, (ix - 10.0), (iy - 11.0), 5.0, 3.5, "rgba(255,255,255,0.85)")
	E(g, (ix + 9.0), (iy + 7.0), 2.0, 1.5, "rgba(255,255,255,0.45)")
	ls = g.createLinearGradient(0.0, (cy - (up * 1.05)), 0.0, (cy - (up * 0.15)))
	ls.addColorStop(0.0, "rgba(30,10,8,0.85)")
	ls.addColorStop(1.0, "rgba(30,10,8,0)")
	g.fillStyle = ls
	g.fillRect((cx - hw), (cy - 70.0), (hw * 2.0), 70.0)
	g.restore()
	g.strokeStyle = "rgba(220,130,120,0.35)"
	g.line_width = 1.0
	g.beginPath()
	g.moveTo(L[0], (LY[0] + 1.5))
	g.bezierCurveTo(L[1], (LY[1] + 1.5), L[2], (LY[2] + 1.5), L[3], (LY[3] + 1.5))
	g.stroke()
	g.strokeStyle = "#100604"
	g.line_width = 2.6
	shape.call()
	g.stroke()
	g.line_width = 1.2
	g.strokeStyle = "#0a0403"
	for i in range(1, 30):
		u = (i / 30.0)
		lx = bz(U[0], U[1], U[2], U[3], u)
		ly = bz(UY[0], UY[1], UY[2], UY[3], u)
		ln = ((4.0 + (sin((u * PI)) * 6.0)) * (0.6 + (o * 0.4)))
		la = (-1.57 + ((u - 0.5) * 1.6))
		g.beginPath()
		g.moveTo(lx, ly)
		g.quadraticCurveTo((lx + ((cos(la) * ln) * 0.5)), (ly + ((sin(la) * ln) * 0.7)), (lx + (cos((la + 0.4)) * ln)), (ly + (sin(la) * ln)))
		g.stroke()
	for i in range(2, 18):
		u = (i / 20.0)
		lx = bz(L[0], L[1], L[2], L[3], u)
		ly = bz(LY[0], LY[1], LY[2], LY[3], u)
		g.beginPath()
		g.moveTo(lx, ly)
		g.lineTo((lx + ((u - 0.5) * 2.0)), ((ly + 2.5) + (sin((u * PI)) * 2.0)))
		g.stroke()

func S_halloway_house(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var c; var d; var hi; var tr; var wx
	sky(g, "#050608", "#141820", 0.0, H)
	moon(g, 60.0, 30.0, 6.0)
	c = "#131318"
	d = "#0c0c10"
	hi = "#1e1e26"
	tr = "#2a2a30"
	R(g, 100.0, 62.0, 130.0, 88.0, c)
	for y in range(66, 150, 4):
		R(g, 100.0, y, 130.0, 1.0, d)
	g.fillStyle = d
	g.beginPath()
	g.moveTo(92.0, 64.0)
	g.lineTo(165.0, 18.0)
	g.lineTo(238.0, 64.0)
	g.lineTo(232.0, 66.0)
	g.lineTo(165.0, 24.0)
	g.lineTo(98.0, 66.0)
	g.fill()
	g.fillStyle = c
	g.beginPath()
	g.moveTo(98.0, 64.0)
	g.lineTo(165.0, 24.0)
	g.lineTo(232.0, 64.0)
	g.fill()
	R(g, 196.0, 26.0, 10.0, 26.0, d)
	R(g, 194.0, 24.0, 14.0, 3.0, hi)
	E(g, 165.0, 46.0, 6.0, 6.0, tr)
	E(g, 165.0, 46.0, 4.5, 4.5, "#0a0a0c")
	R(g, 165.0, 41.0, 1.0, 10.0, tr)
	R(g, 160.0, 46.0, 10.0, 1.0, tr)
	for k in range(0, 4):
		wx = (110.0 + (k * 30.0))
		if ((k == 1.0) or (k == 2.0)):
			continue
		R(g, (wx - 2.0), 74.0, 16.0, 20.0, tr)
		R(g, wx, 76.0, 12.0, 16.0, ("#4a4020" if (k == 3.0) else "#08080a"))
		R(g, (wx + 5.0), 76.0, 1.0, 16.0, tr)
		R(g, wx, 83.0, 12.0, 1.0, tr)
		R(g, (wx - 3.0), 94.0, 18.0, 2.0, hi)
	R(g, 150.0, 70.0, 30.0, 24.0, tr)
	R(g, 152.0, 72.0, 26.0, 20.0, "#4a4020")
	R(g, 164.0, 72.0, 1.0, 20.0, tr)
	R(g, 152.0, 81.0, 26.0, 1.0, tr)
	g.fillStyle = "rgba(20,16,10,0.6)"
	g.fillRect(152.0, 72.0, 9.0, 20.0)
	R(g, 96.0, 108.0, 138.0, 4.0, hi)
	g.fillStyle = d
	g.beginPath()
	g.moveTo(94.0, 108.0)
	g.lineTo(236.0, 108.0)
	g.lineTo(230.0, 102.0)
	g.lineTo(100.0, 102.0)
	g.fill()
	for k in range(0, 6):
		R(g, (102.0 + (k * 25.0)), 112.0, 3.0, 38.0, tr)
	R(g, 154.0, 116.0, 20.0, 34.0, "#1a1410")
	R(g, 156.0, 118.0, 7.0, 13.0, "#120e0a")
	R(g, 165.0, 118.0, 7.0, 13.0, "#120e0a")
	R(g, 170.0, 133.0, 1.0, 2.0, "#6a5a3a")
	R(g, 100.0, 128.0, 130.0, 1.0, tr)
	for k in range(0, 26):
		R(g, (104.0 + (k * 5.0)), 128.0, 1.0, 22.0, "#1a1a20")
	R(g, 148.0, 148.0, 32.0, 2.0, hi)
	R(g, 144.0, 150.0, 40.0, 3.0, d)
	trees(g, 0.0, 150.0, "#060806", 70.0, 0.8)
	R(g, 0.0, 150.0, W, 30.0, "#0a0a0a")
	P_car(g, {"x": 10.0, "lights": true, "c": "#2a2218"})
	rain(g, t, 60.0, 0.2)

func S_interrogation(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	var gr
	R(g, 0.0, 0.0, W, H, "#1c1c1a")
	P_bulb(g, {"x": 160.0, "y": 40.0, "swing": 3.0}, t)
	R(g, 100.0, 120.0, 120.0, 6.0, "#2a2a28")
	R(g, 106.0, 126.0, 4.0, 30.0, "#222")
	R(g, 210.0, 126.0, 4.0, 30.0, "#222")
	person(g, 90.0, 156.0, _assign({"dir": 1.0}, ELIAS), t)
	person(g, 230.0, 156.0, _assign({"dir": -1.0}, LOU), t)
	gr = g.createRadialGradient(160.0, 60.0, 10.0, 160.0, 100.0, 140.0)
	gr.addColorStop(0.0, "rgba(0,0,0,0)")
	gr.addColorStop(1.0, "rgba(0,0,0,0.85)")
	g.fillStyle = gr
	g.fillRect(0.0, 0.0, W, H)

func S_credits(g = null, t = null, _a2 = null, _a3 = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	R(g, 0.0, 0.0, W, H, "#000")
	staticNoise(g, 0.08)

func drawShot(g = null, name_ = null, t = null, p = null, _a4 = null, _a5 = null, _a6 = null, _a7 = null):
	(_or(_at(S, name_), S_black)).call(g, t, p)

func _init() -> void:
	_setup()

func _setup() -> void:
	lightning = 0.0
	player = null
	TH = {"apartment": {"wall": "#2b2230", "pat": "stripes", "pc": "#33283a", "trim": "#18111a", "floor": "#21180f", "fl": "#2b2015", "ceil": "#100b10"}, "office": {"wall": "#2c2920", "pat": "panels", "pc": "#24211a", "trim": "#18150f", "floor": "#1e1c19", "fl": "#282521", "ceil": "#100f0d"}, "bath": {"wall": "#1f2c2c", "pat": "tiles", "pc": "#283838", "trim": "#132020", "floor": "#162020", "fl": "#203030", "ceil": "#0b1212"}, "tower": {"wall": "#2a241e", "pat": "bricks", "pc": "#211b16", "trim": "#16120f", "floor": "#1d1814", "fl": "#2a221b", "ceil": "#0e0b09"}, "radio": {"wall": "#22232e", "pat": "foam", "pc": "#1a1b24", "trim": "#121219", "floor": "#1b1b20", "fl": "#24242b", "ceil": "#0c0c10"}, "freezer": {"wall": "#34414a", "pat": "tiles", "pc": "#3e4c56", "trim": "#202a30", "floor": "#262f35", "fl": "#303b42", "ceil": "#141a1e"}, "clinic": {"wall": "#2e2b29", "pat": "stripes", "pc": "#34302d", "trim": "#1b1918", "floor": "#221f1d", "fl": "#2c2926", "ceil": "#121110"}, "asylum": {"wall": "#28302a", "pat": "tiles", "pc": "#2f3830", "trim": "#161c17", "floor": "#1d211d", "fl": "#262c26", "ceil": "#0d100d"}, "cinema": {"wall": "#2c1214", "pat": "curtain", "pc": "#3a1619", "trim": "#160809", "floor": "#1a0f10", "fl": "#241416", "ceil": "#0c0506"}, "warehouse": {"wall": "#23201c", "pat": "bricks", "pc": "#1b1916", "trim": "#121110", "floor": "#1b1a18", "fl": "#252320", "ceil": "#0c0b0a"}, "water": {"wall": "#1b2523", "pat": "bricks", "pc": "#16201e", "trim": "#0f1514", "floor": "#151c1b", "fl": "#1d2625", "ceil": "#0a0e0d"}, "archive": {"wall": "#1c1715", "pat": "panels", "pc": "#161210", "trim": "#0e0b0a", "floor": "#171311", "fl": "#211b18", "ceil": "#080605"}, "mirror": {"wall": "#14141c", "pat": "none", "pc": "#1a1a24", "trim": "#0b0b10", "floor": "#111118", "fl": "#1b1b24", "ceil": "#060609"}, "void": {"wall": "#060606", "pat": "none", "pc": "#0a0a0a", "trim": "#030303", "floor": "#080808", "fl": "#0e0e0e", "ceil": "#020202"}, "memory": {"wall": "#4a3d2c", "pat": "panels", "pc": "#433727", "trim": "#2c2418", "floor": "#3a2f22", "fl": "#44382a", "ceil": "#231c13"}, "street": {"out": "city", "sky1": "#05060b", "sky2": "#151726", "ground": "#16161a", "gl": "#1f1f25"}, "forest": {"out": "trees", "sky1": "#030504", "sky2": "#0e1612", "ground": "#131611", "gl": "#1a1e17"}, "fair": {"out": "fair", "sky1": "#07050a", "sky2": "#1c1220", "ground": "#17141a", "gl": "#201c23"}, "lake": {"out": "lake", "sky1": "#04050a", "sky2": "#121a26", "ground": "#141512", "gl": "#1c1d19"}, "lakeside": {"out": "lakeside", "sky1": "#070912", "sky2": "#1c2438", "ground": "#0e160e", "gl": "#18241a"}, "dawn": {"out": "lake", "sky1": "#2a3046", "sky2": "#9a6a5a", "ground": "#2a2a24", "gl": "#33332c"}}
	MOONC = {}
	TREEC = {}
	NZ = null
	HMOON = {}
	CLOUDS = null
	LSKY = null
	LSG = null
	LHZ = 98.0
	GRAIN = null
	SC = {}
	ELIAS = {"coat": "#5a4a38", "coat2": "#433729", "hat": true, "skin": "#c49c84"}
	REYES = {"coat": "#2c3448", "coat2": "#212739", "female": true, "hair": "#140d0a", "skin": "#a77a5c"}
	HALLOWAY = {"coat": "#4a4a4c", "coat2": "#38383a", "white": true, "glasses": true, "tie": "#5a1c1c", "skin": "#cfae98", "long": false}
	CAPTAIN = {"coat": "#2b2b2e", "coat2": "#1f1f22", "hair": "#3a3a3a", "tie": "#203050", "skin": "#b08a74", "long": false}
	AMES = {"coat": "#c8c8c0", "coat2": "#a0a098", "hair": "#5a4030", "glasses": true, "skin": "#d4b098"}
	LOU = {"coat": "#5a3a2a", "coat2": "#442c20", "hair": "#6a5030", "skin": "#c8a088", "long": false, "tie": "#a08020"}
	COP = {"coat": "#1a2238", "coat2": "#121828", "hat": true, "skin": "#b8907a", "long": false}
	CLARA = {"coat": "#7a2020", "coat2": "#5a1616", "female": true, "hair": "#3a2414", "skin": "#e0c0a8", "long": false, "small": true}
	P = {}
	L = {}
	P["window"] = P_window
	L["window"] = L_window
	P["door"] = P_door
	P["arch"] = P_arch
	P["stairs"] = P_stairs
	P["desk"] = P_desk
	P["chair"] = P_chair
	P["bed"] = P_bed
	P["hbed"] = P_hbed
	P["tv"] = P_tv
	L["tv"] = L_tv
	P["lamp"] = P_lamp
	L["lamp"] = L_lamp
	P["bulb"] = P_bulb
	L["bulb"] = L_bulb
	P["flamp"] = P_flamp
	L["flamp"] = L_flamp
	P["shelf"] = P_shelf
	P["tapeshelf"] = P_tapeshelf
	P["cabinet"] = P_cabinet
	P["sofa"] = P_sofa
	P["fridge"] = P_fridge
	P["sink"] = P_sink
	P["tub"] = P_tub
	P["pool"] = P_pool
	L["pool"] = L_pool
	P["body"] = P_body
	P["blood"] = P_blood
	P["writing"] = P_writing
	P["chalk"] = P_chalk
	P["ptape"] = P_ptape
	P["crate"] = P_crate
	P["barrel"] = P_barrel
	P["pipes"] = P_pipes
	P["gear"] = P_gear
	P["clockface"] = P_clockface
	L["clockface"] = L_clockface
	P["console"] = P_console
	L["console"] = L_console
	P["mic"] = P_mic
	P["onair"] = P_onair
	L["onair"] = L_onair
	P["hook"] = P_hook
	P["icicles"] = P_icicles
	P["cabin"] = P_cabin
	L["cabin"] = L_cabin
	P["dock"] = P_dock
	P["water"] = P_water
	P["boat"] = P_boat
	P["ribbon"] = P_ribbon
	P["tree"] = P_tree
	P["carousel"] = P_carousel
	L["carousel"] = L_carousel
	P["mirror"] = P_mirror
	P["wheelchair"] = P_wheelchair
	P["projector"] = P_projector
	L["projector"] = L_projector
	P["screen"] = P_screen
	L["screen"] = L_screen
	P["seats"] = P_seats
	P["fire"] = P_fire
	L["fire"] = L_fire
	P["smoke"] = P_smoke
	P["tank"] = P_tank
	P["valve"] = P_valve
	P["monitors"] = P_monitors
	L["monitors"] = L_monitors
	P["car"] = P_car
	L["car"] = L_car
	P["streetlamp"] = P_streetlamp
	L["streetlamp"] = L_streetlamp
	P["booth"] = P_booth
	L["booth"] = L_booth
	P["fence"] = P_fence
	P["poster"] = P_poster
	P["frame"] = P_frame
	P["board"] = P_board
	P["switchbox"] = P_switchbox
	P["radio"] = P_radio
	P["table"] = P_table
	P["candle"] = P_candle
	L["candle"] = L_candle
	P["cassette"] = P_cassette
	P["item"] = P_item
	P["note"] = P_note
	P["keypad"] = P_keypad
	P["safe"] = P_safe
	P["hide"] = P_hide
	P["vent"] = P_vent
	P["cross"] = P_cross
	P["press"] = P_press
	P["clock"] = P_clock
	P["dollhouse"] = P_dollhouse
	P["lightrect"] = P_lightrect
	L["lightrect"] = L_lightrect
	SHW = {"bench": 36.0, "desk": 46.0, "sofa": 56.0, "bed": 58.0, "cabinet": 18.0, "shelf": 32.0, "fridge": 20.0, "barrel": 16.0, "tv": 22.0, "car": 76.0, "hbed": 48.0, "safe": 26.0, "hide": 24.0, "console": 52.0, "dollhouse": 24.0, "clock": 16.0, "booth": 26.0, "carousel": 104.0, "projector": 24.0, "lamp": 10.0, "sink": 20.0, "tub": 46.0, "chair": 12.0, "wheelchair": 14.0, "cabin": 64.0, "switchbox": 0.0}
	FACADE = {"street": "brick", "forest": "wood", "fair": "tent", "lake": "wood", "dawn": "wood"}
	L["moonglow"] = L_moonglow
	P["moonglow"] = P_moonglow
	P["lantern"] = P_lantern
	L["lantern"] = L_lantern
	P["bench"] = P_bench
	P["signpost"] = P_signpost
	S = {}
	S["black"] = S_black
	S["static"] = S_static
	S["rain_city"] = S_rain_city
	S["apartment_tv"] = S_apartment_tv
	S["car_night"] = S_car_night
	S["bathhouse"] = S_bathhouse
	S["precinct"] = S_precinct
	S["clinic"] = S_clinic
	S["clocktower"] = S_clocktower
	S["radio_tower"] = S_radio_tower
	S["freezer"] = S_freezer
	S["lake"] = S_lake
	S["lake_1971"] = S_lake_1971
	HC = null
	HG = null
	S["mud_hands"] = S_mud_hands
	S["carousel"] = S_carousel
	S["mirror_face"] = S_mirror_face
	S["asylum"] = S_asylum
	S["cinema_fire"] = S_cinema_fire
	S["reyes_apt"] = S_reyes_apt
	S["water_tank"] = S_water_tank
	S["monitors"] = S_monitors
	S["archive"] = S_archive
	S["dock_final"] = S_dock_final
	S["dawn"] = S_dawn
	S["killer_close"] = S_killer_close
	S["tape_closeup"] = S_tape_closeup
	S["eye"] = S_eye
	S["halloway_house"] = S_halloway_house
	S["interrogation"] = S_interrogation
	S["credits"] = S_credits

func _ready() -> void:
	Canvas.host = self
# ---------------- JS-semantics helpers used by the generated code ----------------
static func _or(a, b): return a if _truthy(a) else b
static func _and(a, b): return b if _truthy(a) else a
static func _truthy(a) -> bool:
	if a == null: return false
	match typeof(a):
		TYPE_BOOL: return a
		TYPE_INT, TYPE_FLOAT: return a != 0 and not is_nan(float(a))
		TYPE_STRING: return a != ""
	return true
static func _g(o, k):
	if o is Dictionary: return o.get(k)
	if o == null: return null
	return o.get(k)
static func _ix(i):
	if typeof(i) == TYPE_FLOAT: return int(i)
	return i
static func _assign(t, a = null, b = null):
	for src in [a, b]:
		if src is Dictionary:
			for k in src: t[k] = src[k]
	return t
static func _parse_int(s, base = 10.0):
	return float(String(s).hex_to_int()) if int(base) == 16 else float(String(s).to_int())
static func _add(a, b):
	if a is String or b is String: return _s(a) + _s(b)
	return _n(a) + _n(b)
static func _n(v):
	if typeof(v) == TYPE_BOOL: return 1 if v else 0
	if v == null: return NAN
	return v
static func _at(o, k):
	if o is Dictionary:
		# JS object keys are strings, so 10 and 10.0 are the same key; writes go through _ix
		if typeof(k) == TYPE_FLOAT and k == floorf(k): return o.get(int(k))
		return o.get(k)
	if o == null: return null
	if o is String:
		var i := int(k); return o[i] if i >= 0 and i < o.length() else null
	var j := int(k)
	if j < 0 or j >= o.size(): return null
	return o[j]
static func _slice(o, a, b = null):
	if o is String: return o.substr(int(a)) if b == null else o.substr(int(a), int(b) - int(a))
	return o.slice(int(a)) if b == null else o.slice(int(a), int(b))
static func _eq(a, b) -> bool:
	if typeof(a) == typeof(b): return a == b
	if (a is float or a is int) and (b is float or b is int): return a == b
	return false
static func _mapi(a, f):
	var r := []
	for i in a.size(): r.append(f.call(a[i], i))
	return r
static func _len(a): return a.length() if a is String else a.size()
static func _s(v) -> String:
	if typeof(v) == TYPE_FLOAT and v == floorf(v) and absf(v) < 1e15: return str(int(v))
	return str(v)
static func _fixed(v, n) -> String: return String.num(float(v), int(n))
static func _typeof(v) -> String:
	match typeof(v):
		TYPE_NIL: return "undefined"
		TYPE_INT, TYPE_FLOAT: return "number"
		TYPE_STRING: return "string"
		TYPE_BOOL: return "boolean"
		TYPE_CALLABLE: return "function"
	return "object"

