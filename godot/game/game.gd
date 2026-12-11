extends Node
## THE GREYWATER TAPES: engine (rooms, scripting, puzzles, menus, killer AI, lighting, VHS post-processing).
## Port of the web build's engine.js. Story data comes from data/chapters.json; all art is drawn
## by the Art autoload through Ctx. Scripts are coroutines: an aborted script returns ABORT.

const W := 320.0
const H := 180.0
const FLOOR := 150.0

class Waiter:
	extends RefCounted
	signal done(v)

var ABORT := RefCounted.new()

# ---------------- state ----------------
var mode := "boot"
var t := 0.0
var gen := 0
var flags := {}
var inv: Array = []
var obj := ""
var objT := 0.0
var pl := {"x": 60.0, "dir": 1.0, "frame": 0, "ft": 0.0, "moving": false, "hidden": false, "run": false, "torch": true}
var cam := 0.0
var room: Variant = null
var roomId := ""
var ch: Variant = null
var chIdx := 0
var killer: Variant = null
var shot: Variant = null
var shotP: Variant = null
var shotT := 0.0
var dlg: Variant = null
var choice: Variant = null
var puz: Variant = null
var card: Variant = null
var paper: Variant = null
var fade := 0.0
var fade_target := 0.0
var fade_spd := 2.0
var fade_res: Waiter = null
var flick := 0.0
var shake := 0.0
var glitch := 0.0
var running := 0
var chase: Variant = null
var timers: Array = []
var roomTitle := 0.0
var darkOv: Variant = null
var sv := {"unlocked": 1, "music": true, "fx": true}
var menu: Variant = null
var toast_msg := ""
var toastT := 0.0
var cp: Variant = null
var ti := {"idx": 0, "page": "main", "sel": 0, "opts": []}
var deadT := 0.0
var deadMsg := ""
var credT := 0.0
var credEnding := ""
var CHAPTERS: Array = []
var _pending: Array = []   # resolved waiters, delivered after the frame (like JS microtasks)

# ---------------- co-op (see net/net.gd; host-authoritative) ----------------
var coop := false          # a co-op chapter is running on this device
var peers := {}            # pid -> {"room","x","rx","dir","moving","frame","hidden","run"} for the other players
var busy := {}             # host: pid -> scripts locking that player
var ovl := {}              # host: pid -> overlays open on that player's screen
var reqs := {}             # host: req -> {"w", "pid", "kind"} waiting for a player's answer
var next_req := 1
var net_lock := false      # client: host says a script is running for me
var _net_t := 0.0
var _world_last := ""
var _act_cd := 0.0
var clue: Variant = null   # split puzzle: the hint shown to the partner
var waiting_msg := ""
var lobby_msg := ""
var name_edit: LineEdit = null
var active_puz := {}      # puzzle key -> pid of the player who has it open
var shared_runs := 0      # story moments in progress: everyone watches, nobody walks

# ---------------- display ----------------
var g: Ctx      # the 320x180 game image
var lg: Ctx     # light mask
var ui: Ctx     # text and panels, drawn at screen resolution
var world_vp: SubViewport
var mask_vp: SubViewport
var bloom_vp: SubViewport
var screen: Node2D
var clipper: Control   # the visible picture: full 320x180, or a 240x180 window in 4:3 mode
var post: ColorRect
var over: ColorRect
var uinode: Node2D
var hits: Array = []   # tappable menu rows drawn this frame: [Rect2 in UI space, Callable that selects the row]
var vm := 0            # view: 0 wide, 1 4:3 cropped world, 2 4:3 whole frame scaled to fit (title, cutscenes)
var post_mat: ShaderMaterial
var over_mat: ShaderMaterial
var dark_mat: ShaderMaterial
var refl_mat: ShaderMaterial
var touch: Node2D
var fr: Font
var fb: Font
var fs: Font      # menus use a plain sans for legibility
var fsb: Font
var sans := false
var q := 4.0    # screen pixels per game pixel, for crisp text
var _glyph := {}

# ---------------- input ----------------
var IN := {"l": 0, "r": 0, "u": 0, "d": 0, "a": 0, "b": 0, "p": 0, "f": 0}
var PREV := {}
var KEYS := {}
var rep := {}
var pulse := {}
const KM := {KEY_LEFT: "l", KEY_A: "l", KEY_RIGHT: "r", KEY_D: "r", KEY_UP: "u", KEY_W: "u", KEY_DOWN: "d", KEY_S: "d",
	KEY_Z: "a", KEY_ENTER: "a", KEY_KP_ENTER: "a", KEY_SPACE: "a", KEY_E: "a", KEY_X: "b", KEY_SHIFT: "b", KEY_ESCAPE: "p", KEY_P: "p", KEY_F: "f", KEY_T: "f"}

func _ready() -> void:
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://data/chapters.json"))
	CHAPTERS = data.chapters
	for k in data.people: Art.set(k, data.people[k])
	get_tree().set_auto_accept_quit(false)
	fr = load("res://fonts/LiberationMono-Regular.ttf"); fb = load("res://fonts/LiberationMono-Bold.ttf")
	fs = load("res://fonts/LiberationSans-Regular.ttf"); fsb = load("res://fonts/LiberationSans-Bold.ttf")
	_build_display()
	touch = preload("res://ui/touch.gd").new()
	touch.tap_allowed = _tap
	touch.on_touch = func() -> void: Sound.init()
	add_child(touch)
	load_save()
	touch.apply(sv.get("ctl", {})); touch.on_edit_done = _save_ctl
	apply_sound()
	to_title()
	for a in OS.get_cmdline_user_args():
		var kv := a.split("=", true, 1)
		if kv.size() == 2: dbg[kv[0]] = kv[1]
	if dbg.has("off"):
		for o in dbg.off.split(","): dbg_off[o] = true
	if dbg.has("touch"): touch.visible = true
	if dbg.has("screen"): sv.screen = dbg.screen; _layout()
	if OS.has_feature("mobile") or sv.has("full"): apply_fullscreen()
	if dbg.has("ch") and not dbg.has("host"): debug_goto(int(dbg.ch), dbg.get("room", ""), float(dbg.get("x", "60")))
	if dbg.has("run") and not dbg.has("host"): run_safe(JSON.parse_string(FileAccess.get_file_as_string(dbg.run)))
	_coop_ready()

## Test host (godot -- host=NAME wait=3 [ch=6 room=freezer x=60 | story=0]): starts once everyone joined.
func _host_start_debug() -> void:
	coop = true; peers = {}
	for pid in Net.pids():
		if pid != me(): place_peer(pid, "", 0.0, 1.0, false)
	if dbg.has("story"): start_chapter(int(dbg.story))
	else: debug_goto(int(dbg.get("ch", "0")), dbg.get("room", ""), float(dbg.get("x", "60")))
	if dbg.has("run"):
		var pid := me()
		for q2 in Net.pids():
			if Net.name_of(q2) == str(dbg.get("runas", "")): pid = q2
		await sleep(float(dbg.get("runat", "0.5")))
		if dbg.has("run2"): run_safe(JSON.parse_string(FileAccess.get_file_as_string(dbg.run2)), {"pid": me(), "shared": false}); await sleep(0.4)
		run_safe(JSON.parse_string(FileAccess.get_file_as_string(dbg.run)), {"pid": pid, "shared": false})

## Dev capture: godot -- cap=/tmp/x.png frames=30 [ch=0 room=apt x=60] [keys=r:10-40,a:50]
var dbg := {}
var dbg_off := {}
var _perf: Array = []
var _frame := 0
func _debug_tick() -> void:
	_frame += 1
	if dbg.has("host") and not dbg.has("_started") and Net.roster.size() >= int(dbg.get("wait", "1")):
		dbg._started = true; _host_start_debug()
	if dbg.has("rel") and not dbg.has("_f0"):   # co-op tests: count frames from entering the game
		if mode != "game": return
		dbg._f0 = _frame
	var fr0: int = _frame - int(dbg.get("_f0", 0))
	if dbg.has("keys"):
		for k in IN: KEYS[k] = 0
		for spec in dbg.keys.split(","):
			var kv: PackedStringArray = spec.split(":"); var rg: PackedStringArray = kv[1].split("-")
			var a := int(rg[0]); var b := int(rg[1]) if rg.size() > 1 else a
			if fr0 >= a and fr0 <= b: KEYS[kv[0]] = 1
	if dbg.has("tch"):   # simulated finger: tch=WX:WY:from-to (window pixels)
		for spec in dbg.tch.split(","):
			var kv: PackedStringArray = spec.split(":"); var rg: PackedStringArray = kv[2].split("-")
			if kv.size() >= 5 and fr0 > int(rg[0]) and fr0 < int(rg[1]):   # x:y:a-b:x2:y2 drags there
				var f := float(fr0 - int(rg[0])) / (int(rg[1]) - int(rg[0]))
				var dv := InputEventScreenDrag.new(); dv.index = 0
				dv.position = Vector2(float(kv[0]), float(kv[1])).lerp(Vector2(float(kv[3]), float(kv[4])), f); Input.parse_input_event(dv)
			if fr0 == int(rg[0]) or fr0 == int(rg[1]):
				var ev := InputEventScreenTouch.new(); ev.index = 0; ev.pressed = fr0 == int(rg[0])
				ev.position = Vector2(float(kv[3]), float(kv[4])) if kv.size() >= 5 and not ev.pressed else Vector2(float(kv[0]), float(kv[1]))
				Input.parse_input_event(ev)
	if dbg.has("shots"):   # extra captures: shots=120,240 -> cap_120.png ...
		for f in dbg.shots.split(","):
			if fr0 == int(f):
				await RenderingServer.frame_post_draw
				get_viewport().get_texture().get_image().save_png(str(dbg.cap).replace(".png", "_%s.png" % f))
	if dbg.has("cap") and fr0 == int(dbg.get("frames", "30")):
		var pv := {}
		for pid in peers: pv[pid] = [peers[pid].room, snappedf(float(peers[pid].x), 0.1), peers[pid].hidden]
		print("STATE me=%d room=%s x=%.1f mode=%s peers=%s killer=%s running=%d shared=%d busy=%s shot=%s dlg=%s q=%d" % [me(), roomId, pl.x, mode, pv, killer, running, shared_runs, busy, shot, dlg != null, ovq.size()])
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png(dbg.cap); get_tree().quit()

func _build_display() -> void:
	# viewports nest so the inner ones render first: mask -> world -> bloom -> screen
	bloom_vp = _vp(Vector2i(80, 45)); add_child(bloom_vp)
	world_vp = _vp(Vector2i(320, 180)); bloom_vp.add_child(world_vp)
	mask_vp = _vp(Vector2i(320, 180)); mask_vp.transparent_bg = false; world_vp.add_child(mask_vp)
	var wroot := Node2D.new(); world_vp.add_child(wroot); g = Ctx.new(wroot.get_canvas_item())
	var mroot := Node2D.new(); mask_vp.add_child(mroot); lg = Ctx.new(mroot.get_canvas_item())
	dark_mat = Shaders.material(Shaders.DARK); Ctx.register("dark", dark_mat)
	refl_mat = Shaders.material(REFL_SHADER); Ctx.register("refl", refl_mat)
	var bsrc := ColorRect.new(); bsrc.size = Vector2(80, 45)
	var bm := Shaders.material(Shaders.BLOOM_SRC); bm.set_shader_parameter("src", world_vp.get_texture()); bsrc.material = bm
	bloom_vp.add_child(bsrc)
	screen = Node2D.new(); add_child(screen)
	clipper = Control.new(); clipper.clip_contents = true; clipper.size = Vector2(W, H); clipper.mouse_filter = Control.MOUSE_FILTER_IGNORE; screen.add_child(clipper)
	post = ColorRect.new(); post.size = Vector2(W, H); post.mouse_filter = Control.MOUSE_FILTER_IGNORE
	post_mat = Shaders.material(Shaders.POST)
	post_mat.set_shader_parameter("frame_tex", world_vp.get_texture())
	post_mat.set_shader_parameter("bloom_tex", bloom_vp.get_texture())
	post.material = post_mat; clipper.add_child(post)
	uinode = Node2D.new(); screen.add_child(uinode); ui = Ctx.new(uinode.get_canvas_item()); ui.text_baseline = "top"
	over = ColorRect.new(); over.size = Vector2(W, H); over.mouse_filter = Control.MOUSE_FILTER_IGNORE
	over_mat = Shaders.material(Shaders.OVERLAY); over.material = over_mat; clipper.add_child(over)
	get_viewport().size_changed.connect(_layout); _layout()

func _vp(sz: Vector2i) -> SubViewport:
	var v := SubViewport.new(); v.size = sz; v.disable_3d = true; v.transparent_bg = false
	v.canvas_item_default_texture_filter = Viewport.DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST
	v.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	return v

func _layout() -> void:
	var vs := get_viewport().get_visible_rect().size
	screen.position = ((vs - Vector2(W, H)) / 2.0).floor()
	q = maxf(1.0, get_viewport().get_final_transform().get_scale().y * (0.75 if narrow() else 1.0))
	wrap_cache.clear()

# ---------------- tapping menu rows ----------------
## A finger landed on the screen (viewport units). Tapping a menu row selects it and presses A;
## tapping elsewhere presses A only where that has always meant "continue".
func _tap(pos: Vector2) -> bool:
	var p := (pos - screen.position - uinode.position) / uinode.scale   # pos is in viewport units
	for h in hits:
		if (h[0] as Rect2).has_point(p): var r = (h[1] as Callable).call(); Sound.sfx("select"); return r != false   # a row can just select
	if mode == "game" and menu and menu.page in ["inv", "obj"]: return true   # evidence / objective: tap to go back
	return dlg != null or paper != null or card != null or (mode == "title" and hits.is_empty() and ti.get("edit", "") == "")
## Menu look: solid dark panel with a warm border; the chosen row sits on a red bar.
func panel(x: float, y: float, w: float, h: float) -> void:
	box(x, y, w, h, "rgba(12,8,8,0.95)", "#7a3a2c"); box(x + 1.5, y + 1.5, w - 3, h - 3, null, "#2e1c18")
func row(label: String, x: float, y: float, w: float, sp: float, sel: bool, sz: float, f: Callable) -> void:
	_hit(x, y, w, sp, f)
	if sel: box(x - 3, y - 1, w + 2, sp - 1, "#6e1712"); box(x - 3, y - 1, 1.5, sp - 1, "#ff5a3c")
	T(label, x + 2, y + (sp - 1 - sz * 1.15) / 2.0 - 0.5, sz, "#fff6ec" if sel else "#cdbfb2", "left", sel)
const HINT_COL := "#a89888"
func _hit(x: float, y: float, w: float, h: float, f: Callable) -> void: hits.append([Rect2(x - 4, y - 2, w + 8, h), f])

# ---------------- settings ----------------
func narrow() -> bool: return sv.get("screen", "wide") == "4:3"
## Picks how the 320x180 frame reaches the screen this frame (see vm).
func apply_view() -> void:
	var v := 0
	if narrow(): v = 1   # 4:3 always fills the full height; the sides of the 16:9 picture are cut off
	if v == vm: return
	vm = v
	clipper.position = Vector2(40, 0) if v else Vector2.ZERO; clipper.size = Vector2(240, H) if v else Vector2(W, H)
	post.position = Vector2(-40, 0) if v == 1 else (Vector2(0, 22.5) if v == 2 else Vector2.ZERO)
	post.scale = Vector2(0.75, 0.75) if v == 2 else Vector2.ONE
	over.size = clipper.size
	uinode.position = Vector2(40, 22.5) if v else Vector2.ZERO; uinode.scale = Vector2(0.75, 0.75) if v else Vector2.ONE
## World-frame position -> UI position (they differ only while the 4:3 window crops the world).
func ux(x: float) -> float: return (x - 40.0) / 0.75 if vm == 1 else x
func uy(y: float) -> float: return (y - 22.5) / 0.75 if vm == 1 else y
func apply_fullscreen() -> void:
	if dbg.has("cap"): return
	DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_FULLSCREEN if sv.get("full", true) else DisplayServer.WINDOW_MODE_WINDOWED)
func apply_sound() -> void: Sound.set_vol(0.55 if sv.music else 0.0, 0.8 if sv.get("sfx", true) else 0.0)
func _onoff(k: String) -> String: return "ON" if sv.get(k, true) else "OFF"
const CTL_SIZES := [0.8, 1.0, 1.2, 1.45]
const CTL_SIZE_N := ["SMALL", "MEDIUM", "LARGE", "HUGE"]
const CTL_ALPHAS := [0.3, 0.55, 0.85, 1.0]
const CTL_ALPHA_N := ["FAINT", "LOW", "NORMAL", "SOLID"]
func _nearest(arr: Array, v: float) -> int:
	var bi := 0
	for i in arr.size():
		if absf(float(arr[i]) - v) < absf(float(arr[bi]) - v): bi = i
	return bi
