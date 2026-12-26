"""python render_ao.py scene.blend outdir start end [step] [scale%] [samples]
Contact-shadow pass for the character only (white = open, dark = folds and creases)."""
import bpy, os, sys, time
blend, out, a, b, step, pct, smp = (sys.argv[1:] + ["1", "50", "12"][len(sys.argv) - 5:])[:7]
bpy.ops.wm.open_mainfile(filepath=os.path.abspath(blend))
s = bpy.context.scene; r = s.render
for o in list(s.objects):                      # park, petals and lamps are not needed
    top = o
    while top.parent: top = top.parent
    if o.type == "LIGHT" or top.name in ("Park", "DriftingPetals"): o.hide_render = True
def emit(name, ao):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; nt.nodes.clear()
    e = nt.nodes.new("ShaderNodeEmission"); m_o = nt.nodes.new("ShaderNodeOutputMaterial"); nt.links.new(e.outputs[0], m_o.inputs[0])
    if ao:
        n = nt.nodes.new("ShaderNodeAmbientOcclusion"); n.samples = 8; n.inputs["Distance"].default_value = .10
        nt.links.new(n.outputs["Color"], e.inputs[0])
    return m
ao, white = emit("AO", True), emit("White", False)
for o in s.objects:
    if o.type in ("MESH", "CURVES"):
        for sl in o.material_slots: sl.material = white if o.type == "CURVES" else ao
nt = s.world.node_tree; bg = nt.nodes["Background"]
for l in list(bg.inputs[0].links): nt.links.remove(l)
bg.inputs[0].default_value = (1, 1, 1, 1); bg.inputs[1].default_value = 1
s.view_settings.view_transform = "Raw"; s.cycles.samples = int(smp); s.cycles.max_bounces = 0
r.resolution_percentage = int(pct)
for f in range(int(a), int(b) + 1, int(step)):
    p = os.path.join(os.path.abspath(out), f"{f:04d}.png")
    if os.path.exists(p): continue
    t = time.time(); s.frame_set(f); r.filepath = p; bpy.ops.render.render(write_still=True)
    print("ao", f, round(time.time() - t, 1), "s", flush=True)
