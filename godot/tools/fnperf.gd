extends Node2D
var g: Ctx
func _tm(name: String, f: Callable) -> void:
	f.call(); var t0 := Time.get_ticks_usec()
	for i in 20: g.begin(); f.call()
	print("%.3f ms  %s" % [(Time.get_ticks_usec() - t0) / 20000.0, name])
func _ready() -> void:
	g = Ctx.new(get_canvas_item())
	var A = Art
	_tm("lakeSky", func(): A.lakeSky(g, 100.0, 2.0))
	var c := Canvas.new(); c.width = 320; c.height = 100; var cg := c.getContext()
	_tm("lakeSky->canvas", func(): A.lakeSky(cg, 100.0, 2.0))
	_tm("city lights", func(): A.city(g, 50.0, 140.0, "#1a1e2a", 3.0, true, 2.0))
	_tm("city nolights", func(): A.city(g, 50.0, 140.0, "#1a1e2a", 3.0, false, 2.0))
	_tm("trees", func(): A.trees(g, 10.0, 100.0, "#06080c", 91.0, 0.36))
	_tm("rain90", func(): A.rain(g, 2.0, 90.0, 0.22))
	_tm("100 R", func(): for i in 100: A.R(g, i, 10.0, 2.0, 3.0, "#3a4250"))
	_tm("100 fillRect", func(): for i in 100: g.fillRect(i, 10.0, 2.0, 3.0))
	_tm("100 hash", func(): for i in 100: A.hash_(i * 1.0))
	_tm("100 quad strokes", func():
		for i in 100: g.beginPath(); g.moveTo(i, 140); g.quadraticCurveTo(i + 1, 135, i + 2, 130); g.stroke())
	_tm("100 ellipse fills", func():
		for i in 100: A.E(g, i, 100.0, 3.0, 2.0, "#334455"))
	_tm("100 drawImage", func(): for i in 100: g.drawImage(c, 0.0, i, 320.0, 1.0, 0.0, i, 320.0, 1.0))
	_tm("hills fill", func():
		g.fillStyle = "#0a0d14"; g.beginPath(); g.moveTo(0.0, 100.0)
		for x in range(0, 321, 6): g.lineTo(x, 90.0 - sin(x * 0.018) * 7.0 - sin(x * 0.051) * 3.0)
		g.lineTo(320.0, 100.0); g.fill())
	_tm("40 stars", func():
		for i in 40: A.R(g, A.hash_(i * 3.7) * 300.0, A.hash_(i * 5.1) * 60.0, 1.0, 1.0, "rgba(210,215,230," + A._s(0.25) + A._s(A.hash_(i) * 0.5) + ")"))
	_tm("sky", func(): A.sky(g, "#070912", "#1c2438", 0.0, 100.0))
	_tm("moon+sprite", func(): g.drawImage(A.halfMoonSprite(10.0), 230.0, 20.0))
	_tm("clouds", func():
		for i in 6: g.drawImage(A.CLOUDS[i % 5], 10.0 * i, 20.0))
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://data/chapters.json"))
	var rm: Dictionary = data.chapters[1].rooms.street
	var el: Dictionary = A.ELIAS.duplicate(); el.dir = 1.0; el.frame = 1; el.moving = true; el.light = true
	_tm("person ELIAS", func(): A.person(g, 100.0, 150.0, el, 2.0))
	_tm("killer", func(): A.killer(g, 100.0, 150.0, 2.0, {"dir": 1.0, "jitter": true}))
	for o in rm.objs:
		if o.get("k") == "door": _tm("facade", func(): A.facade(g, o, "brick", 2.0))
	for pr in rm.props + rm.objs:
		if pr.get("k"): _tm("prop " + pr.k, func(): A.propShadow(g, pr); A.drawProp(g, pr, 2.0))
	get_tree().quit()