## Rows of a settings list: [label, id]. sub "" is the main list, "ctl" the controls list.
func settings_opts(sub: String) -> Array:
	if sub == "ctl":
		var c: Dictionary = touch.cfg
		var o := [["BUTTON SIZE: " + CTL_SIZE_N[_nearest(CTL_SIZES, c.size)], "size"], ["BUTTON OPACITY: " + CTL_ALPHA_N[_nearest(CTL_ALPHAS, c.alpha)], "alpha"],
			["LAYOUT: " + ("LEFT-HANDED" if c.swap else "RIGHT-HANDED"), "swap"], ["VIBRATION: " + ("ON" if c.haptic else "OFF"), "haptic"]]
		if touch.visible or dbg.has("touch"): o.append(["MOVE BUTTONS…", "move"])
		o.append_array([["RESET CONTROLS", "reset"], ["BACK", "back"]])
		return o
	return [["FULLSCREEN: " + _onoff("full"), "full"], ["SCREEN: " + ("4:3  CLASSIC" if narrow() else "16:9  WIDE"), "screen"], ["MUSIC: " + _onoff("music"), "music"],
		["SOUND EFFECTS: " + _onoff("sfx"), "sfx"], ["VHS FILTER: " + _onoff("fx"), "fx"], ["CONTROLS ›", "ctl"], ["BACK", "back"]]
func _save_ctl() -> void: sv.ctl = touch.cfg.duplicate(true); write_save()
## Acts on row id (dir: +1 for A / right, -1 for left). Returns true when backing out of settings.
func settings_pick(st: Dictionary, k: String, id: String, dir: int) -> bool:
	var c: Dictionary = touch.cfg
	match id:
		"full": sv.full = not sv.get("full", true); apply_fullscreen()
		"screen": sv.screen = "wide" if narrow() else "4:3"; _layout(); vm = -1
		"music": sv.music = not sv.music; apply_sound()
		"sfx": sv.sfx = not sv.get("sfx", true); apply_sound()
		"fx": sv.fx = not sv.get("fx", true)
		"size": c.size = CTL_SIZES[posmod(_nearest(CTL_SIZES, c.size) + dir, CTL_SIZES.size())]; touch.queue_redraw(); _save_ctl()
		"alpha": c.alpha = CTL_ALPHAS[posmod(_nearest(CTL_ALPHAS, c.alpha) + dir, CTL_ALPHAS.size())]; touch.queue_redraw(); _save_ctl()
		"swap": c.swap = not c.swap; c.pos = {}; touch.queue_redraw(); _save_ctl()
		"haptic": c.haptic = not c.haptic; _save_ctl()
		"move": touch.start_edit()
		"reset": touch.apply({}); _save_ctl()
		"ctl": st.sub = "ctl"; st[k] = 0; Sound.sfx("confirm"); return false
		"back":
			if st.get("sub", "") == "": return true
			st.sub = ""; st[k] = 5; Sound.sfx("select"); return false
	write_save(); Sound.sfx("confirm"); return false
## Shared settings list (title and pause menu). Returns true when the player backs out.
func update_settings(st: Dictionary, k: String, dt: float) -> bool:
	var sub: String = st.get("sub", ""); var o := settings_opts(sub); var n := o.size()
	st[k] = clampi(int(st[k]), 0, n - 1)
	if repeat("u", dt): st[k] = (int(st[k]) + n - 1) % n; Sound.sfx("select")
	if repeat("d", dt): st[k] = (int(st[k]) + 1) % n; Sound.sfx("select")
	var id: String = o[int(st[k])][1]
	if pressed("b"): id = "back"
	elif pressed("a"): pass
	elif (pressed("l") or pressed("r")) and not id in ["move", "reset", "ctl", "back"]: pass
	else: return false
	return settings_pick(st, k, id, -1 if pressed("l") else 1)
func draw_settings(x: float, y: float, st: Dictionary, k: String, sp: float) -> void:
	var o := settings_opts(st.get("sub", "")); var sel: int = st[k]
	for i in o.size(): row(o[i][0], x, y + i * sp, 224, sp, i == sel, 7, func() -> void: st[k] = i)
func settings_title(st: Dictionary) -> String: return "SETTINGS · CONTROLS" if st.get("sub", "") == "ctl" else "SETTINGS"

# ---------------- save ----------------
func load_save() -> void:
	if FileAccess.file_exists("user://save.json"):
		var d = JSON.parse_string(FileAccess.get_file_as_string("user://save.json"))
		if d is Dictionary: sv.merge(d, true)
	sv.unlocked = int(sv.unlocked)
	if sv.has("last"): sv.last = int(sv.last)
func write_save() -> void:
	var f := FileAccess.open("user://save.json", FileAccess.WRITE)
	if f: f.store_string(JSON.stringify(sv))

# ---------------- input ----------------
func _unhandled_input(e: InputEvent) -> void:
	if e is InputEventKey and not e.echo:
		var k = KM.get(e.keycode)
		if k: KEYS[k] = 1 if e.pressed else 0; Sound.init()

func _notification(what: int) -> void:
	match what:
		NOTIFICATION_WM_CLOSE_REQUEST: get_tree().quit()
		NOTIFICATION_WM_GO_BACK_REQUEST:   # Android back
			if mode == "title" and ti.page == "main": get_tree().quit()
			elif mode == "game" and menu == null and puz == null: pulse.p = 2
			else: pulse.b = 2
		NOTIFICATION_APPLICATION_PAUSED, NOTIFICATION_APPLICATION_FOCUS_OUT:
			Sound.suspend(true)
			if mode == "game" and menu == null: open_menu()
		NOTIFICATION_APPLICATION_RESUMED, NOTIFICATION_APPLICATION_FOCUS_IN:
			Sound.suspend(false)

func poll_input() -> void:
	for k in IN: PREV[k] = IN[k]
	for k in IN:
		var pz: int = pulse.get(k, 0)
		IN[k] = 1 if (KEYS.get(k, 0) or touch.state[k] or pz > 0) else 0
		if pz > 0: pulse[k] = pz - 1
	if touch.state.tap: IN.a = 1
func pressed(k: String) -> bool: return IN[k] == 1 and PREV.get(k, 0) == 0
func repeat(k: String, dt: float) -> bool:
	if not IN[k]: rep[k] = 0.0; return false
	if not PREV.get(k, 0): rep[k] = 0.35; return true
	rep[k] -= dt
	if rep[k] <= 0: rep[k] = 0.07; return true
	return false

# ---------------- JS-like helpers ----------------
static func _t(v) -> bool:
	if v == null: return false
	match typeof(v):
		TYPE_BOOL: return v
		TYPE_INT, TYPE_FLOAT: return v != 0
		TYPE_STRING, TYPE_STRING_NAME: return v != ""
	return true
static func _eq(a, b) -> bool:
	if typeof(a) == typeof(b): return a == b
	if (a is float or a is int) and (b is float or b is int): return a == b
	return false
static func _arr(v) -> Array: return v if v is Array else [v]
static func _num(v, d: float) -> float: return float(v) if _t(v) else d
func _h(n) -> float: return float(Art.hash_(n))
func _rw() -> float: return float(room.get("w", W)) if room else W

func resolve(w: Waiter, v: Variant = null) -> void:
	if w: _pending.append([w, v])
func _flush() -> void:
	var guard := 0
	while not _pending.is_empty() and guard < 64:
		var p: Array = _pending.pop_front(); (p[0] as Waiter).done.emit(p[1]); guard += 1

# ---------------- text ----------------
const SUBST := {"▶": "►", "◀": "◄"}
func _txt(s: String) -> String:
	for c in SUBST:
		if s.contains(c):
			if not _glyph.has(c): _glyph[c] = fr.has_char(c.unicode_at(0))
			if not _glyph[c]: s = s.replace(c, SUBST[c])
	return s
func T(s: String, x: float, y: float, sz: float, col: Variant = "#ddd", align := "left", bold := false) -> void:
	s = _txt(s)
	ui.font = (fsb if bold else fs) if sans else (fb if bold else fr); ui.font_size = maxi(1, roundi(sz * q)); ui.text_align = align
	ui.save(); ui.translate(x + 0.5, y + 0.5); ui.scale(1.0 / q, 1.0 / q); ui.fillStyle = Color(0, 0, 0, 0.8); ui.fillText(s, 0, 0); ui.restore()
	ui.save(); ui.translate(x, y); ui.scale(1.0 / q, 1.0 / q); ui.fillStyle = col if col != null else "#ddd"; ui.fillText(s, 0, 0); ui.restore()
func box(x: float, y: float, w: float, h: float, fill: Variant, stroke: Variant = null) -> void:
	if vm == 1 and x == 0 and y == 0 and w == W and h == H: x = -60; y = -40; w = W + 120; h = H + 80
	if fill != null: ui.fillStyle = fill; ui.fillRect(x, y, w, h)
	if stroke != null:
		ui.strokeStyle = stroke; ui.line_width = maxf(1.0 / q, 0.5); ui.strokeRect(x, y, w, h)
var wrap_cache := {}
func wrapt(s: String, max_w: float, sz: float) -> Array:
	var key := "%s|%s|%s|%s" % [s, max_w, sz, sans]
	if wrap_cache.has(key): return wrap_cache[key]
	var px := maxi(1, roundi(sz * q)); var out: Array = []
	for para in s.split("\n"):
		var line := ""
		for w in para.split(" "):
			var test := line + " " + w if line != "" else w
			if (fs if sans else fr).get_string_size(test, HORIZONTAL_ALIGNMENT_LEFT, -1, px).x > max_w * q and line != "": out.append(line); line = w
			else: line = test
		out.append(line)
	wrap_cache[key] = out
	return out

# ---------------- scripting ----------------
func sleep(sec: float) -> void:
	var w := Waiter.new(); timers.append({"t": sec, "w": w, "gen": gen})
	await w.done
func has(f) -> bool:
	if not _t(f): return true
	if f is Array:
		for x in f:
			if not has(x): return false
		return true
	var s := str(f)
	if s.begins_with("!"): return not has(s.substr(1))
	if _t(flags.get(s)): return true
	for i in inv:
		if _eq(i.get("id"), s): return true
	return false
func say(who, text, ctx = null) -> void:
	await show(ctx, "say", {"who": who, "text": str(text)})
func fade_to(v: float, dur = null) -> void:
	var w := Waiter.new(); fade_target = v; fade_spd = 1.0 / _num(dur, 0.6)
	if fade_res: resolve(fade_res)
	fade_res = w
	await w.done

## Script context: which player triggered it (pid) and whether it is a story moment everyone sees (shared).
func me() -> int: return Net.my_id if coop else 1
func host_side() -> bool: return not coop or Net.is_host
func _ctx(ctx) -> Dictionary: return ctx if ctx is Dictionary else {"pid": me(), "shared": true}
func aff(ctx) -> Array:
	if not coop: return [1]
	var c := _ctx(ctx)
	return Net.pids() if c.shared else [int(c.pid)]
## A script stays on its player's screen until it reaches a story moment (cutscene, title card,
## chapter end, scripted room change); from there on everyone sees it.
func _escalates(c: Dictionary, ctx: Dictionary) -> bool:
	return (c.has("shot") and c.shot != null) or _t(c.get("card")) or _t(c.get("end")) or (_t(c.get("goto")) and not ctx.get("door", false))
func sub_ctx(pid: int, _cmds = null, parent = null) -> Dictionary:
	return {"pid": pid, "shared": parent != null and bool(_ctx(parent).shared)}
func locked_all() -> bool: return shared_runs > 0

func run(cmds, ctx = null) -> Variant:
	if not _t(cmds): return null
	ctx = _ctx(ctx)
	var root: bool = not ctx.has("_active")
	if root: ctx._active = true
	var g0 := gen; var A := aff(ctx); var loc := me() in A
	if loc: running += 1
	for p in A:
		if p != me(): busy[p] = busy.get(p, 0) + 1
	var aborted := false
	for c in cmds:
		if g0 != gen: aborted = true; break
		var r = await exec(c, g0, ctx)
		if is_same(r, ABORT) or g0 != gen: aborted = true; break
	if g0 == gen:
		if loc: running = maxi(0, running - 1)
		for p in A:
			if p != me(): busy[p] = maxi(0, busy.get(p, 1) - 1)
		if root and ctx.get("_esc", false): shared_runs = maxi(0, shared_runs - 1); ctx._esc = false
	return ABORT if aborted else null
func run_safe(cmds, ctx = null) -> void: await run(cmds, ctx)

## Apply a screen effect for everyone the context affects (locally and/or on clients).
func effect(ctx, kind: String, v: Variant = null) -> void:
	var A := aff(ctx)
	if me() in A: apply_fx(kind, v)
	if coop: Net.fx(A, kind, v)
func apply_fx(kind: String, v: Variant) -> void:
	match kind:
		"sfx": Sound.sfx(str(v))
		"music": Sound.mood(v)
		"shake": shake = float(v)
		"flicker": flick = float(v)
		"glitch": glitch = float(v); Sound.sfx("static")
		"lightning": Art.lightning = 0.25; Sound.sfx("thunder")
		"dark": darkOv = v
		"objT": objT = float(v)
		"toast": toast(str(v))
		"pickup": Sound.sfx("pickup"); toast(str(v))
		"shot": shot = v.shot if v is Dictionary else null; shotP = v; shotT = 0.0
		"card": card = {"lines": v.lines, "t": 0.0, "dur": float(v.dur)}; Sound.sfx("static")
		"card_off": card = null
		"fade": fade_to(float(v.v), v.get("dur"))
		"fadeset": fade = float(v); fade_target = float(v)
		"pl":
			if v.has("x"): pl.x = float(v.x)
			if _t(v.get("dir")): pl.dir = float(v.dir)
		"clue": clue = v
		"clue_off": clue = null
		"wait": waiting_msg = str(v)
		"killer_warn": toast(str(v)); Sound.sfx("stinger")

func exec(c, g0: int, ctx = null) -> Variant:
	ctx = _ctx(ctx)
	if c is String: await say(null, c, ctx); return null
	if c is Array: await say(c[0], c[1], ctx); return null
	if c is Callable: return await c.call()
	if not c is Dictionary: return null
	if coop and not ctx.shared and _escalates(c, ctx):
		ctx.shared = true
		if not ctx.get("_esc", false): ctx._esc = true; shared_runs += 1
	if c.has("say"): await say(c.say, c.get("m"), ctx); return null
	if _t(c.get("wait")): await sleep(float(c.wait)); return null
	if _t(c.get("fade")):
		var fv := 1.0 if c.fade == "out" else 0.0
		if me() in aff(ctx):
			if coop: Net.fx(aff(ctx), "fade", {"v": fv, "dur": c.get("dur")})
			await fade_to(fv, c.get("dur"))
		else: await show(ctx, "fade", {"v": fv, "dur": c.get("dur")})
		return null
	if c.has("shot"): effect(ctx, "shot", c if c.shot != null else null); return null
	if _t(c.get("card")):
		var dur := _num(c.get("dur"), 3.2)
		effect(ctx, "card", {"lines": c.card, "dur": dur}); await sleep(dur); effect(ctx, "card_off"); return null
	if _t(c.get("note")) or _t(c.get("tape")):
		var tape := _t(c.get("tape"))
		effect(ctx, "sfx", "tape" if tape else "pickup")
		await show(ctx, "paper", {"kind": "tape" if tape else "note", "text": str(c.get("tape") if tape else c.get("note")), "title": str(c.title) if _t(c.get("title")) else ("TAPE" if tape else "")})
		return null
	if _t(c.get("item")): inv.append(c.item); effect(ctx, "pickup", "Obtained: " + str(c.item.name)); return null
	if _t(c.get("take")): inv = inv.filter(func(i): return not _eq(i.get("id"), c.take)); return null
	if _t(c.get("set")):
		for f in _arr(c.set): flags[f] = true
		return null
	if _t(c.get("unset")):
		for f in _arr(c.unset): flags.erase(f)
		return null
	if c.has("if"): return await run(c.get("then") if has(c.get("if")) else c.get("else"), ctx)
	if _t(c.get("obj")): obj = str(c.obj); effect({"pid": me(), "shared": true}, "objT", 5.0); return null
	if c.has("music"): effect(ctx, "music", c.music); return null
	if _t(c.get("sfx")): effect(ctx, "sfx", c.sfx); return null
	if _t(c.get("shake")): effect(ctx, "shake", float(c.shake)); return null
	if _t(c.get("flicker")): effect(ctx, "flicker", float(c.flicker)); return null
	if _t(c.get("glitch")): effect(ctx, "glitch", float(c.glitch)); return null
	if _t(c.get("lightning")): effect(ctx, "lightning"); return null
	if c.has("dark"): effect(ctx, "dark", c.dark); return null
	if _t(c.get("pl")):
		if int(ctx.pid) == me():
			if c.pl.has("x"): pl.x = float(c.pl.x)
			if _t(c.pl.get("dir")): pl.dir = float(c.pl.dir)
		else: Net.fx([int(ctx.pid)], "pl", c.pl)
		return null
	if c.has("walk"):
		if int(ctx.pid) != me(): await show({"pid": ctx.pid, "shared": false}, "walk", float(c.walk)); return null
		var tx := float(c.walk); pl.dir = 1.0 if tx > pl.x else -1.0
		while absf(pl.x - tx) > 1:
			if g0 != gen: return ABORT
			var st := minf(absf(tx - pl.x), 40.0 / 60.0); pl.x += pl.dir * st; pl.moving = true; anim_player(1.0 / 60.0)
			await sleep(1.0 / 60.0)
		pl.moving = false; return null
	if _t(c.get("prop")): find_thing(c.prop.id, func(o): o.merge(c.prop, true)); return null
	if _t(c.get("goto")):
		if coop and ctx.shared:   # story moment: everyone goes
			var k := 0
			for p in Net.pids():
				if p != me(): k += 1; goto_for(p, c.goto, _num(c.get("x"), 40.0) - 14.0 * k, c.get("dir"), false, null)
		return await goto_for(int(ctx.pid), c.goto, c.get("x"), c.get("dir"), false, ctx)
	if c.has("killer"):
		if _t(c.killer):
			killer = {"dir": -1.0, "speed": 40.0, "mode": "stand"}; killer.merge(c.killer.duplicate(true), true)
			killer.room = pid_room(int(ctx.pid))
		else: killer = null
		return null
	if _t(c.get("chase")): await start_chase(c.chase, ctx); return null
	if _t(c.get("puzzle")):
		var pk := "%s|%s|%s" % [c.puzzle.get("type"), c.puzzle.get("title"), c.puzzle.get("code", "")]
		if coop and active_puz.has(pk):   # one puzzle, one solver: it is solved for everyone
			await say(null, "%s is already working on this." % Net.name_of(int(active_puz[pk])), {"pid": ctx.pid, "shared": false}); return null
		active_puz[pk] = int(ctx.pid)
		var r = await show(ctx, "puzzle", c.puzzle)
		active_puz.erase(pk)
		if r is bool and r: return await run(c.get("ok"), ctx)
		if _eq(r, "timeout"): return await run(c.get("timeout") if _t(c.get("timeout")) else c.get("fail"), ctx)
		return await run(c.get("fail"), ctx)
	if _t(c.get("choice")):
		var idx = await show(ctx, "choice", {"opts": c.choice, "q": c.get("q")})
		return await run(c.then[int(idx)], ctx)
	if _t(c.get("run")): return await run(ch.scripts[c.run], ctx)
	if _t(c.get("end")):
		if not await wait_all_in(pid_room(int(ctx.pid)), g0): return ABORT
		return await end_chapter()
	if _t(c.get("credits")): roll_credits(str(c.credits)); return null
	if _t(c.get("die")): die(str(c.die)); return ABORT
	return null

