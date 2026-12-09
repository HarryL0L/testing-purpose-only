extends Node2D
## Dev tool: times Art.drawRoomBG for every room and drawShot for every shot.
var g: Ctx
func _ready() -> void:
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://data/chapters.json"))
	for k in data.people: Art.set(k, data.people[k])
	g = Ctx.new(get_canvas_item())
	var res: Array = []
	for ci in data.chapters.size():
		var ch: Dictionary = data.chapters[ci]
		for rid in ch.rooms:
			var rm: Dictionary = ch.rooms[rid]
			g.begin(); Art.drawRoomBG(g, rm, 40.0, 2.0)
			var t0 := Time.get_ticks_usec()
			for i in 10: g.begin(); Art.drawRoomBG(g, rm, 40.0 + i, 2.0 + i * 0.016)
			res.append([(Time.get_ticks_usec() - t0) / 10000.0, "room %d %s %s" % [ci, rid, rm.theme]])
	for s in Art.S:
		g.begin(); var w0 := Time.get_ticks_usec(); Art.drawShot(g, s, 2.0, null); var warm := Time.get_ticks_usec() - w0
		if warm > 50000: print("first-draw %s %.0f ms" % [s, warm / 1000.0])
		var t0 := Time.get_ticks_usec()
		for i in 10: g.begin(); Art.drawShot(g, s, 2.0 + i * 0.016, null)
		res.append([(Time.get_ticks_usec() - t0) / 10000.0, "shot " + s])
	res.sort_custom(func(a, b): return a[0] > b[0])
	for r in res.slice(0, 30): print("%.2f ms  %s" % r)
	get_tree().quit()
