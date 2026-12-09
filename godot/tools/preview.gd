extends Node2D
## Dev tool: renders rooms / cutscene shots to PNG for comparison with the web build.
## godot --path godot res://tools/preview.tscn -- out=/tmp/x ch=0 room=apt cam=0 t=2   or  shot=mud_hands
var g: Ctx
var args := {}
var frame := 0
var data: Dictionary
var jobs: Array = []
var job := 0

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		var kv := a.split("=", true, 1); if kv.size() == 2: args[kv[0]] = kv[1]
	data = JSON.parse_string(FileAccess.get_file_as_string("res://data/chapters.json"))
	for k in data.people: Art.set(k, data.people[k])
	g = Ctx.new(get_canvas_item())
	if args.has("list"):
		for line in FileAccess.get_file_as_string(args.list).split("\n"):
			if line.strip_edges() != "": jobs.append(line.split(" "))

func _process(_d: float) -> void:
	frame += 1
	if not jobs.is_empty():
		var j: Array = jobs[job]
		if j[0] == "shot": args.shot = j[1]; args.erase("room")
		else: args.erase("shot"); args.ch = j[0]; args.room = j[1]; args.cam = j[2]
		args.out = args.dir + "/" + "_".join(j) + ".png"
	var t := float(args.get("t", "2"))
	g.begin()
	if args.has("shot"):
		Art.drawShot(g, args.shot, t, null)
	else:
		var ch: Dictionary = data.chapters[int(args.get("ch", "0"))]
		var room: Dictionary = ch.rooms[args.get("room", ch.start.room)]
		var cam := float(args.get("cam", "0"))
		Art.drawRoomBG(g, room, cam, t)
		g.save(); g.translate(-cam, 0)
		var fstyle = Art.FACADE.get(room.theme) if Art.FACADE else null
		for o in room.get("objs", []):
			if o.get("k") == "door" and fstyle and not (o.get("facade") is bool and o.get("facade") == false): Art.facade(g, o, o.get("facade", fstyle), t)
		for pr in room.get("props", []):
			if not pr.get("fg"): Art.propShadow(g, pr); Art.drawProp(g, pr, t)
		for o in room.get("objs", []):
			if o.get("k"): Art.propShadow(g, o); Art.drawProp(g, o, t)
			if o.get("npc"):
				var nx: float = o.x + o.get("w", 16) / 2.0
				if o.npc == "CLARA": Art.child(g, nx, Art.FLOOR, {"drip": true}, t)
				elif o.npc == "KILLER": Art.killer(g, nx, Art.FLOOR, t, {"dir": o.get("dir", -1)})
				else:
					var pp: Dictionary = (Art.get(o.npc) if Art.get(o.npc) else {}).duplicate(); pp.dir = o.get("dir", -1); Art.person(g, nx, Art.FLOOR, pp, t)
		var el: Dictionary = Art.ELIAS.duplicate(); el.dir = 1; el.frame = 0
		Art.person(g, cam + float(args.get("px", "120")), Art.FLOOR, el, t)
		for pr in room.get("props", []):
			if pr.get("fg"): Art.drawProp(g, pr, t)
		g.restore()
	if frame == 4:
		get_viewport().get_texture().get_image().save_png(args.get("out", "/tmp/preview.png"))
		if jobs.is_empty() or job == jobs.size() - 1: get_tree().quit()
		else: job += 1; frame = 0
