extends Node2D
var ctx: Ctx
var f := 0
func _ready(): ctx = Ctx.new(get_canvas_item())
func _process(_d):
	f += 1
	var g := ctx; g.begin()
	var sk := g.createLinearGradient(0, 0, 0, 150); sk.addColorStop(0, '#05060b'); sk.addColorStop(1, '#3a4060')
	g.fillStyle = sk; g.fillRect(0, 0, 320, 150)
	g.fillStyle = '#16161a'; g.fillRect(0, 150, 320, 30)
	var mg := g.createRadialGradient(60, 40, 4, 60, 40, 40); mg.addColorStop(0, 'rgba(230,230,200,0.9)'); mg.addColorStop(1, 'rgba(0,0,0,0)')
	g.fillStyle = mg; g.fillRect(20, 0, 80, 80)
	# offset-centre radial (lit sphere)
	var fg := g.createRadialGradient(160 - 9, 60 - 9, 1, 160, 60, 30); fg.addColorStop(0, '#f0ead0'); fg.addColorStop(0.75, '#c8c0a0'); fg.addColorStop(1, '#5a5448')
	g.fillStyle = fg; g.beginPath(); g.arc(160, 60, 30, 0, TAU); g.fill()
	# curved path
	g.fillStyle = 'rgba(120,30,30,1)'; g.beginPath(); g.moveTo(230, 150); g.quadraticCurveTo(250, 60, 270, 150); g.bezierCurveTo(280, 120, 300, 120, 310, 150); g.closePath(); g.fill()
	# additive + alpha
	g.comp = 'lighter'; g.alpha = 0.5
	var lg := g.createRadialGradient(240, 140, 0, 240, 140, 50); lg.addColorStop(0, 'rgba(255,180,90,0.8)'); lg.addColorStop(1, 'rgba(255,180,90,0)')
	g.fillStyle = lg; g.fillRect(190, 90, 100, 100)
	g.comp = 'source-over'; g.alpha = 1
	g.save(); g.translate(100, 120); g.rotate(0.4); g.fillStyle = '#c8a888'; g.fillRect(-10, -5, 20, 10); g.restore()
	g.strokeStyle = '#88aacc'; g.line_width = 1; g.beginPath(); g.moveTo(10, 170); g.lineTo(80, 160); g.stroke()
	g.fillStyle = '#e0c890'; g.font_size = 8; g.fillText('DEAD AIR', 10, 100)
	if f == 6: get_viewport().get_texture().get_image().save_png('/tmp/claude-0/s/125993251967/scratchpad/godot/ctx.png'); get_tree().quit()