## Open an overlay (dialogue, note/tape, choice, puzzle, walk, fade, room change) for the context's
## players and wait for the acting player's answer. Watchers see it but cannot advance it.
func show(ctx, kind: String, data: Variant) -> Variant:
	ctx = _ctx(ctx)
	if not coop:
		var w0 := Waiter.new(); open_local(kind, data, w0, 0, false)
		return await w0.done
	var A := aff(ctx); var actor := int(ctx.pid)
	if not Net.roster.has(actor): actor = me()
	var req := next_req; next_req += 1
	var w := Waiter.new(); reqs[req] = {"w": w, "pid": actor, "kind": kind}
	var partner := -1
	if kind == "puzzle" and _t(data.get("hint")) and Net.pids().size() > 1:   # split puzzle: someone else holds the clue
		for p in Net.pids():
			if p != actor: partner = p; break
		data = data.duplicate(); data["_partner"] = Net.name_of(partner)
	for p in A:
		if p != me(): ovl[p] = ovl.get(p, 0) + 1; Net.cmd(p, req, kind, data, p != actor)
	if partner >= 0:
		var cl := {"title": str(data.get("title", "PUZZLE")), "hint": str(data.hint), "who": Net.name_of(actor)}
		if partner == me(): clue = cl
		else: Net.fx([partner], "clue", cl)
	if me() in A:
		var lw: Waiter = null
		if actor == me():
			lw = Waiter.new(); lw.done.connect(func(v): if reqs.has(req): resolve(reqs[req].w, v))
		open_local(kind, data, lw, req, actor != me())
	elif actor != me() and not Net.roster.has(actor): resolve(w, _req_default(kind))
	var v = await w.done
	reqs.erase(req)
	for p in A:
		if p != me():
			ovl[p] = maxi(0, ovl.get(p, 1) - 1)
			if p != actor: Net.close(p, req)
	if partner >= 0:
		if partner == me(): clue = null
		else: Net.fx([partner], "clue_off")
	if me() in A and actor != me(): close_local(req)
	return v
func _req_default(kind: String) -> Variant:
	return false if kind == "puzzle" else (0 if kind == "choice" else null)

## Overlays waiting for the screen: [kind, data, res, req, watch]. Two scripts can want this
## screen at once (a cutscene starting while you read a note); the later one waits its turn
## instead of replacing the first, whose script would otherwise wait forever.
var ovq: Array = []
func _cur_ovl() -> Variant:
	for o in [puz, choice, paper, dlg]:
		if o: return o
	return null
## Show an overlay on this screen. res gets the answer (null for watchers).
func open_local(kind: String, data: Variant, res: Waiter, req: int, watch: bool) -> void:
	if kind in ["say", "paper", "choice", "puzzle"]:
		var cur = _cur_ovl()
		if cur != null:
			if bool(cur.get("watch", false)) and not watch:   # a copy you only watch never blocks one you must answer
				ovq.push_front([_ovl_kind(cur), null, null, int(cur.get("req", 0)), true, cur]); _clear_ovl(cur)
			else: ovq.append([kind, data, res, req, watch]); return
	match kind:
		"say": dlg = {"who": data.who, "text": str(data.text), "shown": 0.0, "res": res, "req": req, "watch": watch}
		"paper": paper = {"kind": data.kind, "text": str(data.text), "title": str(data.title), "t": 0.0, "res": res, "req": req, "watch": watch}
		"choice": choice = {"opts": data.opts, "idx": 0, "res": res, "q": data.get("q"), "req": req, "watch": watch}
		"puzzle":
			puz = {"res": res, "t": 0.0, "cur": 0, "input": "", "seq": [], "msgT": 0.0, "msg": "", "req": req, "watch": watch}
			puz.merge(data.duplicate(true), true); init_puzzle(puz)
		"fade": fade_to(float(data.v), data.get("dur")); _after(fade_res, res)
		"walk": _walk_local(float(data), res)
		"goto": _goto_local(data, res)
func _after(w: Waiter, res: Waiter) -> void:
	if w: await w.done
	if res: resolve(res)
func _walk_local(tx: float, res: Waiter) -> void:
	var g0 := gen; pl.dir = 1.0 if tx > pl.x else -1.0
	while absf(pl.x - tx) > 1 and g0 == gen:
		var st := minf(absf(tx - pl.x), 40.0 / 60.0); pl.x += pl.dir * st; pl.moving = true; anim_player(1.0 / 60.0)
		await get_tree().process_frame
	pl.moving = false
	if res: resolve(res)
func _ovl_kind(o: Dictionary) -> String:
	if is_same(o, puz): return "puzzle"
	if is_same(o, choice): return "choice"
	if is_same(o, paper): return "paper"
	return "say"
func _clear_ovl(o: Dictionary) -> void:
	if is_same(o, puz): puz = null
	elif is_same(o, choice): choice = null
	elif is_same(o, paper): paper = null
	elif is_same(o, dlg): dlg = null
## Next queued overlay, once the screen is free.
func pump_overlays() -> void:
	if ovq.is_empty() or _cur_ovl() != null: return
	var e: Array = ovq.pop_front()
	if e.size() > 5:   # a watched copy that was set aside: put it back as it was
		match str(e[0]):
			"puzzle": puz = e[5]
			"choice": choice = e[5]
			"paper": paper = e[5]
			_: dlg = e[5]
	else: open_local(e[0], e[1], e[2], e[3], e[4])
func close_local(req: int) -> void:
	ovq = ovq.filter(func(e): return int(e[3]) != req or req == 0)
	if dlg and dlg.get("req") == req: dlg = null
	if paper and paper.get("req") == req: paper = null
	if choice and choice.get("req") == req: choice = null
	if puz and puz.get("req") == req: puz = null

func _things() -> Array:
	var out: Array = []
	if ch == null or not ch.has("rooms"): return out
	for rid in ch.rooms:
		var rm: Dictionary = ch.rooms[rid]
		for o in rm.get("props", []) + rm.get("objs", []): out.append([rid, o])
	return out
func find_thing(id, fn: Callable) -> void:
	for p in _things():
		if _eq(p[1].get("id"), id): fn.call(p[1])
func toast(s: String) -> void: toast_msg = s; toastT = 3.0

# ---------------- rooms & chapters ----------------
func snapshot(rid: String, x: float, dir) -> Dictionary:
	var pp := {}
	for pid in peers: pp[pid] = [peers[pid].room, peers[pid].x, peers[pid].dir]
	return {"roomId": rid, "x": x, "dir": _num(dir, 1.0), "flags": flags.duplicate(true), "inv": inv.duplicate(true), "obj": obj, "props": prop_state(), "pp": pp}
func prop_state() -> Dictionary:
	var st := {}
	for p in _things():
		if _t(p[1].get("id")): st["%s:%s" % [p[0], p[1].id]] = p[1].duplicate(true)
	return st
func restore_props(st: Dictionary) -> void:
	for p in _things():
		var o: Dictionary = p[1]; var k := "%s:%s" % [p[0], o.get("id")]
		if _t(o.get("id")) and st.has(k):
			for key in o.keys():
				if not (o[key] is Dictionary or o[key] is Array) or o[key] == null: o.erase(key)
			o.merge(st[k].duplicate(true), true)

func goto_room(id, x = null, dir = null, nofade := false, ctx = null) -> Variant:
	var rm = ch.rooms.get(id)
	if rm == null: push_error("no room %s" % id); return null
	var g0 := gen
	if not nofade:
		Sound.sfx("door"); await fade_to(1.0, 0.35)
		if g0 != gen: return ABORT
	var from := roomId if room else ""
	if room and not _eq(room.get("id"), id): darkOv = null
	room = rm; rm.id = id; roomId = str(id); pl.x = float(x) if x != null else 40.0
	if _t(dir): pl.dir = float(dir)
	pl.hidden = false
	if from != "" and host_side(): left_room(from)
	cam = clamp_cam(pl.x - W / 2.0); roomTitle = 3.0
	if host_side(): cp = snapshot(roomId, pl.x, pl.dir)
	if _t(rm.get("music")): Sound.mood(rm.music)
	Sound.ambient(room_ambience(rm))
	if not nofade:
		await fade_to(0.0, 0.35)
		if g0 != gen: return ABORT
	if not host_side(): return null
	return await room_scripts(me(), str(id), ctx)

## first/enter scripts of a room, for the player who just walked in.
func room_scripts(pid: int, id: String, ctx) -> Variant:
	var rm: Dictionary = ch.rooms[id]
	var fk := "%d:first:%s" % [chIdx, id]
	if _t(rm.get("first")) and not _t(flags.get(fk)):
		flags[fk] = true
		if is_same(await run(rm.first, sub_ctx(pid, rm.first, ctx)), ABORT): return ABORT
	if _t(rm.get("enter")): return await run(rm.enter, sub_ctx(pid, rm.enter, ctx))
	return null

## Host: move any player (local or remote) to a room.
func goto_for(pid: int, id, x = null, dir = null, nofade := false, ctx = null) -> Variant:
	if pid == me(): return await goto_room(id, x, dir, nofade, ctx)
	if not peers.has(pid) or not ch.rooms.has(id): return null
	var g0 := gen; var from: String = peers[pid].room
	await show({"pid": pid, "shared": false}, "goto", {"id": id, "x": x, "dir": dir, "nofade": nofade})
	if g0 != gen or not peers.has(pid): return ABORT
	var p: Dictionary = peers[pid]; p.room = str(id); p.x = float(x) if x != null else 40.0; p.rx = p.x; p.hidden = false
	left_room(from)
	cp = snapshot(roomId, pl.x, pl.dir)
	return await room_scripts(pid, str(id), ctx)

## A player left a room: the killer goes away once nobody is left in his room.
func left_room(rid: String) -> void:
	if killer and str(killer.get("room", rid)) == rid and players_in(rid).is_empty():
		if chase: var chs = chase; chase = null; killer = null; resolve(chs.res, "escaped")
		else: killer = null

func pid_room(pid: int) -> String:
	if pid == me() or not peers.has(pid): return roomId
	return str(peers[pid].room)
## Everyone standing in a room: [{pid, x, hidden}]
func players_in(rid: String) -> Array:
	var out: Array = []
	if room and roomId == rid: out.append({"pid": me(), "x": pl.x, "hidden": pl.hidden})
	for pid in peers:
		var p: Dictionary = peers[pid]
		if str(p.room) == rid: out.append({"pid": pid, "x": float(p.x), "hidden": bool(p.hidden)})
	return out
func all_in(rid: String) -> bool:
	if room == null or roomId != rid: return false
	for pid in peers:
		if str(peers[pid].room) != rid: return false
	return true
## End of chapter in co-op: everyone has to reach the exit first.
func wait_all_in(rid: String, g0: int) -> bool:
	if not coop or all_in(rid): return true
	var saved_run := running; var saved_busy := busy.duplicate(); var saved_sh := shared_runs
	running = 0; busy = {}; shared_runs = 0
	var where: String = str(ch.rooms[rid].get("name", rid)).to_upper()
	effect(null, "wait", "WAITING FOR EVERYONE: " + where)
	while not all_in(rid):
		await sleep(0.3)
		if g0 != gen: return false
	effect(null, "wait", "")
	running = saved_run; busy = saved_busy; shared_runs = saved_sh
	return true

const SURF := {"apartment": "wood", "tower": "wood", "memory": "wood", "office": "soft", "radio": "soft", "cinema": "soft", "bath": "tile", "freezer": "tile", "clinic": "tile", "asylum": "tile", "mirror": "tile", "void": "tile",
	"warehouse": "concrete", "archive": "concrete", "water": "concrete", "street": "wet", "forest": "grass", "lake": "grass", "lakeside": "grass", "dawn": "grass", "fair": "gravel"}
func surface_at(rm: Dictionary, x: float) -> String:
	for p in rm.get("props", []):
		if _eq(p.get("k"), "dock") and x >= p.x and x <= p.x + _num(p.get("w"), 80): return "wood"
	if rm.has("shore") and x > rm.shore: return "wood"
	var s: String = SURF.get(rm.theme, "concrete")
	if _t(rm.get("rain")) and s == "concrete": s = "wet"
	return s
func room_ambience(rm: Dictionary) -> Dictionary:
	var th: Dictionary = Art.TH.get(rm.theme, {})
	var props: Array = rm.get("props", []) + rm.get("objs", [])
	var has2 := func(k: String) -> bool:
		for p in props:
			if _eq(p.get("k"), k): return true
		return false
	var out := _t(th.get("out"))
	return {
		"rain": (1.0 if out else 0.45) if _t(rm.get("rain")) else 0.0, "wind": out,
		"water": rm.theme in ["lake", "lakeside", "dawn"] or has2.call("dock") or has2.call("tank"),
		"fire": has2.call("fire"), "hum": 1 if (has2.call("monitors") or rm.theme == "freezer" or has2.call("tv")) else false,
		"drip": rm.theme in ["bath", "water", "freezer"],
		"space": "out" if out else {"tile": "hard", "concrete": "hard", "wood": "room", "soft": "soft"}.get(SURF.get(rm.theme, ""), "room")}
func clamp_cam(c: float) -> float:
	var m := 40.0 if narrow() else 0.0   # 4:3 shows the middle 240px, so let the camera run 40px past each wall
	return maxf(-m, minf(_rw() - W + m, c))

func start_chapter(i: int) -> void:
	gen += 1; var g0 := gen; reset_overlays()
	chIdx = i; ch = CHAPTERS[i]; mode = "game"; flags = {}; inv = ch.get("inv", []).duplicate(); obj = ""; killer = null; room = null; running = 0
	if not ch.has("roomsDef"): ch.roomsDef = ch.rooms.duplicate(true)
	ch.rooms = ch.roomsDef.duplicate(true)
	busy = {}; ovl = {}; _world_last = ""; clue = null; waiting_msg = ""
	if coop:
		Net.in_game = true; Net.fx(Net.pids(), "chapter", i)
		for pid in peers: peers[pid].room = ""
	sv.unlocked = maxi(sv.unlocked, i + 1); sv.last = i; write_save()
	fade = 0.0; fade_target = 0.0; Sound.mood(ch.get("music", "drone")); Sound.ambient(null)
	running += 1
	if is_same(await run([{"card": ["CHAPTER %d" % (i + 1), str(ch.title).to_upper()], "dur": 3.0}]), ABORT): return
	if is_same(await run(ch.get("intro")), ABORT): return
	if _t(ch.get("intro")) and ch.intro.size():
		await fade_to(1.0, 0.6)
		if g0 != gen: return
	fade = 1.0; shot = null
	if coop:
		Net.fx(Net.pids(), "shot", null); Net.fx(Net.pids(), "fadeset", 1.0)
		var k := 0
		for pid in Net.pids():
			if pid != me(): k += 1; place_peer(pid, str(ch.start.room), _num(ch.start.get("x"), 40.0) - 16.0 * k, _num(ch.start.get("dir"), 1.0))
	if is_same(await goto_room(ch.start.room, ch.start.get("x"), _num(ch.start.get("dir"), 1.0), true), ABORT): return
	if coop: Net.fx(Net.pids(), "fade", {"v": 0.0, "dur": 0.8})
	await fade_to(0.0, 0.8)
	if g0 != gen: return
	if _t(ch.get("obj")): obj = str(ch.obj); effect(null, "objT", 6.0)
	running = maxi(0, running - 1)

