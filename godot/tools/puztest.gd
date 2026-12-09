extends Node
## Dev tool: plays every puzzle in data/chapters.json through the real game loop with simulated key presses.
## For each one: solve it (expects true), give a wrong answer (expects the error message and no exit),
## back out with B (expects false) and, for timed puzzles, wait out the clock (expects "timeout").
## godot --path godot res://tools/puztest.tscn [-- shots=/dir]
const DT := 1.0 / 60.0
var g: Node
var result: Variant = null
var done := false
var fails := 0
var shots := ""

func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("shots="): shots = a.substr(6)
	g = load("res://main.tscn").instantiate()
	add_child(g)
	g.set_process(false)
	await get_tree().process_frame
	var data: Dictionary = JSON.parse_string(FileAccess.get_file_as_string("res://data/chapters.json"))
	var found: Array = []
	_walk(data.chapters, "ch", found)
	print("PUZTEST %d puzzles" % found.size())
	var idx := 0
	for f in found:
		await _test(f[0], f[1], idx); idx += 1
	print("PUZTEST DONE failures=%d" % fails)
	get_tree().quit(1 if fails else 0)

func _walk(o: Variant, path: String, out: Array) -> void:
	if o is Dictionary:
		if o.get("puzzle") is Dictionary: out.append([path, o])
		for k in o: _walk(o[k], path + "/" + str(k), out)
	elif o is Array:
		for i in o.size(): _walk(o[i], path + "/" + str(i), out)

func _check(ok: bool, what: String) -> void:
	if not ok: fails += 1
	print(("  ok   " if ok else "  FAIL ") + what)

func _open(p: Dictionary) -> void:
	result = null; done = false
	var f := func() -> void:
		result = await g.open_puzzle(p); done = true
	f.call()

func _frame(keys: Dictionary = {}) -> void:
	for k in g.IN: g.KEYS[k] = keys.get(k, 0)
	g.update(DT); g._flush()

func _tap(k: String) -> void:
	_frame({k: 1}); _frame()

func _idle(sec: float) -> void:
	for i in int(sec / DT):
		if done: return
		_frame()

func _move(k_minus: String, k_plus: String, from: int, to: int, n: int) -> void:
	var fwd := posmod(to - from, n); var back := posmod(from - to, n)
	for i in (fwd if fwd <= back else back): _tap(k_plus if fwd <= back else k_minus)

# --- solvers: feed the inputs a player would ---
func _solve(p: Dictionary, wrong := false) -> void:
	var pz: Dictionary = g.puz
	match p.type:
		"keypad":
			var code := str(p.code)
			if wrong: code = code.substr(0, code.length() - 1) + str((int(code[-1]) + 1) % 10)
			for ch in code:
				_move("l", "r", pz.cur, g.KEYPAD.find(ch), 12); _tap("a")
		"tuner":
			var target := int(roundf(float(p.target) * 10.0)) + (15 if wrong else 0)
			while int(roundf(pz.f * 10.0)) != target:
				var before: float = pz.f
				_tap("r" if pz.f * 10.0 < target else "l")
				if pz.f == before: break
			_idle(1.6 if not wrong else 2.0)
		"switches":
			var presses := _switch_plan(pz)
			if wrong: presses = [presses[0] if presses.size() else 0]; presses.append(presses[0])
			for i in presses:
				_move("l", "r", pz.cur, i, pz.n); _tap("a")
		"sequence":
			var ans: Array = p.answer.duplicate()
			if wrong: ans[0] = (int(ans[0]) + 1) % p.symbols.size()
			for v in ans:
				if wrong and g.puz.seq.is_empty() and v != ans[0]: break
				_move("l", "r", pz.cur, int(v), p.symbols.size()); _tap("a")
		"dial":
			var mx := int(p.get("max", 40))
			var combo: Array = p.combo.duplicate()
			if wrong: combo[-1] = (int(combo[-1]) + 1) % mx
			for v in combo:
				_move("l", "r", pz.v, int(v), mx); _tap("a")
	if not wrong: _idle(1.5)

## Presses (by index) that turn st into target; brute force over subsets (n <= 10).
func _switch_plan(pz: Dictionary) -> Array:
	var n: int = pz.n; var lights := str(pz.get("mode", "")) == "lights"
	for mask in 1 << n:
		var st: Array = pz.st.duplicate()
		for i in n:
			if mask & (1 << i):
				for j in ([i - 1, i, i + 1] if lights else [i]):
					if j >= 0 and j < n: st[j] = 1 - st[j]
		var ok := true
		for i in n:
			if st[i] != (int(pz.target[i]) if pz.get("target") else 1): ok = false
		if ok:
			var out: Array = []
			for i in n: if mask & (1 << i): out.append(i)
			return out
	return [-1]

func _shot(name: String) -> void:
	if shots == "": return
	g.render(); await RenderingServer.frame_post_draw
	get_viewport().get_texture().get_image().save_png(shots + "/" + name + ".png")

func _test(path: String, c: Dictionary, idx: int) -> void:
	var p: Dictionary = c.puzzle
	var seg := path.split("/")
	g.debug_goto(int(seg[1]), seg[3], 160.0)
	for i in 90: _frame()
	g.reset_overlays(); g.puz = null
	print("%s  %s \"%s\"%s" % [path, p.type, p.get("title", ""), (" time=%ss" % p.time) if p.get("time") else ""])
	_check(c.has("ok"), "script has an ok branch")
	if p.get("time"): _check(c.has("timeout") or c.has("fail"), "timed puzzle has a timeout/fail branch")
	# 1) solve
	_open(p)
	await _shot("%02d_%s_open" % [idx, p.type])
	var t0: float = g.puz.t
	_solve(p)
	_check(done and result is bool and result == true, "solved -> result true (got %s, done=%s)" % [result, done])
	if p.get("time") and g.puz == null: _check(true, "solved inside the %ss limit" % p.time)
	if not done: g.puz = null
	# 2) wrong answer: stays open, shows a message (switches have no wrong state, tuner just doesn't lock)
	_open(p)
	_solve(p, true)
	if p.type in ["keypad", "sequence", "dial"]:
		_check(not done and g.puz != null and g.puz.msgT > 0 and g.puz.msg != "", "wrong answer -> message \"%s\", stays open" % (g.puz.msg if g.puz else "?"))
		await _shot("%02d_%s_wrong" % [idx, p.type])
	else:
		_check(not done and g.puz != null, "wrong input -> stays open, not solved")
	# 3) back out with B
	if not done: _tap("b")
	_check(done and result is bool and result == false, "B -> result false (got %s)" % [result])
	# 4) timeout
	if p.get("time"):
		_open(p)
		_idle(float(p.time) + 1.0)
		_check(done and str(result) == "timeout", "clock runs out -> \"timeout\" (got %s)" % [result])
	g.puz = null
