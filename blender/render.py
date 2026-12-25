"""python render.py scene.blend outdir start end [step] [scale%] [samples]"""
import bpy, os, sys, time
blend, out, a, b, step, pct, smp = (sys.argv[1:] + ["1", "100", "40"][len(sys.argv) - 5:])[:7]
bpy.ops.wm.open_mainfile(filepath=os.path.abspath(blend))
s = bpy.context.scene
s.render.resolution_percentage = int(pct); s.cycles.samples = int(smp)
for f in range(int(a), int(b) + 1, int(step)):
    p = os.path.join(os.path.abspath(out), f"{f:04d}.png")
    if os.path.exists(p): continue            # resumable
    t = time.time()
    s.frame_set(f); s.render.filepath = p
    bpy.ops.render.render(write_still=True)
    print("frame", f, round(time.time() - t, 1), "s", flush=True)