func end_chapter() -> Variant:
	var g0 := gen
	if coop: Net.fx(Net.pids(), "fade", {"v": 1.0, "dur": 1.0})
	await fade_to(1.0, 1.0)
	if g0 != gen: return ABORT
	shot = null
	if chIdx + 1 < CHAPTERS.size():
		sv.unlocked = maxi(sv.unlocked, chIdx + 2); write_save(); start_chapter(chIdx + 1)
	else: roll_credits("")
	return ABORT

func reset_overlays() -> void:
	shared_runs = 0; active_puz = {}; ovq = []; dlg = null; choice = null; puz = null; card = null; paper = null; chase = null; timers = []; shot = null
	flick = 0.0; shake = 0.0; glitch = 0.0; darkOv = null; menu = null
func restore_checkpoint() -> void:
	var c: Dictionary = cp; gen += 1; reset_overlays(); running = 0; killer = null
	flags = c.flags.duplicate(true); inv = c.inv.duplicate(true); obj = c.obj; restore_props(c.props); mode = "game"; fade = 1.0
	if coop:
		busy = {}; ovl = {}; _world_last = ""; sync_world(true)
		var k := 0
		for pid in Net.pids():
			if pid == me(): continue
			k += 1; var pp = c.get("pp", {}).get(pid)
			if pp == null or str(pp[0]) == "": pp = [c.roomId, float(c.x) - 14.0 * k, c.dir]
			Net.fx([pid], "restore", {"room": str(pp[0]), "x": float(pp[1]), "dir": float(pp[2])})
			place_peer(pid, str(pp[0]), float(pp[1]), float(pp[2]), false)
	var rm: Dictionary = ch.rooms[c.roomId]
	Sound.mood(rm.get("music") if _t(rm.get("music")) else ch.get("music", "drone"))
	_restore_go(c)
func _restore_go(c: Dictionary) -> void:
	var g0 := gen; running += 1
	if is_same(await goto_room(c.roomId, c.x, c.dir, true), ABORT) or g0 != gen: return
	await fade_to(0.0)
	if g0 == gen: running = maxi(0, running - 1)
func die(msg: String) -> void:
	if coop and Net.is_host: Net.fx(Net.pids(), "die", msg)
	gen += 1; reset_overlays(); mode = "dead"; deadT = 0.0; deadMsg = msg if msg != "" and msg != "true" else "THE ARCHIVIST FOUND YOU"
	Sound.mood("silence"); Sound.ambient(null); Sound.sfx("death")
func roll_credits(ending: String) -> void:
	if coop and Net.is_host: Net.fx(Net.pids(), "credits", ending)
	gen += 1; reset_overlays(); mode = "credits"; credT = 0.0; credEnding = ending; Sound.mood("finale"); Sound.ambient(null)
	sv.done = true; sv.unlocked = CHAPTERS.size(); write_save()
func start_chase(c: Dictionary, ctx = null) -> Variant:
	var w := Waiter.new(); var pid := int(_ctx(ctx).pid); var rid := pid_room(pid)
	var px: float = pl.x if pid == me() else float(peers[pid].x)
	killer = {"x": float(c.x), "dir": 1.0 if c.x < px else -1.0, "speed": _num(c.get("speed"), 50.0), "mode": "chase", "passing": false}
	for k in c:
		if k != "speed" or _t(c.speed): killer[k] = c[k]
	killer.room = rid
	chase = {"res": w, "t": 0.0}
	var inside: Array = []; var outside: Array = []
	for p in (Net.pids() if coop else [1]):
		if pid_room(p) == rid: inside.append(p)
		else: outside.append(p)
	for p in inside:
		if p == me(): Sound.mood("chase"); Sound.sfx("stinger"); shake = 0.4
		else: Net.fx([p], "music", "chase"); Net.fx([p], "sfx", "stinger"); Net.fx([p], "shake", 0.4)
	if coop and outside.size():
		var msg := "%s: HE'S HERE! (%s)" % [Net.name_of(pid), str(ch.rooms[rid].get("name", rid)).to_upper()]
		for p in outside:
			if p == me(): apply_fx("killer_warn", msg)
			else: Net.fx([p], "killer_warn", msg)
	var r = await w.done
	var calm = room.music if room and _t(room.get("music")) else ch.get("music", "drone")
	Sound.mood(calm)
	if coop: Net.fx(inside, "music", calm)
	return r

# ---------------- puzzles ----------------
func open_puzzle(p: Dictionary) -> Variant:
	var w := Waiter.new()
	puz = {"res": w, "t": 0.0, "cur": 0, "input": "", "seq": [], "msgT": 0.0, "msg": ""}
	puz.merge(p.duplicate(true), true); init_puzzle(puz)
	return await w.done
func init_puzzle(p: Dictionary) -> void:
	match p.type:
		"tuner": p.f = _num(p.get("start"), 88.0); p.lockT = 0.0
		"switches":
			p.n = int(p.n); p.st = []
			for v in p.get("init", []): p.st.append(int(v))
			while p.st.size() < p.n: p.st.append(0)
		"dial": p.v = 0; p.got = []
		"keypad": p.cur = 4; p.code = str(p.code)
		"sequence": p.cur = 0
func close_puzzle(r) -> void:
	var p: Dictionary = puz; puz = null
	if r is bool and r: Sound.sfx("solved")
	resolve(p.res, r)
const KEYPAD := ["1", "2", "3", "4", "5", "6", "7", "8", "9", "C", "0", "<"]
func update_puzzle(dt: float) -> void:
	var p: Dictionary = puz; p.t += dt
	if p.get("watch"): return
	if p.msgT > 0: p.msgT -= dt
	if p.has("solvedT"):
		p.solvedT -= dt
		if p.solvedT <= 0: close_puzzle(true)
		return
	if _t(p.get("time")):
		p.time -= dt
		if p.time <= 0:
			Sound.sfx("wrong"); var pp: Dictionary = puz; puz = null; resolve(pp.res, "timeout"); return
		if floori(p.time) != floori(p.time + dt): Sound.sfx("tick")
	if pressed("b"): Sound.sfx("select"); close_puzzle(false); return
	var solved := func() -> void: p.solvedT = 0.9; Sound.sfx("confirm")
	match p.type:
		"keypad":
			if repeat("l", dt): p.cur = (p.cur + 11) % 12; Sound.sfx("select")
			if repeat("r", dt): p.cur = (p.cur + 1) % 12; Sound.sfx("select")
			if repeat("u", dt): p.cur = (p.cur + 9) % 12; Sound.sfx("select")
			if repeat("d", dt): p.cur = (p.cur + 3) % 12; Sound.sfx("select")
			if pressed("a"):
				var k: String = KEYPAD[p.cur]; Sound.sfx("blip")
				if k == "C": p.input = ""
				elif k == "<": p.input = p.input.substr(0, maxi(0, p.input.length() - 1))
				else: p.input += k
				if p.input.length() >= p.code.length():
					if p.input == p.code: solved.call()
					else: Sound.sfx("wrong"); p.msg = "ACCESS DENIED"; p.msgT = 1.2; p.input = ""
		"tuner":
			p.hold = (p.get("hold", 0.0) + dt) if (IN.l or IN.r) else 0.0
			var stp := 0.3 if p.hold > 0.8 else 0.1
			if repeat("l", dt): p.f = maxf(_num(p.get("min"), 88.0), p.f - stp)
			if repeat("r", dt): p.f = minf(_num(p.get("max"), 108.0), p.f + stp)
			p.f = roundf(p.f * 10.0) / 10.0
			var dist := absf(p.f - float(p.target)); p.sig = maxf(0.0, 1.0 - dist / 2.5)
			if randf() < (1.0 - p.sig) * 0.2: Sound.sfx("static")
			if dist < 0.05:
				p.lockT += dt
				if p.lockT > 1.2: solved.call()
			else: p.lockT = 0.0
		"switches":
			if repeat("l", dt): p.cur = (p.cur + p.n - 1) % p.n; Sound.sfx("select")
			if repeat("r", dt): p.cur = (p.cur + 1) % p.n; Sound.sfx("select")
			if pressed("a"):
				Sound.sfx("metal")
				var tg := func(i: int) -> void:
					if i >= 0 and i < p.n: p.st[i] = 0 if p.st[i] else 1
				tg.call(p.cur)
				if _eq(p.get("mode"), "lights"): tg.call(p.cur - 1); tg.call(p.cur + 1)
				var ok := true
				for i in p.n:
					var want := int(p.target[i]) if _t(p.get("target")) else 1
					if p.st[i] != want: ok = false
				if ok: solved.call()
		"sequence":
			var n: int = p.symbols.size(); var cw: int = n if n <= 4 else ceili(n / 2.0)
			if repeat("l", dt): p.cur = (p.cur + n - 1) % n; Sound.sfx("select")
			if repeat("r", dt): p.cur = (p.cur + 1) % n; Sound.sfx("select")
			if repeat("u", dt) and n > 4: p.cur = (p.cur + n - cw) % n; Sound.sfx("select")
			if repeat("d", dt) and n > 4: p.cur = (p.cur + cw) % n; Sound.sfx("select")
			if pressed("a"):
				p.seq.append(p.cur); Sound.sfx("blip")
				var ok := true
				for i in p.seq.size():
					if i >= p.answer.size() or int(p.answer[i]) != p.seq[i]: ok = false
				if not ok: Sound.sfx("wrong"); p.seq = []; p.msg = p.get("wrongMsg", "NOTHING HAPPENS"); p.msgT = 1.2
				elif p.seq.size() == p.answer.size(): solved.call()
		"dial":
			var mx := int(_num(p.get("max"), 40))
			if repeat("l", dt): p.v = (p.v + mx - 1) % mx; Sound.sfx("tick")
			if repeat("r", dt): p.v = (p.v + 1) % mx; Sound.sfx("tick")
			if pressed("a"):
				p.got.append(p.v); Sound.sfx("metal")
				if p.got.size() == p.combo.size():
					var ok := true
					for i in p.got.size():
						if p.got[i] != int(p.combo[i]): ok = false
					if ok: solved.call()
					else: Sound.sfx("wrong"); p.got = []; p.msg = "THE HANDLE WON'T TURN"; p.msgT = 1.4

func draw_puzzle() -> void:
	var p: Dictionary = puz; box(0, 0, W, H, "rgba(0,0,0,0.72)")
	box(40, 14, 240, 152, "#0d0b0b", "#3a2a2a"); box(42, 16, 236, 148, "#141011")
	T(str(p.get("title", "PUZZLE")), 160, 20, 7, "#b8a898", "center", true)
	if _t(p.get("_partner")):
		T("THE CLUE IS ON %s'S SCREEN — ASK THEM" % str(p._partner).to_upper(), 160, 30, 5, "#c8a060", "center")
	elif _t(p.get("hint")):
		var hl := wrapt(str(p.hint), 220, 5)
		for i in hl.size(): T(hl[i], 160, 30 + i * 7, 5, "#7a6a62", "center")
	var Y := 50.0
	match p.type:
		"keypad":
			box(110, Y - 4, 100, 16, "#081008", "#2a3a2a")
			var disp := ""
			for i in p.code.length(): disp += (p.input[i] if i < p.input.length() else "_") + " "
			T(p.msg if p.msgT > 0 else disp, 160, Y - 1, 8, "#e03030" if p.msgT > 0 else "#60e060", "center", true)
			for i in 12:
				var x := 124.0 + (i % 3) * 26; var y := Y + 18 + (i / 3) * 18
				box(x, y, 22, 15, "#5a2020" if i == p.cur else "#262022", "#c04040" if i == p.cur else "#3a3032"); T(KEYPAD[i], x + 11, y + 3, 8, "#ddd", "center", true)
		"tuner":
			box(56, Y, 208, 28, "#1c140a", "#4a3a20")
			for f in range(88, 109):
				var x := 60.0 + (f - 88) * 10; box(x, Y + 4, 0.6, 4 if f % 2 else 8, "#a08a60")
				if f % 4 == 0: T(str(f), x, Y + 14, 5, "#a08a60", "center")
			var nx: float = 60.0 + (p.f - 88) * 10; box(nx - 0.5, Y + 2, 1.2, 24, "#e03030")
			T("%.1f MHz" % p.f, 160, Y + 32, 7, "#d8b878", "center", true)
			var sig: float = p.get("sig", 0.0)
			box(100, Y + 42, 120, 5, "#111"); box(100, Y + 42, 120 * sig, 5, "#50e050" if sig > 0.97 else "#c08030")
			var msg := str(p.get("msg0", p.get("message", ""))); var out := ""
			for i in msg.length():
				out += msg[i] if (msg[i] == " " or _h(i + floorf(t * 12)) < sig * sig) else "#%&@*/\\|"[randi() % 8]
			var ml := wrapt(out, 210, 6)
			for i in ml.size(): T(ml[i], 160, Y + 54 + i * 8, 6, "#c8c0b0", "center")
		"switches":
			var tw := minf(30.0, 200.0 / p.n)
			for i in p.n:
				var x2: float = 160 - p.n * tw / 2 + i * tw; var on: bool = p.st[i] == 1
				box(x2 + 3, Y + 6, tw - 6, 46, "#1a1a1a", "#c04040" if i == p.cur else "#333")
				box(x2 + tw / 2 - 4, Y + 10 if on else Y + 34, 8, 14, "#c8c0a0" if on else "#4a4440")
				box(x2 + tw / 2 - 2, Y + 56, 4, 4, ("#f0e060" if _eq(p.get("mode"), "lights") else "#e04040") if on else "#2a1a1a")
				if _t(p.get("labels")): T(str(p.labels[i]), x2 + tw / 2, Y + 64, 5, "#8a7a70", "center")
		"sequence":
			var n: int = p.symbols.size(); var cw: int = n if n <= 4 else ceili(n / 2.0); var tw2 := 46.0
			for i in n:
				var col := i % cw; var row := i / cw; var x := 160 - cw * tw2 / 2 + col * tw2; var y := Y + 6 + row * 34
				var used: bool = p.seq.has(i)
				box(x + 2, y, tw2 - 4, 28, "#3a1a1a" if used else "#201a1a", "#c04040" if i == p.cur else "#3a3032")
				T(str(p.symbols[i]), x + tw2 / 2, y + 10, 6, "#e06060" if used else "#ccc", "center", true)
			T(p.msg if p.msgT > 0 else "%d / %d" % [p.seq.size(), p.answer.size()], 160, Y + 76, 6, "#e03030" if p.msgT > 0 else "#8a7a70", "center")
		"dial":
			var cx := 160.0; var cy := Y + 36; var r := 30.0; var mx := int(_num(p.get("max"), 40))
			ui.fillStyle = "#2a2a2c"; ui.beginPath(); ui.arc(cx, cy, r, 0, 6.283); ui.fill()
			for i in mx:
				var an := float(i - p.v) / mx * 6.283 - 1.5708
				box(cx + cos(an) * (r - 4) - 0.5, cy + sin(an) * (r - 4) - 0.5, 1, 1, "#666" if i % 5 else "#ddd")
				if i % 5 == 0: T(str(i), cx + cos(an) * (r - 11), cy + sin(an) * (r - 11) - 2, 4, "#aaa", "center")
			box(cx - 1, cy - r - 6, 2, 6, "#e03030")
			T(str(p.v), cx, cy - 3, 8, "#fff", "center", true)
			var stars := PackedStringArray()
			for _i in p.got: stars.append("*")
			T(p.msg if p.msgT > 0 else " ".join(stars) + "  %d LEFT" % (p.combo.size() - p.got.size()), 160, Y + 72, 6, "#e03030" if p.msgT > 0 else "#8a7a70", "center")
	if _t(p.get("time")): T("TIME %d" % ceili(p.time), 270, 20, 6, "#e03030", "right", true)
	if p.has("solvedT"): box(42, 74, 236, 24, "rgba(0,0,0,0.8)"); T(str(p.get("okMsg", "SOLVED")), 160, 81, 9, "#60e060", "center", true)
	T("◀ ▶ TUNE      B: BACK" if p.type == "tuner" else ("◀ ▶ TURN   A: SET   B: BACK" if p.type == "dial" else "D-PAD: MOVE   A: PRESS   B: BACK"), 160, 154, 5, "#6a5a52", "center")

