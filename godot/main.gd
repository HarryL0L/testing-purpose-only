extends Node2D
# Placeholder until the engine port lands: proves the Android export pipeline.
func _draw():
	draw_rect(Rect2(0, 0, 320, 180), Color(0.03, 0.03, 0.05))
	draw_string(ThemeDB.fallback_font, Vector2(110, 95), "DEAD AIR", HORIZONTAL_ALIGNMENT_LEFT, -1, 16, Color(0.85, 0.15, 0.15))
