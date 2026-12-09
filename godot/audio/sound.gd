extends Node
## Sound API used by the game (mirrors the web build's Sound module).
## Temporary stub: the audio port replaces this with pre-rendered music, ambience and SFX.

var vol := {"music": 0.55, "sfx": 0.8}

func init() -> void: pass
func mood(_name: Variant) -> void: pass
func sfx(_name: String, _arg: Variant = null) -> void: pass
func ambient(_o: Variant) -> void: pass
func set_vol(m: float, s: float) -> void: vol.music = m; vol.sfx = s
func suspend(_on: bool) -> void: pass