# ---------------- menu ----------------
func open_menu() -> void: menu = {"idx": 0, "page": "main", "opts": [], "sel": 0}; Sound.sfx("select")
func update_menu(dt: float) -> void:
	var m: Dictionary = menu
	if m.page == "main":
		var opts := ["RESUME", "EVIDENCE", "OBJECTIVE", "SETTINGS"]
		if host_side(): opts.append("RESTART ROOM")
		opts.append("LEAVE GAME" if coop else "QUIT TO TITLE")
		m.opts = opts
		if repeat("u", dt): m.idx = (m.idx + opts.size() - 1) % opts.size(); Sound.sfx("select")
		if repeat("d", dt): m.idx = (m.idx + 1) % opts.size(); Sound.sfx("select")
		m.idx = clampi(m.idx, 0, opts.size() - 1)
		if pressed("b") or pressed("p"): menu = null; return
		if pressed("a"):
			Sound.sfx("confirm")
			match opts[m.idx]:
				"RESUME": menu = null
				"EVIDENCE": m.page = "inv"; m.sel = 0
				"OBJECTIVE": m.page = "obj"
				"SETTINGS": m.page = "set"; m.sel = 0; m.sub = ""
				"RESTART ROOM": menu = null; restore_checkpoint()
				"QUIT TO TITLE", "LEAVE GAME": gen += 1; reset_overlays(); leave_coop(); to_title()
	elif m.page == "set":
		if update_settings(m, "sel", dt) or pressed("p"): m.page = "main"
	else:
		if m.page == "inv" and inv.size():
			if repeat("u", dt): m.sel = (m.sel + inv.size() - 1) % inv.size()
			if repeat("d", dt): m.sel = (m.sel + 1) % inv.size()
		if pressed("b") or pressed("a") or pressed("p"): m.page = "main"; Sound.sfx("select")
func draw_menu() -> void:
	var m: Dictionary = menu; box(0, 0, W, H, "rgba(4,2,2,0.9)"); sans = true
	box(0, 0, W, 30, "rgba(30,10,8,0.9)"); box(0, 30, W, 0.6, "#7a3a2c")
	T("II  PAUSED", 20, 10, 10, "#ff4a3a", "left", true)
	T("CH.%d  ·  %s" % [chIdx + 1, str(ch.title).to_upper()], 300, 13, 6.5, "#d8c8b8", "right")
	if m.page == "main":
		panel(30, 38, 140, m.opts.size() * 16 + 10)
		for i in m.opts.size(): row(m.opts[i], 40, 43 + i * 16, 122, 16, i == m.idx, 8.5, func() -> void: m.idx = i)
		if coop:
			panel(180, 38, 124, Net.pids().size() * 22 + 20)
			T("TEAM", 190, 44, 7, "#ff7a5a", "left", true)
			var i := 0
			for pid in Net.pids():
				var rid := pid_room(pid); var rn: String = str(ch.rooms[rid].get("name", rid)).to_upper() if ch.rooms.has(rid) else "—"
				T(Net.name_of(pid) + ("  (YOU)" if pid == me() else ""), 190, 57 + i * 22, 7, "#fff6ec" if pid == me() else "#e0d2c4", "left", true)
				T(rn, 196, 66 + i * 22, 6, "#b8a898")
				i += 1
	if m.page == "inv":
		panel(20, 38, 134, 126); T("EVIDENCE", 30, 43, 8, "#ff7a5a", "left", true)
		if inv.is_empty(): T("Nothing collected yet.", 30, 60, 7, "#b8a898")
		for i in inv.size(): row(str(inv[i].name), 30, 57 + i * 12, 116, 12, i == m.sel, 6.5, func() -> bool: m.sel = i; return false)
		var it = inv[m.sel] if m.sel < inv.size() else null
		if it and _t(it.get("desc")):
			panel(162, 38, 142, 126)
			var dl := wrapt(str(it.desc), 128, 6.5)
			for i in dl.size(): T(dl[i], 170, 46 + i * 9, 6.5, "#e8dccf")
	if m.page == "set":
		panel(30, 38, 260, 118); T(settings_title(m), 40, 43, 8, "#ff7a5a", "left", true); draw_settings(42, 56, m, "sel", 13.5)
		T("A / ◀ ▶: CHANGE     B: BACK", 160, 162, 6, HINT_COL, "center")
	if m.page == "obj":
		panel(20, 38, 280, 80); T("OBJECTIVE", 30, 43, 8, "#ff7a5a", "left", true)
		var ol := wrapt(obj if obj != "" else "Look around.", 260, 8)
		for i in ol.size(): T(ol[i], 30, 60 + i * 12, 8, "#f0e4d8")

# ---------------- title ----------------
func to_title() -> void:
	if name_edit: _edit_close()
	Sound.ambient(null); mode = "title"; ti = {"idx": 0, "page": "main", "sel": 0, "opts": []}; fade = 0.0; fade_target = 0.0
	Sound.mood("title"); shot = null; killer = null
func _menu_nav(n: int, dt: float) -> void:
	if n <= 0: return
	if repeat("u", dt): ti.sel = (ti.sel + n - 1) % n; Sound.sfx("select")
	if repeat("d", dt): ti.sel = (ti.sel + 1) % n; Sound.sfx("select")
	ti.sel = clampi(ti.sel, 0, n - 1)
func _go_page(pg: String) -> void: ti.page = pg; ti.sel = 0; Sound.sfx("select")

func _edit_open(kind: String) -> void:
	ti.edit = kind; name_edit.text = pname() if kind == "name" else str(sv.get("ip", "192.168."))
	name_edit.placeholder_text = "YOUR NAME" if kind == "name" else "HOST IP, e.g. 192.168.1.20"
	name_edit.visible = true; name_edit.grab_focus(); name_edit.caret_column = name_edit.text.length()
func _edit_commit() -> void:
	if not ti.has("edit") or ti.edit == "": return
	var txt := name_edit.text.strip_edges()
	if ti.edit == "name" and txt != "": sv.name = txt.to_upper().substr(0, 12); write_save()
	if ti.edit == "ip" and txt != "":
		sv.ip = txt; write_save()
		if Net.join(txt, pname()) == OK: ti.page = "joining"; ti.wait = 0.0; lobby_msg = ""
		else: lobby_msg = "BAD ADDRESS"
	_edit_close()
func _edit_close() -> void:
	ti.edit = ""; name_edit.visible = false; name_edit.release_focus(); DisplayServer.virtual_keyboard_hide()

func _host_start(i: int) -> void:
	Net.stop_listen(); coop = true; peers = {}
	for pid in Net.pids():
		if pid != me(): place_peer(pid, "", 0.0, 1.0, false)
	start_chapter(i)

func update_title(dt: float) -> void:
	if ti.get("edit", "") != "":
		if pressed("a"): _edit_commit()
		elif pressed("b"): _edit_close()
		return
	match ti.page:
		"main":
			var opts := []
			if sv.has("last"): opts.append("CONTINUE")
			opts.append_array(["NEW GAME", "CO-OP (LAN)", "CHAPTERS", "SETTINGS", "HOW TO PLAY"])
			ti.opts = opts
			if repeat("u", dt): ti.idx = (ti.idx + opts.size() - 1) % opts.size(); Sound.sfx("select")
			if repeat("d", dt): ti.idx = (ti.idx + 1) % opts.size(); Sound.sfx("select")
			ti.idx = clampi(ti.idx, 0, opts.size() - 1)
			if pressed("a"):
				Sound.init(); Sound.sfx("confirm")
				match opts[ti.idx]:
					"CONTINUE": start_chapter(mini(int(sv.last), CHAPTERS.size() - 1))
					"NEW GAME": start_chapter(0)
					"CO-OP (LAN)": _go_page("coop"); lobby_msg = ""
					"CHAPTERS": ti.page = "chap"; ti.sel = 0; ti.coop = false
					"SETTINGS": ti.page = "set"; ti.sel = 0; ti.sub = ""
					"HOW TO PLAY": ti.page = "help"
		"chap":
			var n := mini(int(sv.unlocked), CHAPTERS.size())
			if repeat("u", dt): ti.sel = (ti.sel + n - 1) % n; Sound.sfx("select")
			if repeat("d", dt): ti.sel = (ti.sel + 1) % n; Sound.sfx("select")
			if pressed("a"):
				Sound.sfx("confirm")
				if ti.get("coop", false): _host_start(ti.sel)
				else: start_chapter(ti.sel)
			elif pressed("b"): ti.page = "host" if ti.get("coop", false) else "main"; ti.sel = 0
		"coop":
			ti.opts = ["HOST A GAME", "JOIN A GAME", "YOUR NAME: " + pname(), "BACK"]
			_menu_nav(4, dt)
			if pressed("b"): ti.page = "main"; return
			if pressed("a"):
				Sound.sfx("confirm")
				match ti.sel:
					0:
						if Net.host(pname()) == OK: _go_page("host"); lobby_msg = ""
						else: lobby_msg = "COULD NOT START HOSTING ON THIS NETWORK"
					1: Net.listen(); _go_page("join"); lobby_msg = ""
					2: _edit_open("name")
					3: ti.page = "main"
		"host":
			var opts := ["START NEW GAME"]
			if sv.has("last"): opts.append("CONTINUE  (CH.%d)" % (int(sv.last) + 1))
			opts.append_array(["CHOOSE CHAPTER", "CANCEL"])
			ti.opts = opts; _menu_nav(opts.size(), dt)
			if pressed("b"): Net.leave(); _go_page("coop"); return
			if pressed("a"):
				var o: String = opts[ti.sel]; Sound.sfx("confirm")
				if o == "START NEW GAME": _host_start(0)
				elif o.begins_with("CONTINUE"): _host_start(mini(int(sv.last), CHAPTERS.size() - 1))
				elif o == "CHOOSE CHAPTER": ti.page = "chap"; ti.sel = 0; ti.coop = true
				else: Net.leave(); _go_page("coop")
		"join":
			var ips: Array = Net.found.keys(); ips.sort()
			ti.opts = ips + ["ENTER IP ADDRESS", "BACK"]
			_menu_nav(ti.opts.size(), dt)
			if pressed("b"): Net.stop_listen(); _go_page("coop"); return
			if pressed("a"):
				Sound.sfx("confirm")
				if ti.sel < ips.size():
					if Net.join(ips[ti.sel], pname()) == OK: ti.page = "joining"; ti.wait = 0.0; lobby_msg = ""
				elif ti.opts[ti.sel] == "ENTER IP ADDRESS": _edit_open("ip")
				else: Net.stop_listen(); _go_page("coop")
		"joining":
			ti.wait = float(ti.get("wait", 0.0)) + dt
			if pressed("b") or ti.wait > 8.0:
				Net.leave(); ti.page = "join"; ti.sel = 0; lobby_msg = "COULD NOT CONNECT" if ti.wait > 8.0 else ""
		"lobby_c":
			if pressed("b"): Net.leave(); Net.stop_listen(); _go_page("coop")
		"set":
			if update_settings(ti, "sel", dt): ti.page = "main"
		_:
			if pressed("b") or pressed("a"): ti.page = "main"; Sound.sfx("select")

func _roster_lines(x: float, y: float) -> void:
	var i := 0
	for pid in Net.pids():
		var r: Dictionary = Net.roster[pid]
		T("%s  —  %s%s" % [str(r.name), ["ELIAS MARR", "DET. SAM KOVAC", "OFFICER"][int(r.role)], "  (HOST)" if pid == 1 else ""], x, y + i * 10, 6, "#e8d8c8" if pid == Net.my_id else "#a89888")
		i += 1
	for j in range(i, Net.MAX_PLAYERS): T("· waiting for a player ·", x, y + j * 10, 6, "#4a3a32")

func draw_title() -> void:
	Art.drawShot(g, "rain_city", t, null); g.fillStyle = "rgba(0,0,0,0.55)"; g.fillRect(0, 0, W, H)
	if sin(t * 0.37) > 0.97: Art.killer(g, 250.0, 150.0, t, {"jitter": true, "dir": -1.0, "glow": true})
	present()
	var fl := 0.3 if randf() < 0.04 else 1.0
	T("THE", 160, 20, 8, Color(200 / 255.0, 30 / 255.0, 30 / 255.0, fl * 0.85), "center", true)
	T("GREYWATER TAPES", 160 + (3 if randf() < 0.05 else 0), 30, 19, Color(200 / 255.0, 30 / 255.0, 30 / 255.0, fl), "center", true)
	T("NO VOICES WERE RECORDED", 160, 56, 6, "#a89888", "center")
	var pg: String = ti.page; sans = true
	if pg == "main":
		panel(104, 72, 112, ti.opts.size() * 13 + 8)
		for i in ti.opts.size(): row(ti.opts[i], 112, 76 + i * 13, 98, 13, i == ti.idx, 8, func() -> void: ti.idx = i)
	if pg == "chap":
		panel(50, 70, 220, mini(7, mini(int(sv.unlocked), CHAPTERS.size())) * 13 + 9)
		var n := mini(int(sv.unlocked), CHAPTERS.size()); var st := maxi(0, mini(ti.sel - 3, n - 7))
		for i in range(st, mini(n, st + 7)):
			row("%02d   %s" % [i + 1, str(CHAPTERS[i].title).to_upper()], 60, 74 + (i - st) * 13, 202, 13, i == ti.sel, 7.5, func() -> void: ti.sel = i)
	if pg == "set":
		panel(30, 66, 260, 104); T(settings_title(ti), 40, 70, 7, "#ff7a5a", "left", true)
		draw_settings(44, 81, ti, "sel", 11)
		T("A / ◀ ▶: CHANGE     B: BACK", 160, 160, 5.5, HINT_COL, "center")
	if pg == "help":
		panel(30, 66, 260, 108)
		var lines := ["D-PAD ◀ ▶ : walk      ▲ : enter doors / hide", "A : examine, talk, use, advance text", "B : hold to run  /  back out of puzzles", "II : pause, evidence, objective      LIGHT (F) : flashlight",
			"When HE comes: run for a door, or hide", "in a wardrobe before he sees you.", "Read everything. The tapes remember."]
		for i in lines.size(): T(lines[i], 40, 73 + i * 14, 7, "#e8dccf")
	if pg in ["coop", "host", "join", "joining", "lobby_c"]:
		panel(30, 66, 260, 108)
		var head: String = {"coop": "CO-OP · SAME WI-FI", "host": "HOSTING", "join": "JOIN A GAME", "joining": "CONNECTING…", "lobby_c": "IN LOBBY"}[pg]
		T(head, 40, 70, 7, "#ff7a5a", "left", true)
		if pg in ["coop", "host", "join"]:
			var oy := 84.0 if pg != "host" else 124.0
			for i in ti.opts.size():
				var lbl: String = ti.opts[i]
				if pg == "join" and i < ti.opts.size() - 2:
					if not Net.found.has(lbl): continue
					var f: Dictionary = Net.found[lbl]
					lbl = "%s'S GAME  (%d/3)%s" % [str(f.name), int(f.n), "  · IN PROGRESS" if f.busy else ""]
				row(lbl, 44, oy + i * 11, 228, 11, i == ti.sel, 7, func() -> void: ti.sel = i)
		if pg == "coop": T("Up to 3 players, each on their own phone.", 40, 138, 6, HINT_COL); T("Everyone must be on the same Wi-Fi or hotspot.", 40, 147, 6, HINT_COL)
		if pg == "host":
			var ips := Net.local_ips()
			T("YOUR IP: " + (", ".join(ips) if ips.size() else "not on Wi-Fi?"), 280, 73, 5.5, "#c8a060", "right")
			_roster_lines(44, 86)
		if pg == "join":
			if Net.found.is_empty(): T("Searching for games on this Wi-Fi…" if floori(t * 2) % 2 else "Searching for games on this Wi-Fi", 44, 150, 5.5, HINT_COL)
		if pg == "joining": T("Press B to cancel", 44, 90, 6, HINT_COL)
		if pg == "lobby_c":
			_roster_lines(44, 86)
			T("Waiting for the host to start…", 44, 124, 6, "#c8a060" if floori(t * 2) % 2 else HINT_COL)
			T("B: leave", 44, 160, 5.5, HINT_COL)
		if lobby_msg != "": T(lobby_msg, 160, 160, 6, "#e03030", "center", true)
	if ti.get("edit", "") != "":
		box(60, 100, 200, 44, "rgba(10,6,6,0.96)", "#6a3a2a")
		T("ENTER YOUR NAME" if ti.edit == "name" else "ENTER THE HOST'S IP ADDRESS", 160, 104, 6, "#e0c890", "center", true)
		T("A / ENTER: OK     B: CANCEL", 160, 137, 5, HINT_COL, "center")

# ---------------- update ----------------
func anim_player(dt: float) -> void:
	if pl.moving:
		pl.ft += dt * (10.0 if pl.run else 6.0)
		if floori(pl.ft) != pl.frame:
			pl.frame = floori(pl.ft) % 4
			if pl.frame % 2 == 0 and room: Sound.sfx("run" if pl.run else "step", surface_at(room, pl.x))
	else: pl.frame = 0
func near_obj() -> Variant:
	if room == null or not room.has("objs"): return null
	var best = null; var bd := 1e9; var px: float = pl.x
	for i in room.objs.size():
		var o: Dictionary = room.objs[i]; o._i = i
		if not visible(o) or not _t(o.get("label")): continue
		var w := _num(o.get("w"), 16.0)
		if px >= o.x - 6 and px <= o.x + w + 6:
			var d := absf(px - (o.x + w / 2.0))
			if d < bd: bd = d; best = o
	return best
func visible(o: Dictionary, rid := "") -> bool:
	if _t(o.get("if")) and not has(o.get("if")): return false
	if _t(o.get("ifnot")) and has(o.ifnot): return false
	if _t(o.get("once")) and _t(flags.get(once_key(o, rid))): return false
	return true
