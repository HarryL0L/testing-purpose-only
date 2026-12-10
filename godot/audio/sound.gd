extends Node
## Sound API used by the game (mirrors the web build's Sound module): soundtrack moods, room
## ambience beds, one-shot effects and footsteps. Everything is the web build's procedural audio,
## rendered ahead of time by tools/audio/render_audio.js into res://audio. Music and ambience are
## seamless loops; effects come in a few random takes so repeats do not sound identical.

## Levels the files were rendered at; vol is the player's setting relative to these.
const BASE := {"music": 0.55, "sfx": 0.8}
var vol := {"music": 0.55, "sfx": 0.8}

## Takes per effect (keep in step with SFX in tools/audio/render_audio.js); footsteps have 6.
const TAKES := {"door": 3, "locked": 2, "pickup": 1, "blip": 4, "select": 3, "confirm": 2, "wrong": 2, "solved": 1, "stinger": 2,
	"static": 3, "tape": 2, "heartbeat": 2, "phone": 1, "thunder": 3, "metal": 2, "splash": 2, "fire": 2, "hum": 1, "gun": 2,
	"tick": 3, "death": 1}
const STEP_TAKES := 6
const SURFS := ["wood", "tile", "concrete", "soft", "grass", "gravel", "wet", "metal"]
const MOODS := ["title", "drone", "rain", "tension", "chase", "musicbox", "memory", "finale"]
const BEDS := ["rain", "wind", "water", "fire", "hum", "drip", "hiss"]
const FADE_IN := 1.5
const FADE_OUT := 1.2

var _mood: Variant = null
var _mus: Array = []        # [{p: AudioStreamPlayer, g: current gain, want: target gain, rate: per second}]
var _beds := {}             # bed -> {p, g, want}
var _pool: Array[AudioStreamPlayer] = []
var _cache := {}
var _last := {}
var _muted := false

func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS
	for i in 2:
		var p := AudioStreamPlayer.new(); add_child(p); _mus.append({"p": p, "g": 0.0, "want": 0.0, "rate": 1.0})
	for k in BEDS:
		var p := AudioStreamPlayer.new(); p.stream = _load("res://audio/amb/%s.ogg" % k, true); add_child(p)
		_beds[k] = {"p": p, "g": 0.0, "want": 0.0}
	_beds.hiss.want = 1.0   # the tape hiss never stops
	for i in 14:
		var p := AudioStreamPlayer.new(); add_child(p); _pool.append(p)

func _load(path: String, loop := false) -> AudioStream:
	if _cache.has(path): return _cache[path]
	var s: AudioStream = load(path) if ResourceLoader.exists(path) else null
	if s is AudioStreamOggVorbis: s.loop = loop
	_cache[path] = s
	return s

func init() -> void: pass   # audio needs no unlock gesture here (the web build did)

## Switch the soundtrack; the old mood fades out while the new one fades in. null/"silence" = none.
func mood(name: Variant) -> void:
	if name == _mood: return
	_mood = name
	var cur: Dictionary = _mus[0]
	cur.want = 0.0; cur.rate = 1.0 / FADE_OUT
	_mus.reverse()   # the free player becomes current
	var nxt: Dictionary = _mus[0]
	if name is String and name in MOODS:
		nxt.p.stream = _load("res://audio/music/%s.ogg" % name, true); nxt.p.play(); nxt.g = 0.0; nxt.want = 1.0; nxt.rate = 1.0 / FADE_IN
	else: nxt.want = 0.0; nxt.p.stop()

## One-shot effect. step/run take the floor surface as arg.
func sfx(name: String, arg: Variant = null) -> void:
	if _muted or vol.sfx <= 0.0: return
	var path: String; var pitch := 1.0
	if name == "step" or name == "run":
		var surf: String = arg if arg is String and arg in SURFS else "concrete"
		var key := "%s_%s" % [surf, "run" if name == "run" else "walk"]
		path = "res://audio/steps/%s_%d.ogg" % [key, _pick(key, STEP_TAKES)]; pitch = randf_range(0.97, 1.03)
	elif TAKES.has(name):
		path = "res://audio/sfx/%s_%d.ogg" % [name, _pick(name, TAKES[name])]
	else: return
	var s := _load(path)
	if s == null: return
	var p := _free_player()
	p.stream = s; p.pitch_scale = pitch; p.volume_db = linear_to_db(vol.sfx / BASE.sfx); p.play()

func _pick(key: String, n: int) -> int:
	var v := randi() % n
	if n > 1 and v == _last.get(key, -1): v = (v + 1) % n
	_last[key] = v; return v

func _free_player() -> AudioStreamPlayer:
	var best: AudioStreamPlayer = _pool[0]; var best_t := -1.0
	for p in _pool:
		if not p.playing: return p
		var t := p.get_playback_position()
		if t > best_t: best = p; best_t = t   # all busy: cut the one that has played longest
	return best

## Room ambience: {rain: 0..1, wind, water, fire, hum, drip: bool/number}; null = quiet room.
func ambient(o: Variant) -> void:
	var d: Dictionary = o if o is Dictionary else {}
	for k in ["rain", "wind", "water", "fire", "hum", "drip"]:
		var v = d.get(k, false)
		_beds[k].want = float(v) if (v is float or v is int) else (1.0 if v == true else 0.0)

func set_vol(m: float, s: float) -> void: vol.music = m; vol.sfx = s
func suspend(on: bool) -> void:
	_muted = on; AudioServer.set_bus_mute(0, on)

func _process(dt: float) -> void:
	for m in _mus:
		m.g = move_toward(m.g, m.want, dt * m.rate)
		var p: AudioStreamPlayer = m.p
		if m.g <= 0.0005 and m.want == 0.0:
			if p.playing: p.stop()
		else: p.volume_db = linear_to_db(maxf(0.0001, m.g * vol.music / BASE.music))
	for k in _beds:
		var b: Dictionary = _beds[k]; var p: AudioStreamPlayer = b.p
		b.g = move_toward(b.g, b.want, dt / 1.2)
		var lv: float = b.g * vol.sfx / BASE.sfx
		if lv <= 0.0005:
			if p.playing: p.stop()
			continue
		if not p.playing and p.stream: p.play(randf() * p.stream.get_length() * 0.9)
		p.volume_db = linear_to_db(lv)
