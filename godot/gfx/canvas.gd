class_name Canvas
extends RefCounted
## Offscreen canvas, as used by the art code (document.createElement('canvas')).
## Drawing through getContext('2d') renders into a SubViewport that only re-renders on
## frames where something was drawn; putImageData turns it into a plain image texture.

static var host: Node   # set by the Art autoload; SubViewports live under it

var width := 0
var height := 0
var _vp: SubViewport
var _ctx: Ctx
var _img_tex: ImageTexture

func getContext(_kind := "2d") -> Ctx:
	if _ctx: return _ctx
	_vp = SubViewport.new()
	_vp.size = Vector2i(maxi(1, width), maxi(1, height))
	_vp.transparent_bg = true
	_vp.disable_3d = true
	_vp.canvas_item_default_texture_filter = Viewport.DEFAULT_CANVAS_ITEM_TEXTURE_FILTER_NEAREST
	_vp.render_target_update_mode = SubViewport.UPDATE_ONCE
	var root := Node2D.new(); _vp.add_child(root)
	host.add_child(_vp)
	_ctx = Ctx.new(root.get_canvas_item())
	_ctx.canvas = self
	return _ctx

func touched() -> void:
	if _vp: _vp.render_target_update_mode = SubViewport.UPDATE_ONCE

func get_texture() -> Texture2D:
	if _img_tex: return _img_tex
	if _vp: return _vp.get_texture()
	return null

func set_image(img: Image) -> void:
	if _img_tex: _img_tex.update(img)
	else: _img_tex = ImageTexture.create_from_image(img)


class ImgData:
	extends RefCounted
	var width: int
	var height: int
	var data: Array   # RGBA bytes as numbers; an Array so writes through aliases stick (JS semantics)
	func _init(w: int, h: int) -> void:
		width = w; height = h; data = []; data.resize(w * h * 4); data.fill(0)
	func to_image() -> Image:
		var b := PackedByteArray(); b.resize(data.size())
		for i in data.size(): b[i] = clampi(int(data[i]), 0, 255)
		return Image.create_from_data(width, height, false, Image.FORMAT_RGBA8, b)


class Pattern:
	extends RefCounted
	var tex: Texture2D
	func _init(t: Texture2D) -> void: tex = t