func once_key(o: Dictionary, rid := "") -> String: return "o:%s:%d" % [rid if rid != "" else roomId, int(o.get("_i", 0))]
## pid: who used it; rid: the room it is in (remote players can be elsewhere).
func interact(o: Dictionary, pid := -1, rid := "") -> void:
	if pid < 0: pid = me()
	if rid == "": rid = roomId
	var g0 := gen; var solo := {"pid": pid, "shared": false, "door": true}
	if _t(o.get("hide")):
		if pid == me(): pl.hidden = true; pl.x = o.x + _num(o.get("w"), 22.0) / 2.0; Sound.sfx("door")
		return
	if _t(o.get("lock")) and not has(o.lock):
		effect(solo, "sfx", "locked")
		var lm = o.get("lockMsg")
		await run(([lm] if lm is String else lm) if _t(lm) else ["It won't open."], solo); return
	if _t(o.get("to")):
		if _t(o.get("use")):
			if is_same(await run(o.use, sub_ctx(pid, o.use)), ABORT): return
		if g0 != gen: return
		await run([{"goto": o.to, "x": o.get("tx"), "dir": o.get("tdir")}], solo); return
	if _t(o.get("once")): flags[once_key(o, rid)] = true
	if _t(o.get("set")):
		for f in _arr(o.set): flags[f] = true
	var use = o.use if _t(o.get("use")) else ["Nothing of interest."]
	await run(use, sub_ctx(pid, use))

## Room triggers (walk-over areas), for any player.
func check_trigs(pid: int, rid: String, x: float) -> void:
	var rm = ch.rooms.get(rid)
	if rm == null: return
	var trig: Array = rm.get("trig", [])
	for i in trig.size():
		var tr: Dictionary = trig[i]; var key := "t:%s:%d" % [rid, i]
		if _t(flags.get(key)) and not _eq(tr.get("once"), false): continue
		if _t(tr.get("if")) and not has(tr.get("if")): continue
		if _t(tr.get("ifnot")) and has(tr.ifnot): continue
		if x >= tr.x and x <= tr.x + _num(tr.get("w"), 10.0): flags[key] = true; run_safe(tr.run, sub_ctx(pid, tr.run))

func _block_input() -> void:
	for k in IN: IN[k] = 0; PREV[k] = 0

## Overlays on this screen (puzzle, note, choice, dialogue, title card). True if one is open.
func update_overlays(dt: float) -> bool:
	pump_overlays()
	if puz: update_puzzle(dt); return true
	if paper:
		paper.t += dt
		if paper.t > 0.4 and pressed("a") and not paper.get("watch"): var pr: Dictionary = paper; paper = null; Sound.sfx("select"); resolve(pr.res)
		return true
	if choice:
		var c: Dictionary = choice; var n: int = c.opts.size()
		if not c.get("watch"):
			if repeat("u", dt) or repeat("l", dt): c.idx = (c.idx + n - 1) % n; Sound.sfx("select")
			if repeat("d", dt) or repeat("r", dt): c.idx = (c.idx + 1) % n; Sound.sfx("select")
			if pressed("a"): choice = null; Sound.sfx("confirm"); resolve(c.res, c.idx)
		return true
	if dlg:
		var d: Dictionary = dlg; var before := floori(d.shown); d.shown += dt * (120.0 if IN.b else 48.0)
		if floori(d.shown) != before and floori(d.shown) % 3 == 0 and d.shown < d.text.length(): Sound.sfx("blip")
		if pressed("a") and not d.get("watch"):
			if d.shown < d.text.length(): d.shown = float(d.text.length())
			else: dlg = null; resolve(d.res)
		return true
	if card: card.t += dt; return true
	return false

func update_player(dt: float) -> void:
	var locked: bool = ((running > 0 or shared_runs > 0) and chase == null) or fade > 0.5 or shot != null
	if room == null: return
	pl.moving = false; pl.run = false
	if pressed("f") and not pl.hidden and fade < 0.5 and shot == null:   # flashlight on/off
		pl.torch = not pl.torch; Sound.sfx("tick")
	touch.torch_on = pl.torch
	if not locked:
		if pl.hidden:
			if pressed("l") or pressed("r") or pressed("u") or pressed("a"): pl.hidden = false; Sound.sfx("door")
		else:
			var mv: int = (1 if IN.r else 0) - (1 if IN.l else 0)
			if mv:
				pl.dir = float(mv); pl.run = IN.b == 1; pl.moving = true
				pl.x += mv * (74.0 if pl.run else 42.0) * dt; pl.x = maxf(8.0, minf(_rw() - 8.0, pl.x))
			var o = near_obj()
			if o and (pressed("a") or (pressed("u") and (_t(o.get("to")) or _t(o.get("hide"))))):
				if Net.is_client() and coop and not _t(o.get("hide")):
					if _act_cd <= 0: _act_cd = 0.6; Net.act("interact", {"room": roomId, "i": int(o._i)})
				else: interact(o)
			if host_side(): check_trigs(me(), roomId, pl.x)

func update(dt: float) -> void:
	t += dt; poll_input()
	if Art.lightning > 0: Art.lightning -= dt
	if fade != fade_target:
		var sp := fade_spd * dt
		fade = minf(fade_target, fade + sp) if fade < fade_target else maxf(fade_target, fade - sp)
	# also when the screen was already at the target (fading to black while already black)
	if fade == fade_target and fade_res: var fr2 := fade_res; fade_res = null; resolve(fr2)
	if Net.active: net_tick(dt)
	if touch.editing:   # moving the on-screen buttons: the game waits
		if pressed("b") or pressed("p"): touch.finish_edit()
		return
	if mode == "title": update_title(dt); return
	if mode == "dead":
		deadT += dt
		if deadT > 1.5 and pressed("a"):
			if Net.is_client() and coop: Net.act("rewind")
			else: restore_checkpoint()
		return
	if mode == "credits":
		credT += dt
		if credT > 8 and pressed("a"): leave_coop(); to_title()
		return
	if mode != "game": return
	var solo := not coop
	if menu:
		update_menu(dt)
		if solo: return
		_block_input()
	elif pressed("p") and puz == null:
		open_menu()
		if solo: return
		_block_input()
	if host_side():
		var ts := timers
		for i in range(ts.size() - 1, -1, -1):
			var tm: Dictionary = ts[i]; tm.t -= dt
			if tm.t <= 0:
				ts.remove_at(i)
				if tm.gen == gen: resolve(tm.w)
	if flick > 0: flick -= dt
	if shake > 0: shake -= dt
	if glitch > 0: glitch -= dt
	if objT > 0: objT -= dt
	if toastT > 0: toastT -= dt
	if roomTitle > 0: roomTitle -= dt
	if _act_cd > 0: _act_cd -= dt
	shotT += dt
	var ui_open := update_overlays(dt)
	if solo and ui_open: return
	if not ui_open: update_player(dt)
	anim_player(dt)
	if host_side():
		if coop: remote_triggers()
		if update_killer(dt): return
	cam += (clamp_cam(pl.x - W / 2.0) - cam) * minf(1.0, dt * 5.0)

## Host: walk-over triggers for remote players who are free to move.
func remote_triggers() -> void:
	for pid in peers:
		var p: Dictionary = peers[pid]
		if busy.get(pid, 0) > 0 or ovl.get(pid, 0) > 0 or shared_runs > 0 or str(p.room) == "" or bool(p.hidden): continue
		check_trigs(pid, str(p.room), float(p.x))

func _has_overlay(pid: int) -> bool:
	if pid == me(): return puz != null or paper != null or choice != null or dlg != null or card != null
	return ovl.get(pid, 0) > 0

## Host: the killer hunts whoever is in his room. Returns true if someone died.
func update_killer(dt: float) -> bool:
	var k = killer
	if not k: return false
	var kr := str(k.get("room", roomId))
	var ps := players_in(kr)
	for p in ps:
		if _has_overlay(int(p.pid)): return false   # frozen while someone in his room reads/talks (as in solo)
	var rw: float = float(ch.rooms[kr].get("w", W)) if ch.rooms.has(kr) else W
	var here := me() in ps.map(func(p): return p.pid)
	if k.mode == "chase" and chase:
		chase.t += dt
		var targets := ps.filter(func(p): return not p.hidden)
		if targets.is_empty():
			if not k.passing:
				for p in ps:
					if absf(float(p.x) - k.x) < 16: die("HE SAW YOU HIDE"); return true
				k.passing = true
			k.x += k.dir * k.speed * 0.7 * dt; k.moving = true
			if k.x < -40 or k.x > rw + 40: var cr: Dictionary = chase; chase = null; killer = null; resolve(cr.res, "hid")
		else:
			var tgt: Dictionary = targets[0]
			for p in targets:
				if absf(float(p.x) - k.x) < absf(float(tgt.x) - k.x): tgt = p
			var dx: float = float(tgt.x) - k.x
			k.passing = false; k.dir = 1.0 if dx > 0 else -1.0; k.x += k.dir * k.speed * dt; k.moving = true
			if absf(dx) < 7: die(""); return true
			if absf(dx) < 50 and randf() < dt * 2 and int(tgt.pid) == me(): glitch = 0.2
		if here and floori(t * 1.6) != floori((t - dt) * 1.6): Sound.sfx("heartbeat")
	elif k.mode == "patrol":
		k.x += k.dir * k.speed * dt; k.moving = true
		if k.x < k.a: k.x = float(k.a); k.dir = 1.0
		if k.x > k.b: k.x = float(k.b); k.dir = -1.0
		for p in ps:
			if p.hidden: continue
			var ddx: float = float(p.x) - k.x
			if signf(ddx) == k.dir and absf(ddx) < _num(k.get("sight"), 70.0): die("THE GUARD SPOTTED YOU" if _t(k.get("guard")) else "HE SAW YOU"); return true
			if absf(ddx) < 8: die("THE GUARD CAUGHT YOU" if _t(k.get("guard")) else ""); return true
	elif k.mode == "walk":
		k.x += k.dir * k.speed * dt; k.moving = true
		if k.x < -60 or k.x > rw + 60: killer = null
	else: k.moving = false
	return false

func _process(delta: float) -> void:
	var dt := minf(0.05, delta)
	if not dbg.is_empty(): _debug_tick(); dt = 1.0 / 60.0
	var t0 := Time.get_ticks_usec()
	update(dt); render(); _flush()
	if dbg.has("perf"):
		_perf.append(Time.get_ticks_usec() - t0)
		if _perf.size() == 120:
			_perf.sort(); print("PERF cpu ms median=%.2f p90=%.2f max=%.2f" % [_perf[60] / 1000.0, _perf[108] / 1000.0, _perf[119] / 1000.0]); _perf.clear()

# ---------------- render ----------------
const LCOL := {"warm": Color8(255, 190, 110), "cool": Color8(140, 170, 220), "red": Color8(255, 40, 30), "green": Color8(120, 220, 150), "fire": Color8(255, 120, 40), "sodium": Color8(255, 170, 70)}
static func _ca(c: Color, a: float) -> Color: return Color(c.r, c.g, c.b, a)
func _lcol(l: Dictionary) -> Color: return LCOL.get(l.get("c"), LCOL.warm)
func _rgrad(cx: Ctx, x: float, y: float, r0: float, r: float, stops: Array) -> Grad:
	var gr := cx.createRadialGradient(x, y, r0, x, y, r)
	for s in stops: gr.addColorStop(s[0], s[1])
	return gr

