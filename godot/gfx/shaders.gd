class_name Shaders
extends RefCounted
## Shaders for lighting and the VHS look. These replace the web build's per-frame canvas passes.

## Darkness overlay: the mask holds how much light reaches each pixel (1 = none).
const DARK := """
shader_type canvas_item;
render_mode unshaded, blend_mix;
uniform float dark = 0.5;
void fragment() {
	float m = texture(TEXTURE, UV).r;
	COLOR = vec4(3.0 / 255.0, 4.0 / 255.0, 12.0 / 255.0, dark * m);
}
"""

## Bloom source: the frame cubed (keeps only bright areas), drawn small with linear filtering.
const BLOOM_SRC := """
shader_type canvas_item;
render_mode unshaded, blend_disabled;
uniform sampler2D src : filter_linear;
void fragment() {
	vec3 c = texture(src, UV).rgb;
	COLOR = vec4(c * c * c, 1.0);
}
"""

## Final image: chroma ghost, bloom, film grain and tracking glitches on the 320x180 frame.
const POST := """
shader_type canvas_item;
render_mode unshaded, blend_disabled;
uniform sampler2D frame_tex : filter_nearest;
uniform sampler2D bloom_tex : filter_linear;
uniform float fx = 1.0;
uniform float noise_a = 0.05;
uniform float noise_seed = 0.0;
uniform float glitch = 0.0;
uniform vec4 slices[4];
uniform float band_y = -1.0;
void fragment() {
	vec2 uv = UV;
	if (fx > 0.5 && glitch > 0.5) {
		for (int i = 0; i < 4; i++) {
			vec4 s = slices[i];
			if (uv.y >= s.x && uv.y < s.x + s.y) uv.x -= s.z;
		}
	}
	vec3 col = texture(frame_tex, uv).rgb;
	if (uv.x < 0.0 || uv.x > 1.0) col = vec3(0.0);
	if (fx > 0.5) {
		col += texture(frame_tex, uv - vec2(1.0 / 320.0, 0.0)).rgb * 0.12;
		vec2 p = uv * vec2(320.0, 180.0);
		col += texture(bloom_tex, (p + vec2(2.0, 2.0)) / vec2(324.0, 184.0)).rgb * 0.55;
		col += texture(bloom_tex, (p + vec2(8.0, 6.0)) / vec2(336.0, 192.0)).rgb * 0.3;
		vec2 cell = floor(uv * vec2(160.0, 90.0));
		float n = fract(sin(dot(cell + vec2(noise_seed * 13.1, noise_seed * 7.7), vec2(12.9898, 78.233))) * 43758.5453);
		col = mix(col, vec3(n), noise_a);
		if (band_y >= 0.0 && p.y >= band_y && p.y < band_y + 6.0) col = mix(col, vec3(1.0), 0.06);
	}
	COLOR = vec4(col, 1.0);
}
"""

## Scanlines, vignette and the bottom tracking line, over the image and the UI.
const OVERLAY := """
shader_type canvas_item;
render_mode unshaded, blend_mix;
uniform float fx = 1.0;
uniform float t = 0.0;
void fragment() {
	if (fx < 0.5) { COLOR = vec4(0.0); }
	else {
		vec2 p = UV * vec2(320.0, 180.0);
		float scan = fract(p.y) < 0.34 ? 0.28 : 0.0;
		float d = length(p - vec2(160.0, 90.0));
		float vig = clamp((d - 63.0) / (198.4 - 63.0), 0.0, 1.0) * 0.65;
		float a = 1.0 - (1.0 - scan) * (1.0 - vig);
		vec4 c = vec4(0.0, 0.0, 0.0, a);
		float ly = 180.0 - 3.0 - sin(t * 0.7) * 2.0;
		if (p.y >= ly && p.y < ly + 1.0) c = mix(c, vec4(1.0, 1.0, 1.0, 1.0), 0.03);
		COLOR = c;
	}
}
"""

static func material(code: String) -> ShaderMaterial:
	var sh := Shader.new(); sh.code = code
	var m := ShaderMaterial.new(); m.shader = sh
	return m