func render_world() -> void:
	var rm: Dictionary = room; var camr := roundf(cam); var p := pl
	var th: Dictionary = Art.TH.get(rm.theme, {}); var outdoors := _t(th.get("out"))
	Art.player = p
	var sx := float(int(randf() * 4 - 2)) if shake > 0 else 0.0
	Art.drawRoomBG(g, rm, camr, t)
	g.save(); g.translate(-camr + sx, 0)
	var lights: Array = []
	var fstyle = Art.FACADE.get(rm.theme)
	var objs: Array = rm.get("objs", [])
	if fstyle:
		for i in objs.size():
			var o: Dictionary = objs[i]; o._i = i
			if _eq(o.get("k"), "door") and not _eq(o.get("facade"), false) and visible(o):
				Art.facade(g, o, o.get("facade") if _t(o.get("facade")) else fstyle, t); lights.append(Art.facadeLight(o))
	for pr in rm.get("props", []):
		if _t(pr.get("if")) and not has(pr.get("if")): continue
		if _t(pr.get("ifnot")) and has(pr.ifnot): continue
		if not _t(pr.get("fg")): Art.propShadow(g, pr); Art.drawProp(g, pr, t)
		var l = Art.propLight(pr, t)
		if l: lights.append(l)
	for i in objs.size():
		var o: Dictionary = objs[i]; o._i = i
		if not visible(o): continue
		if _t(o.get("k")):
			Art.propShadow(g, o); Art.drawProp(g, o, t)
			var l = Art.propLight(o, t)
			if l: lights.append(l)
		if _t(o.get("npc")):
			var nx: float = o.x + _num(o.get("w"), 16.0) / 2.0
			if o.npc == "CLARA": Art.child(g, nx, FLOOR, {"drip": true}, t)
			elif o.npc == "KILLER": Art.killer(g, nx, FLOOR, t, {"dir": _num(o.get("dir"), -1.0), "jitter": true})
			else:
				var base = Art.get(o.npc); var pp: Dictionary = base.duplicate() if base is Dictionary else {}
				pp.dir = _num(o.get("dir"), -1.0); pp.lying = o.get("lying"); Art.person(g, nx, FLOOR, pp, t)
	if killer and str(killer.get("room", roomId)) == roomId:
		var k: Dictionary = killer
		if _t(k.get("guard")):
			var cop: Dictionary = Art.COP.duplicate(); cop.merge({"dir": k.dir, "moving": k.get("moving", false), "frame": floori(t * 8) % 4, "light": true}, true)
			Art.person(g, k.x, FLOOR, cop, t); lights.append({"x": k.x + k.dir * 30, "y": 128.0, "r": 46.0, "a": 0.9, "c": "warm"})
		else: Art.killer(g, k.x, FLOOR, t, {"dir": k.dir, "moving": k.get("moving", false), "jitter": true, "weapon": k.mode == "chase", "glow": k.mode == "chase"})
	var show_pl: bool = not p.hidden and not _t(rm.get("noPlayer"))
	var carriers: Array = []   # [x, dir] of everyone holding a flashlight here
	var lit := _num(rm.get("dark"), 0.0) > 0.3
	for pid in peers:
		var op: Dictionary = peers[pid]
		if str(op.room) != roomId or bool(op.hidden) or _t(rm.get("noPlayer")): continue
		var on := bool(op.get("torch", true))
		var ol := look(Net.role_of(pid)); ol.merge({"dir": float(op.dir), "frame": int(op.frame), "moving": bool(op.moving), "light": lit and on}, true)
		Art.person(g, float(op.rx), FLOOR, ol, t)
		if on: carriers.append([float(op.rx), float(op.dir)])
	if show_pl:
		var el := look(my_role()); el.merge({"dir": p.dir, "frame": p.frame, "moving": p.moving, "light": lit and p.torch}, true)
		Art.person(g, p.x, FLOOR, el, t)
		if p.torch: carriers.append([p.x, p.dir])
	for pr in rm.get("props", []):
		if _t(pr.get("fg")) and (not _t(pr.get("if")) or has(pr.get("if"))): Art.drawProp(g, pr, t)
	g.restore()
	if not outdoors:   # dust motes, only visible where light falls
		for m in 40:
			var mx := fposmod(_h(m) * (W + 40) + sin(t * 0.3 + m) * 12 - fmod(camr * 0.6, W + 40) + W + 40, W + 40) - 20
			var my := 22 + fmod(_h(m + 7) * 120 + t * (2 + _h(m) * 3), 120)
			g.fillStyle = Color(230 / 255.0, 220 / 255.0, 200 / 255.0, 0.25 + _h(m * 3) * 0.35); g.fillRect(floorf(mx), floorf(my), 1, 1)
	# lighting
	var dark: float = float(darkOv) * 0.84 if darkOv != null else minf(0.6, _num(rm.get("dark"), 0.0) * 0.84)
	if flick > 0 and randf() < 0.5: dark = minf(0.97, dark + 0.5)
	if dark > 0:
		mask_vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
		lg.begin(); lg.fillStyle = Color.WHITE; lg.fillRect(0, 0, W, H)
		var flick_off := flick > 0 and randf() < 0.4
		var hole := [[0.0, Color(0, 0, 0, 1)], [1.0, Color(0, 0, 0, 0)]]
		if not flick_off:
			for l in lights:
				var a: float = l.a * ((0.7 + randf() * 0.3) if _t(l.get("flick")) else 1.0)
				var lx: float = l.x - camr + sx
				lg.alpha = minf(1.0, a); lg.fillStyle = _rgrad(lg, lx, l.y, 0, l.r, hole); lg.fillRect(lx - l.r, l.y - l.r, l.r * 2, l.r * 2)
		lg.alpha = 1.0
		if dark > 0.3:   # flashlight cones
			for cr in carriers:
				var cx0: float = cr[0]; var cd: float = cr[1]
				var fx: float = cx0 - camr + sx + cd * 10; var fy := FLOOR - 19
				lg.fillStyle = _rgrad(lg, fx, fy, 2, 120, [[0.0, Color(0, 0, 0, 0.95)], [0.7, Color(0, 0, 0, 0.5)], [1.0, Color(0, 0, 0, 0)]])
				lg.beginPath(); lg.moveTo(fx, fy); lg.lineTo(fx + cd * 130, fy - 46); lg.lineTo(fx + cd * 130, fy + 40); lg.closePath(); lg.fill()
				lg.fillStyle = _rgrad(lg, cx0 - camr, FLOOR - 16, 0, 36, [[0.0, Color(0, 0, 0, 0.65)], [1.0, Color(0, 0, 0, 0)]]); lg.fillRect(cx0 - camr - 36, FLOOR - 52, 72, 72)
		dark_mat.set_shader_parameter("dark", dark)
		g.alpha = 1.0; g.draw_mat("dark", Rect2(0, 0, W, H), mask_vp.get_texture())
		g.comp = "lighter"
		if dark > 0.3:   # warm flashlight tint
			for cr in carriers:
				var cd2: float = cr[1]; var wfx: float = float(cr[0]) - camr + sx + cd2 * 10; var wfy := FLOOR - 19
				g.fillStyle = _rgrad(g, wfx, wfy, 2, 125, [[0.0, Color(1, 235 / 255.0, 190 / 255.0, 0.16)], [1.0, Color(1, 235 / 255.0, 190 / 255.0, 0)]])
				g.beginPath(); g.moveTo(wfx, wfy); g.lineTo(wfx + cd2 * 130, wfy - 46); g.lineTo(wfx + cd2 * 130, wfy + 40); g.closePath(); g.fill()
		if not flick_off:
			for l in lights:
				var lx: float = l.x - camr + sx; var col := _lcol(l); var la := minf(1.0, float(l.a)); var ly: float = l.y; var lr: float = l.r
				g.alpha = 1.0
				g.fillStyle = _rgrad(g, lx, ly, 0, lr, [[0.0, _ca(col, 0.10)], [1.0, Color(0, 0, 0, 0)]]); g.fillRect(lx - lr, ly - lr, lr * 2, lr * 2)
				if _t(l.get("nohalo")): continue
				g.alpha = la
				var hr := 6 + lr * 0.14
				g.fillStyle = _rgrad(g, lx, ly, 0, hr, [[0.0, _ca(col, 0.55)], [1.0, _ca(col, 0)]]); g.fillRect(lx - hr, ly - hr, hr * 2, hr * 2)
				if sv.get("fx", true) != false and la > 0.5:
					var sw := 10 + lr * 0.7; var sg := g.createLinearGradient(lx - sw, 0, lx + sw, 0)
					sg.addColorStop(0, Color(120 / 255.0, 150 / 255.0, 1, 0)); sg.addColorStop(0.5, _ca(col, 0.22)); sg.addColorStop(1, Color(120 / 255.0, 150 / 255.0, 1, 0))
					g.fillStyle = sg; g.fillRect(lx - sw, ly - 0.5, sw * 2, 1)
				var shaft = l.get("shaft")
				g.alpha = 1.0
				if _eq(shaft, "down"):
					var bw := lr * 0.55; var bg := g.createLinearGradient(0, ly, 0, FLOOR)
					bg.addColorStop(0, _ca(col, 0.13 * la)); bg.addColorStop(1, _ca(col, 0.01))
					g.fillStyle = bg; g.beginPath(); g.moveTo(lx - 2, ly); g.lineTo(lx + 2, ly); g.lineTo(lx + bw, FLOOR); g.lineTo(lx - bw, FLOOR); g.closePath(); g.fill()
				elif _eq(shaft, "window"):
					var wx: float = l.x - camr + sx - l.w / 2.0; var sk := 46.0; var bg2 := g.createLinearGradient(0, l.top, 0, FLOOR + 6)
					bg2.addColorStop(0, _ca(col, 0.09 * la)); bg2.addColorStop(1, _ca(col, 0))
					g.fillStyle = bg2; g.beginPath(); g.moveTo(wx, l.top); g.lineTo(wx + l.w, l.top); g.lineTo(wx + l.w + sk, FLOOR + 6); g.lineTo(wx + sk, FLOOR + 6); g.closePath(); g.fill()
				if ly < 132 and _t(shaft):   # reflection on the floor
					var prr := lr * 0.55
					g.save(); g.translate(lx, FLOOR - 2); g.scale(1, 0.16); g.translate(-lx, -(FLOOR - 2))
					g.fillStyle = _rgrad(g, lx, FLOOR - 2, 0, prr, [[0.0, _ca(col, 0.2 * la)], [1.0, _ca(col, 0)]]); g.fillRect(lx - prr, FLOOR - 2 - prr, prr * 2, prr * 2); g.restore()
					if _t(rm.get("rain")) or outdoors:
						for ri in 4:
							var rw := 4 + ri * 2 + sin(t * 3 + ri * 1.7) * 2
							g.fillStyle = _ca(col, 0.07 * la * (1 - ri / 4.0)); g.fillRect(lx - rw + sin(t * 2 + ri) * 2, FLOOR + 3 + ri * 5, rw * 2, 1)
		g.alpha = 1.0; g.comp = "source-over"
	else:
		mask_vp.render_target_update_mode = SubViewport.UPDATE_DISABLED
	reflect_floor(rm, lights, camr, sx, dark, outdoors)
	if _t(rm.get("rain")):
		Art.rain(g, t, 90.0, 0.22); Art.rain(g, t * 1.7 + 50, 40.0, 0.12)
		g.fillStyle = Color(170 / 255.0, 180 / 255.0, 210 / 255.0, 0.45)
		for rs in 14:
			var ph := fmod(t * 3 + _h(rs) * 7, 1.0); var rx := floorf(_h(rs + floorf(t * 3 + _h(rs) * 7)) * W); var ry := 144 + floorf(_h(rs * 5) * 32)
			if ph < 0.3: g.fillRect(rx - 1, ry - 1, 1, 1); g.fillRect(rx + 1, ry - 1, 1, 1); g.fillRect(rx, ry, 1, 1)
	if _t(rm.get("fog")): g.fillStyle = Color(120 / 255.0, 130 / 255.0, 140 / 255.0, 0.05 + sin(t * 0.3) * 0.02); g.fillRect(0, 100, W, 80)
	if _t(rm.get("tint")): g.fillStyle = str(rm.tint); g.fillRect(0, 0, W, H)

# ---- mirror reflections on the floor (wet streets, tiles, polished boards) ----
const REFL := {"lakeside": [0.42, 1.6], "street": [0.5, 1.4], "forest": [0.18, 1.0], "fair": [0.38, 1.2], "lake": [0.5, 1.6], "dawn": [0.45, 1.4],
	"bath": [0.42, 0], "freezer": [0.4, 0], "asylum": [0.3, 0], "mirror": [0.6, 0], "clinic": [0.26, 0], "water": [0.4, 1.0], "void": [0.45, 0.5],
	"apartment": [0.16, 0], "office": [0.2, 0], "tower": [0.12, 0], "radio": [0.12, 0], "cinema": [0.16, 0], "warehouse": [0.16, 0], "archive": [0.12, 0], "memory": [0.16, 0]}
const RSRC := 58.0
const RDST := 30.0
## Each floor row shows a mirrored source row from just above the floor line, with a ripple offset.
const REFL_SHADER := """
shader_type canvas_item;
render_mode unshaded, blend_mix;
uniform sampler2D st : hint_screen_texture, filter_nearest;
uniform float base = 0.0;
uniform float amp = 0.0;
uniform float t = 0.0;
uniform float rain = 0.0;
uniform float rx0 = 0.0;
void fragment() {
	vec2 p = floor(UV * vec2(320.0, 180.0));
	float i = p.y - 150.0;
	if (i < 0.0 || p.x < rx0) { discard; }
	float k = i / 30.0, step = 58.0 / 30.0;
	float sy = 58.0 - 1.0 - i * step;
	float a = min(0.75, base * (1.0 - k * 0.85));
	float dx = amp > 0.0 ? sin(t * 1.7 + i * 0.85) * amp * (0.3 + k) + (rain > 0.5 ? sin(t * 9.0 + i * 2.3) * 0.6 : 0.0) : 0.0;
	float srcx = p.x - floor(dx + 0.5);
	if (srcx < rx0) { discard; }
	float srcy = 150.0 - 58.0 + max(0.0, sy - step + 1.0) + step * 0.5;
	vec3 c = texture(st, vec2(srcx + 0.5, floor(srcy) + 0.5) / vec2(320.0, 180.0)).rgb;
	COLOR = vec4(c, a);
}
"""
func reflect_floor(rm: Dictionary, lights: Array, camr: float, sx: float, dark: float, outdoors: bool) -> void:
	if sv.get("fx", true) == false: return
	var r: Array = REFL.get(rm.theme, [0.08, 0]); var base: float = r[0]; var amp: float = r[1]
	var wet := _t(rm.get("rain")) or outdoors
	if _t(rm.get("rain")): base += 0.12; amp = maxf(amp, 1.2)
	if rm.has("reflect"): base = float(rm.reflect)
	if base <= 0: return
	var rx0 := clampf(roundf(rm.shore - camr), 0, W) if rm.has("shore") else 0.0
	if rx0 >= W: return
	for kv in [["base", base], ["amp", amp], ["t", t], ["rain", 1.0 if _t(rm.get("rain")) else 0.0], ["rx0", rx0]]: refl_mat.set_shader_parameter(kv[0], kv[1])
	if not dbg_off.has("refl"): g.draw_mat("refl", Rect2(0, 0, W, H))
	if wet and dark > 0:   # long broken light streaks on wet ground
		g.comp = "lighter"
		for l in lights:
			if l.y > 140 or l.a < 0.4 or _t(l.get("nohalo")) or l.x - camr + sx < rx0: continue
			var col := _lcol(l); var lx: float = l.x - camr + sx; var w0: float = 1.5 + l.r * 0.05
			for j in int(RDST):
				var kk := j / RDST; var aa := 0.26 * minf(1.0, l.a) * (1 - kk) * (0.75 + 0.25 * sin(j * 0.7 + t * 3 + l.x))
				if aa <= 0.02: continue
				var ww := w0 * (1 + kk * 1.5) + sin(t * 3 + j) * 0.8; var ox2 := sin(t * 1.7 + j * 0.85) * amp * (0.3 + kk)
				g.fillStyle = _ca(col, aa); g.fillRect(roundf(lx - ww + ox2), FLOOR + j, maxf(1, roundf(ww * 2)), 1)
		g.comp = "source-over"
	g.fillStyle = Color(200 / 255.0, 210 / 255.0, 230 / 255.0, 0.05 + base * 0.12); g.fillRect(rx0, FLOOR, W - rx0, 1)
	if (outdoors or _t(rm.get("fog"))) and not dbg_off.has("mist"):   # ground mist
		for m in 6:
			var mw := 70 + _h(m * 11) * 60; var span := W + mw * 2
			var mx := fposmod(_h(m) * span + t * (3 + m) - camr * 0.3, span) - mw; var my := 140 + _h(m + 3) * 18
			var a := 0.06 + 0.03 * sin(t * 0.5 + m)
			g.save(); g.translate(mx, my); g.scale(1, 0.18); g.translate(-mx, -my)
			g.fillStyle = _rgrad(g, mx, my, 0, mw, [[0.0, Color(140 / 255.0, 150 / 255.0, 170 / 255.0, 1)], [1.0, Color(140 / 255.0, 150 / 255.0, 170 / 255.0, 0)]])
			g.alpha = a; g.fillRect(mx - mw, my - mw, mw * 2, mw * 2); g.alpha = 1.0; g.restore()

## Per-frame post-processing parameters (bloom, ghosting and grain live in the post shader).
func present() -> void:
	var fx_on: bool = sv.get("fx", true) != false
	var gl := glitch > 0 or randf() < 0.004
	post_mat.set_shader_parameter("fx", 1.0 if fx_on else 0.0)
	over_mat.set_shader_parameter("fx", 1.0 if fx_on else 0.0)
	over_mat.set_shader_parameter("t", t)
	if randf() < 0.5: post_mat.set_shader_parameter("noise_seed", randf() * 1000.0)
	post_mat.set_shader_parameter("noise_a", 0.05 + (0.12 if glitch > 0 else 0.0))
	if gl:
		var sl: Array = []
		for i in 4: sl.append(Vector4(floorf(randf() * H) / H, (2 + floorf(randf() * 10)) / H, (randf() * 16 - 8) / W, 0))
		post_mat.set_shader_parameter("slices", sl); post_mat.set_shader_parameter("glitch", 1.0)
		post_mat.set_shader_parameter("band_y", fmod(t * 90, H))
	else:
		post_mat.set_shader_parameter("glitch", 0.0); post_mat.set_shader_parameter("band_y", -1.0)

func timecode() -> String:
	var tt := floori(t * 30); return "00:%02d:%02d:%02d" % [(tt / 1800) % 60, (tt / 30) % 60, tt % 30]

func draw_ui() -> void:
	if shot != null:
		box(0, 0, W, 14, "#000"); box(0, H - 14, W, 14, "#000")
		if floori(t * 1.5) % 2: T("PLAY ▶", 10, 18, 7, "#e8e8e8", "left", true)
		T(timecode(), 310, 18, 6, "#e8e8e8", "right")
	if mode == "game" and room and shot == null:
		if roomTitle > 0 and _t(room.get("name")) and dlg == null:
			T(str(room.name).to_upper(), 160, 22, 7, Color(200 / 255.0, 180 / 255.0, 170 / 255.0, minf(1.0, roomTitle)), "center", true)
		if objT > 0 and obj != "" and dlg == null:
			box(6, 6, minf(260, obj.length() * 3.7 + 14), 11, "rgba(0,0,0,0.6)"); T("» " + obj, 10, 8, 5.5, "#c8a888")
		if toastT > 0: box(80, 34, 160, 13, "rgba(10,6,6,0.85)", "#5a3a2a"); T(toast_msg, 160, 37, 6, "#e0c890", "center")
		var o = near_obj() if ((dlg == null and puz == null and paper == null and running == 0 and not pl.hidden) or (chase and not pl.hidden)) else null
		if o and fade < 0.3:
			var lx: float = o.x + _num(o.get("w"), 16.0) / 2.0 - cam
			var verb := "▲ " if _t(o.get("to")) else ("▲ HIDE: " if _t(o.get("hide")) else "A: ")
			T(verb + str(o.label), maxf(40, minf(280, ux(lx))), uy(78), 6, "#e8dcc8", "center", true)
		if pl.hidden: T("HIDING — press any direction to leave", 160, 168, 5.5, "#a89888", "center")
		for pid in peers:   # names over the other players
			var op: Dictionary = peers[pid]
			if str(op.room) == roomId and not bool(op.hidden):
				T(Net.name_of(pid), clampf(ux(float(op.rx) - cam), 12, W - 12), uy(FLOOR - 38), 5, "#d8c8b0", "center", true)
		if waiting_msg != "": box(30, 150, 260, 12, "rgba(0,0,0,0.75)", "#5a3a2a"); T(waiting_msg, 160, 152.5, 5.5, "#e0c890" if floori(t * 2) % 2 else "#a89070", "center", true)
		if chase and not pl.hidden: T("RUN  (hold B)", 160, 168, 6, "#e03030" if floori(t * 4) % 2 else "#801010", "center", true)
	if card:
		box(0, 0, W, H, "#000"); var ca := clampf(minf(card.t * 1.5, (card.dur - card.t) * 2), 0, 1)
		var lines: Array = card.lines
		for i in lines.size():
			T(str(lines[i]), 160 + (2 if randf() < 0.03 else 0), 70 + i * 18 - (lines.size() - 1) * 6, 7 if i == 0 else 12,
				Color(160 / 255.0, 140 / 255.0, 130 / 255.0, ca) if i == 0 else Color(200 / 255.0, 40 / 255.0, 40 / 255.0, ca), "center", i > 0)
	if dlg:
		var d: Dictionary = dlg; var nar := not _t(d.who); var cut := shot != null
		var y0 := 124.0 if cut else 12.0; var bx := 34.0 if cut else 6.0; var bw := 252.0 if cut else 308.0; var bh := 42.0 if cut else 50.0
		box(bx, y0, bw, bh, "rgba(0,0,0,0.6)" if cut else ("rgba(0,0,0,0.82)" if nar else "rgba(8,5,6,0.9)"), "#2a2a2a" if nar else "#4a2a2a")
		if not nar:
			var who := str(d.who); var ny := y0 - 8 if cut else y0 + 49
			box(bx + 4, ny, who.length() * 4.6 + 10, 10, "#2a0e0e", "#5a2a2a"); T(who, bx + 9, ny + 1.5, 6, "#e8b8a0", "left", true)
		var lines := wrapt(d.text, bw - 16, 6.5); var shown := floori(d.shown); var cnt := 0
		for i in lines.size():
			var l: String = lines[i]; var vis := l.substr(0, maxi(0, shown - cnt)); cnt += l.length() + 1
			T(vis, bx + 8, y0 + 5 + i * 8.6, 6.5, "#b8b0c0" if nar else "#e8e0d8")
		if d.shown >= d.text.length() and floori(t * 3) % 2: T("▼", bx + bw - 8, y0 + bh - 10, 6, "#a05050", "center")
	if choice:
		var c: Dictionary = choice; panel(40, 60, 240, 20 + c.opts.size() * 16); sans = true
		if _t(c.get("q")): T(str(c.q), 160, 63, 7, "#e0d0c0", "center")
		for i in c.opts.size(): row(str(c.opts[i]), 54, 73 + i * 16, 212, 16, i == c.idx, 7.5, (func() -> void: c.idx = i) if not c.get("watch") else func() -> bool: return false)
		sans = false
	if paper:
		var pp: Dictionary = paper
		if pp.kind == "note":
			box(50, 14, 220, 152, "#cfc6b0", "#6a5a40"); box(50, 14, 220, 3, "#b8ae98")
			if pp.title != "": T(pp.title, 160, 20, 7, "#3a2a1a", "center", true)
			var nl := wrapt(pp.text, 200, 6)
			for i in nl.size(): T(nl[i], 60, 32 + i * 8.5, 6, "#2a2018")
		else:
			box(30, 14, 260, 152, "#050505", "#3a0a0a")
			T("▶ PLAY   " + pp.title, 38, 19, 6, "#e03030", "left", true); T(timecode(), 282, 19, 5, "#888", "right")
			var tl := wrapt(pp.text, 240, 6); var rev := floori(pp.t * 60); var cc := 0
			for i in tl.size():
				var l: String = tl[i]; var v := l.substr(0, maxi(0, rev - cc)); cc += l.length() + 1
				T(v, 40, 32 + i * 8.5, 6, "#d8d0c8" if i % 2 else "#e8e0d8")
			if randf() < 0.1: box(30, 14 + randf() * 150, 260, 2, "rgba(255,255,255,0.1)")
		if pp.t > 0.4 and floori(t * 3) % 2: T("A ▶", 262, 156, 6, "#5a3a2a" if pp.kind == "note" else "#a03030", "center", true)
	if puz: draw_puzzle()
	if clue and puz == null:
		box(176, 22, 138, 64, "rgba(12,8,6,0.92)", "#8a6a3a")
		T("CLUE · %s NEEDS THIS" % str(clue.who).to_upper(), 245, 25, 5, "#e0b060", "center", true)
		T(str(clue.title), 245, 33, 5.5, "#c8b8a8", "center", true)
		var cl := wrapt(str(clue.hint), 128, 5.5)
		for i in mini(cl.size(), 5): T(cl[i], 182, 43 + i * 8, 5.5, "#e8dcc8")
	if menu: draw_menu()

func render() -> void:
	apply_view(); hits.clear(); sans = false; g.begin(); ui.begin()
	if mode == "title": draw_title(); return
	if mode == "dead":
		g.fillStyle = "#000"; g.fillRect(0, 0, W, H); Art.staticNoise(g, maxf(0.0, 0.9 - deadT * 0.3))
		if deadT > 0.6: Art.drawShot(g, "killer_close", t, null)
		g.fillStyle = Color(0, 0, 0, minf(0.75, deadT * 0.3)); g.fillRect(0, 0, W, H)
		present(); T("SIGNAL LOST", 160, 50, 18, "#c02020", "center", true); T(deadMsg, 160, 80, 7, "#a89888", "center")
		if deadT > 1.5: T("A: REWIND TAPE", 160, 140, 7, "#e8d8c8" if floori(t * 2) % 2 else "#7a6a62", "center", true)
		return
	if mode == "credits": draw_credits(); return
	if mode != "game": g.fillStyle = "#000"; g.fillRect(0, 0, W, H); return
	if shot != null: Art.drawShot(g, shot, shotT, shotP)
	elif room: render_world()
	else: g.fillStyle = "#000"; g.fillRect(0, 0, W, H)
	if fade > 0: g.fillStyle = Color(0, 0, 0, fade); g.fillRect(0, 0, W, H)
	present(); draw_ui()

const CREDITS := ["THE GREYWATER TAPES", "", "A psychological horror in twenty chapters", "", "STORY · ART · CODE · MUSIC", "procedurally generated, frame by frame", "", "DETECTIVE ELIAS MARR", "DET. DANA REYES", "DR. VICTOR HALLOWAY", "CAPTAIN ROY HOLLIS", "DR. MIRIAM AMES", "LOU PENNER, WGRY 1340 AM", "", "IN MEMORY OF", "CLARA MARR · 1964 – 1971", "", "No voices were recorded.", "Only static.", "", "THANK YOU FOR LISTENING"]
func draw_credits() -> void:
	Art.drawShot(g, "static" if credEnding == "B" else "dawn", t, null); g.fillStyle = "rgba(0,0,0,0.6)"; g.fillRect(0, 0, W, H); present()
	var y0 := H + 10 - credT * 14
	if credEnding != "": T("ENDING A — STOP" if credEnding == "A" else "ENDING B — PLAY", 160, maxf(10, y0 - 30), 7, "#c03030", "center", true)
	for i in CREDITS.size():
		var y := y0 + i * 14
		if y > -10 and y < H: T(CREDITS[i], 160, y, 9 if i < 2 else 6.5, "#d83030" if i < 2 else "#c8b8a8", "center", i < 2)
	if credT > 8: T("A: RETURN TO TITLE", 160, 168, 6, "#e8d8c8" if floori(t * 2) % 2 else "#6a5a52", "center")

# ---------------- co-op: session, sync, messages ----------------
func _coop_ready() -> void:
	Net.game = self
	Net.session_ended.connect(func(reason: String) -> void:
		gen += 1; reset_overlays(); leave_coop(); to_title(); ti.page = "coop"; ti.sel = 0; lobby_msg = reason)
	Net.connected_ok.connect(func() -> void: if mode == "title": ti.page = "lobby_c"; lobby_msg = "")
	Net.connect_failed.connect(func() -> void: if mode == "title": ti.page = "join"; lobby_msg = "COULD NOT CONNECT")
	name_edit = LineEdit.new(); name_edit.visible = false; name_edit.max_length = 15
	name_edit.position = Vector2(80, 117); name_edit.size = Vector2(160, 13)
	name_edit.add_theme_font_override("font", fr); name_edit.add_theme_font_size_override("font_size", 7)
	for st in ["normal", "focus", "read_only"]:
		var sb := StyleBoxFlat.new(); sb.bg_color = Color8(20, 12, 10); sb.border_color = Color8(150, 100, 60) if st == "focus" else Color8(90, 60, 40)
		sb.set_border_width_all(1); sb.content_margin_left = 4; sb.content_margin_right = 4; sb.content_margin_top = 1; sb.content_margin_bottom = 1
		name_edit.add_theme_stylebox_override(st, sb)
	name_edit.add_theme_color_override("font_color", Color8(232, 220, 200)); name_edit.add_theme_color_override("caret_color", Color8(224, 160, 80))
	name_edit.add_theme_color_override("font_placeholder_color", Color8(110, 90, 80))
	name_edit.text_submitted.connect(func(_s: String) -> void: _edit_commit())
	uinode.add_child(name_edit)
	if dbg.has("host"):
		Net.host(dbg.host)
	elif dbg.has("join"):
		Net.join(dbg.join, dbg.get("name", "P2"))

func pname() -> String: return str(sv.get("name", "DETECTIVE"))
func my_role() -> int: return Net.role_of(me()) if coop else 0
## Co-op only: player 2's detective. Not part of the story, so no scene ever mentions him.
const KOVAC := {"coat": "#3c4636", "coat2": "#2c3428", "hair": "#4a2e1c", "skin": "#c69a7e", "tie": "#6a1a1a"}
func look(role: int) -> Dictionary:
	var base = [Art.ELIAS, KOVAC, Art.COP][clampi(role, 0, 2)]
	return (base as Dictionary).duplicate() if base is Dictionary else {}

func leave_coop() -> void:
	if Net.active: Net.leave()
	coop = false; peers = {}; busy = {}; ovl = {}; reqs = {}; clue = null; waiting_msg = ""; net_lock = false

func place_peer(pid: int, rid: String, x: float, dir: float, send := true) -> void:
	if not peers.has(pid): peers[pid] = {"room": "", "x": x, "rx": x, "dir": dir, "moving": false, "frame": 0, "hidden": false, "run": false}
	var p: Dictionary = peers[pid]; p.room = rid; p.x = x; p.rx = x; p.dir = dir; p.hidden = false
	if send: Net.fx([pid], "place", {"room": rid, "x": x, "dir": dir})

func sync_world(force := false, to := -1) -> void:
	var d := {"flags": flags, "inv": inv, "obj": obj, "props": prop_state()}
	var js := JSON.stringify(d)
	if to >= 0: Net.send_world_to(to, d); return
	if force or js != _world_last: _world_last = js; Net.send_world(d)

func net_tick(dt: float) -> void:
	for pid in peers:
		var p: Dictionary = peers[pid]; p.rx = lerpf(float(p.get("rx", p.x)), float(p.x), minf(1.0, dt * 12.0))
		if absf(p.rx - p.x) > 60: p.rx = p.x
	if killer is Dictionary and killer.has("tx"): killer.x = lerpf(float(killer.x), float(killer.tx), minf(1.0, dt * 12.0))
	if not coop or mode != "game" and mode != "dead": return
	_net_t += dt
	if _net_t < 1.0 / 15.0: return
	_net_t = 0.0
	if Net.is_host:
		var ps := {me(): {"room": roomId if room else "", "x": pl.x, "dir": pl.dir, "moving": pl.moving, "frame": pl.frame, "hidden": pl.hidden, "run": pl.run, "torch": pl.torch}}
		for pid in peers:
			var p: Dictionary = peers[pid]
			ps[pid] = {"room": p.room, "x": p.x, "dir": p.dir, "moving": p.moving, "frame": p.frame, "hidden": p.hidden, "run": p.run, "torch": p.get("torch", true)}
		var lock := {}
		for pid in peers: lock[pid] = busy.get(pid, 0) > 0 or shared_runs > 0
		var k = null
		if killer is Dictionary:
			k = {"x": killer.x, "dir": killer.dir, "mode": killer.mode, "moving": killer.get("moving", false), "guard": killer.get("guard", false), "room": killer.get("room", roomId)}
		Net.send_players({"p": ps, "k": k, "lock": lock, "chase": chase != null})
		sync_world()
	elif mode == "game" and room:
		Net.send_state({"room": roomId, "x": pl.x, "dir": pl.dir, "moving": pl.moving, "frame": pl.frame, "hidden": pl.hidden, "run": pl.run, "torch": pl.torch})

# host side
func net_state(pid: int, st: Dictionary) -> void:
	if not peers.has(pid): place_peer(pid, str(st.room), float(st.x), float(st.dir), false)
	var p: Dictionary = peers[pid]
	if str(p.room) != "" and str(st.room) != str(p.room): return   # in transit, or a stale packet from before a room change
	p.x = float(st.x); p.dir = float(st.dir); p.moving = bool(st.moving); p.frame = int(st.frame); p.hidden = bool(st.hidden); p.run = bool(st.run); p.torch = bool(st.get("torch", true))
func net_act(pid: int, kind: String, data: Variant) -> void:
	if dbg.has("netlog"): print("NETACT ", Net.name_of(pid), " ", kind, " ", data, " busy=", busy.get(pid, 0), " ovl=", ovl.get(pid, 0), " sh=", shared_runs, " room=", peers.get(pid, {}).get("room"))
	match kind:
		"interact":
			if mode != "game" or not peers.has(pid) or busy.get(pid, 0) > 0 or ovl.get(pid, 0) > 0 or shared_runs > 0: return
			var rid := str(data.room)
			if rid != str(peers[pid].room) or not ch.rooms.has(rid): return
			var objs: Array = ch.rooms[rid].get("objs", [])
			var i := int(data.i)
			if i < 0 or i >= objs.size(): return
			var o: Dictionary = objs[i]; o._i = i
			if visible(o, rid): interact(o, pid, rid)
		"rewind":
			if mode == "dead" and deadT > 1.0: restore_checkpoint()
func net_reply(pid: int, req: int, v: Variant) -> void:
	if reqs.has(req) and int(reqs[req].pid) == pid: resolve(reqs[req].w, v)
func net_peer_joined(pid: int) -> void:
	if mode == "game" and coop:
		Net.fx([pid], "chapter_join", chIdx); sync_world(true, pid)
		place_peer(pid, roomId, maxf(8.0, pl.x - 14.0), pl.dir)
		Net.fx([pid], "fadeset", 0.0)
		toast("%s JOINED" % Net.name_of(pid))
func net_peer_left(pid: int) -> void:
	peers.erase(pid); busy.erase(pid); ovl.erase(pid)
	for req in reqs.keys():
		if int(reqs[req].pid) == pid: resolve(reqs[req].w, _req_default(str(reqs[req].kind)))
	if mode == "game": toast("A PLAYER LEFT THE GAME")

# client side
func net_players(d: Dictionary) -> void:
	if not coop: return
	var seen := {}
	for k in d.p:
		var pid := int(k)
		if pid == me(): continue
		seen[pid] = true
		var st: Dictionary = d.p[k]
		if not peers.has(pid): place_peer(pid, str(st.room), float(st.x), float(st.dir), false)
		var p: Dictionary = peers[pid]
		if str(p.room) != str(st.room): p.rx = float(st.x)
		p.merge(st, true)
	for pid in peers.keys():
		if not seen.has(pid): peers.erase(pid)
	var k = d.k
	if k is Dictionary:
		if killer is Dictionary and str(killer.get("room")) == str(k.room): var kx: float = killer.x; killer = k; killer.tx = k.x; killer.x = kx
		else: killer = k; killer.tx = k.x
	else: killer = null
	net_lock = bool(d.lock.get(me(), false)); running = 1 if net_lock else 0
	chase = {"t": 0.0} if (bool(d.chase) and killer is Dictionary and str(killer.room) == roomId) else null
func net_world(d: Dictionary) -> void:
	if ch == null: return
	flags = d.flags; inv = d.inv
	if str(d.obj) != obj: obj = str(d.obj)
	restore_props(d.props)
func net_cmd(req: int, kind: String, data: Variant, watch: bool) -> void:
	if req == 0: client_fx(kind, data); return
	var res: Waiter = null
	if not watch:
		res = Waiter.new(); res.done.connect(func(v): Net.reply(req, v))
	open_local(kind, data, res, req, watch)
func net_close(req: int) -> void: close_local(req)
func client_fx(kind: String, v: Variant) -> void:
	match kind:
		"chapter", "chapter_join": client_chapter(int(v))
		"place": place_self(str(v.room), float(v.x), float(v.dir))
		"restore":
			gen += 1; reset_overlays(); running = 0; mode = "game"; place_self(str(v.room), float(v.x), float(v.dir)); fade = 1.0; fade_to(0.0)
		"die": die(str(v))
		"credits": roll_credits(str(v))
		_: apply_fx(kind, v)
func client_chapter(i: int) -> void:
	gen += 1; reset_overlays(); coop = true
	chIdx = i; ch = CHAPTERS[i]; mode = "game"; flags = {}; inv = []; obj = ""; killer = null; room = null; running = 0; chase = null
	if not ch.has("roomsDef"): ch.roomsDef = ch.rooms.duplicate(true)
	ch.rooms = ch.roomsDef.duplicate(true)
	fade = 0.0; fade_target = 0.0; Sound.mood(ch.get("music", "drone")); Sound.ambient(null)
func place_self(id: String, x: float, dir: float) -> void:
	if ch == null or not ch.rooms.has(id): return
	var rm: Dictionary = ch.rooms[id]
	if room and not _eq(room.get("id"), id): darkOv = null
	room = rm; rm.id = id; roomId = id; pl.x = x; pl.dir = dir; pl.hidden = false
	cam = clamp_cam(pl.x - W / 2.0); roomTitle = 3.0
	if _t(rm.get("music")): Sound.mood(rm.music)
	Sound.ambient(room_ambience(rm))
func _goto_local(d: Dictionary, res: Waiter) -> void:
	var g0 := gen; var nf := bool(d.get("nofade", false))
	if not nf:
		Sound.sfx("door"); await fade_to(1.0, 0.35)
		if g0 != gen: return
	place_self(str(d.id), _num(d.get("x"), 40.0), _num(d.get("dir"), pl.dir))
	if not nf:
		await fade_to(0.0, 0.35)
		if g0 != gen: return
	if res: resolve(res)

# ---------------- debug hooks (dev tools / tests) ----------------
func debug_goto(i: int, rid: String, x: float) -> void:
	if rid == "": rid = CHAPTERS[i].start.room
	gen += 1; reset_overlays(); chIdx = i; ch = CHAPTERS[i]; mode = "game"; flags = {}; inv = []; running = 0; killer = null; room = null
	if not ch.has("roomsDef"): ch.roomsDef = ch.rooms.duplicate(true)
	ch.rooms = ch.roomsDef.duplicate(true); fade = 0.0; fade_target = 0.0
	if coop and Net.is_host:
		Net.in_game = true; Net.fx(Net.pids(), "chapter", i)
		var k := 0
		for pid in Net.pids():
			if pid != me(): k += 1; place_peer(pid, rid, maxf(8.0, x - 16.0 * k), 1.0)
		sync_world(true)
	goto_room(rid, x, 1.0, true)
