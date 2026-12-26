"""python fit_outfit.py garment.glb out.blend top_mesh_name skirt_mesh_name
Fits a downloaded top + skirt to the character: straightens and scales the garment, poses her arms into the
sleeves, copies skin weights from the posed body, then takes the garment back to the rig's rest pose."""
import bpy, sys, os, math
import numpy as np
from mathutils import Vector, Matrix
from mathutils.kdtree import KDTree
GLB, OUT, TOP, SKIRT = sys.argv[1:5]
SCALE = float(os.environ.get("FIT_SCALE", ".94"))
HERE = os.path.dirname(os.path.abspath(__file__))
bpy.ops.wm.read_factory_settings(use_empty=True)
with bpy.data.libraries.load(os.path.join(HERE, "assets", "woman_base.blend")) as (a, b): b.objects = ["rig", "body"]
rig, body = b.objects
for o in (rig, body): bpy.context.scene.collection.objects.link(o)
bpy.ops.import_scene.gltf(filepath=GLB); bpy.context.view_layer.update()
objs = {}
for o in bpy.data.objects:
    if o.type == "MESH" and o is not body:
        k = "top" if TOP in o.name else "skirt" if SKIRT in o.name else None
        if k: objs[k] = o
def pts(o): return np.array([(o.matrix_world @ v.co)[:] for v in o.data.vertices])
P = {k: pts(o) for k, o in objs.items()}
unit = .01 if np.ptp(P["top"][:, 2]) > 10 else 1
for k in P: P[k] = P[k] * unit
# ---- straighten: the two cuffs are the lowest points of the top; the line through them is her left-right axis
T = P["top"]; low = T[T[:, 2] < T[:, 2].min() + .05]
c0 = low[np.argmax(low[:, 0])]; A = low[np.linalg.norm(low - c0, axis=1) < .15].mean(0)
rest_ = T[np.linalg.norm(T[:, :2] - A[:2], axis=1) > .25]; low2 = rest_[rest_[:, 2] < rest_[:, 2].min() + .05]; B = low2.mean(0)
yaw = -math.atan2(A[1] - B[1], A[0] - B[0])
yaw = math.radians(float(os.environ.get("FIT_YAW", math.degrees(yaw)))); cs, sn = math.cos(yaw), math.sin(yaw)
R = np.array([[cs, -sn, 0], [sn, cs, 0], [0, 0, 1]])
for k in P: P[k] = P[k] @ R.T * SCALE
T, S = P["top"], P["skirt"]
wz = S[:, 2].max(); ring = S[(S[:, 2] < wz - .06) & (S[:, 2] > wz - .10)]      # below the slanted waist edge
xm = (ring[:, 0].min() + ring[:, 0].max()) / 2; ym = (ring[:, 1].min() + ring[:, 1].max()) / 2
cuffs = [T[(T[:, 0] - xm) * s_ > .12] for s_ in (1, -1)]
print("waist centre", round(xm, 3), "cuff centre", round((cuffs[0][:, 0].max() + cuffs[1][:, 0].min()) / 2, 3), "waist size", np.ptp(ring, axis=0).round(3))
bw = np.array([v.co[:] for v in body.data.vertices]); bw = bw[(np.abs(bw[:, 2] - .92) < .02) & (np.abs(bw[:, 0]) < .2)]
BYM = (bw[:, 1].min() + bw[:, 1].max()) / 2; print("her hips", np.ptp(bw, axis=0).round(3), "centre y", BYM.round(3))
# shoulders of the garment: widest torso line below the neck; place them on her shoulder joints
sh = rig.data.bones["upperarm_l"].head_local
bz = float(os.environ.get("FIT_WAIST", ".985"))
off = np.array([-xm + float(os.environ.get("FIT_X", "0")), BYM - ym + float(os.environ.get("FIT_Y", "0")), bz - wz])
for k in P: P[k] = P[k] + off
T, S = P["top"], P["skirt"]
# the mannequin may lean or twist: shift and turn the upper part so the neck opening sits on her neck
if os.environ.get("FIT_NECK"):                 # raw x,y (metres) of the centre of the neck opening
    N = R @ np.array([float(x) for x in os.environ["FIT_NECK"].split(",")] + [0]) * SCALE + off
    d_ = np.array([0, -.020]) - N[:2]; tw = math.radians(float(os.environ.get("FIT_TWIST", "0")))
    q = T.copy(); u = np.clip((q[:, 2] - bz) / .28, 0, 1); u = u * u * (3 - 2 * u)
    c_, s_ = np.cos(tw * u), np.sin(tw * u); x, y = q[:, 0].copy(), q[:, 1] - BYM
    q[:, 0], q[:, 1] = x * c_ - y * s_ + d_[0] * u, x * s_ + y * c_ + BYM + d_[1] * u
    rl = math.radians(float(os.environ.get("FIT_ROLL", "0"))); q[:, 2] += np.tan(rl) * np.clip(q[:, 0], -.17, .17) * u   # level the shoulders
    P["top"] = T = q; print("neck shift", d_.round(3))
print("yaw", round(math.degrees(yaw), 1), "top z", T[:, 2].min().round(3), T[:, 2].max().round(3), "skirt z", S[:, 2].min().round(3), S[:, 2].max().round(3))
# ---- pose her arms along the sleeves
tail = {}
def centre(side, z, dz=.015):
    q = T[(np.abs(T[:, 2] - z) < dz) & (T[:, 0] * side > 0)]
    q = q[np.abs(q[:, 0]) > np.abs(q[:, 0]).max() - .085]
    return Vector(((q[:, 0].min() + q[:, 0].max()) / 2, (q[:, 1].min() + q[:, 1].max()) / 2, z))
def pose_dir(name, d):
    pb = rig.pose.bones[name]; bpy.context.view_layer.update()
    cur = (pb.tail - pb.head).normalized(); q = cur.rotation_difference(d.normalized())
    m = Matrix.Translation(pb.head) @ q.to_matrix().to_4x4() @ Matrix.Translation(-pb.head) @ pb.matrix
    pb.matrix = m; bpy.context.view_layer.update()
for s, sd in (("l", 1), ("r", -1)):
    cz = T[T[:, 0] * sd > .1][:, 2].min()
    wrist = centre(sd, cz + .03); head = rig.pose.bones[f"upperarm_{s}"].head.copy()
    elbow = centre(sd, wrist.z + (head.z - wrist.z) * .49)
    pose_dir(f"upperarm_{s}", elbow - head)
    pose_dir(f"lowerarm_{s}", wrist - rig.pose.bones[f"lowerarm_{s}"].head)
    pose_dir(f"hand_{s}", wrist - elbow)
    print(s, "shoulder", [round(x, 3) for x in head], "elbow", [round(x, 3) for x in elbow], "cuff", [round(x, 3) for x in wrist], "her wrist", [round(x, 3) for x in rig.pose.bones[f"hand_{s}"].head])
# ---- copy skin weights from the posed body
names = [g.name for g in body.vertex_groups]; ok = {b.name for b in rig.data.bones}; bi = {n: i for i, n in enumerate(sorted(ok))}
M = np.zeros((len(bi), 4, 4))
for n, i in bi.items(): M[i] = np.array(rig.pose.bones[n].matrix @ rig.data.bones[n].matrix_local.inverted())
W = np.zeros((len(body.data.vertices), len(bi)))
for v in body.data.vertices:
    for g in v.groups:
        if names[g.group] in bi: W[v.index, bi[names[g.group]]] += g.weight
W /= np.maximum(W.sum(1, keepdims=True), 1e-6)
co = np.array([v.co[:] + (1,) for v in body.data.vertices])
posed = np.einsum("vb,bij,vj->vi", W, M, co)[:, :3]
torso_only = [i for n, i in bi.items() if n.startswith(("spine", "pelvis", "clavicle", "upperarm", "lowerarm", "neck"))]
keep = np.nonzero(W[:, torso_only].sum(1) > .6)[0]
kd = KDTree(len(keep))
for j, i in enumerate(keep): kd.insert(posed[i], int(i))
kd.balance()
o = objs["top"]; me = o.data
o.parent = None; o.matrix_world = Matrix(); objs["skirt"].parent = None; objs["skirt"].matrix_world = Matrix()
for k in objs: objs[k].data.vertices.foreach_set("co", P[k].astype(np.float32).reshape(-1))
import bmesh
for k in objs:                                # weld the UV splits so the cloth is one sheet
    bm = bmesh.new(); bm.from_mesh(objs[k].data); bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=.00015); bm.to_mesh(objs[k].data); bm.free()
    d = objs[k].data
    if d.has_custom_normals: 
        bpy.context.view_layer.objects.active = objs[k]; bpy.ops.mesh.customdata_custom_splitnormals_clear()
    d.polygons.foreach_set("use_smooth", [True] * len(d.polygons)); d.update()
Q = np.array([v.co[:] for v in me.vertices]); w = np.zeros((len(Q), len(bi)))
for i, q in enumerate(Q):
    for c, j, d in kd.find_n(q, 8): w[i] += W[j] / (d * d + 1e-5)
w /= w.sum(1, keepdims=True)
E_ = np.array([e.vertices[:] for e in me.edges]); deg = np.bincount(E_.reshape(-1), minlength=len(Q))[:, None]
for _ in range(14):                           # smooth weights: thick cloth bends in wide curves
    acc = np.zeros_like(w); np.add.at(acc, E_[:, 0], w[E_[:, 1]]); np.add.at(acc, E_[:, 1], w[E_[:, 0]])
    w = .5 * w + .5 * acc / np.maximum(deg, 1)
w[w < .01] = 0; w /= w.sum(1, keepdims=True)
# how much of her is outside the garment? (posed body, torso and upper arms)
from mathutils.bvhtree import BVHTree
tree = BVHTree.FromPolygons([Vector(q) for q in Q], [tuple(p.vertices) for p in me.polygons]); out_ = 0; tot = 0; deep = 0
for i in keep:
    p = Vector(posed[i])
    if not (T[:, 2].min() < p.z < 1.27) or (abs(p.x) < .2 and p.z < bz): continue
    h = tree.find_nearest(p, .08); tot += 1
    if h[0] and (p - h[0]).dot(h[1]) > .002: out_ += 1; deep = max(deep, h[3])
print("body points outside the top:", out_, "of", tot, "deepest mm", round(deep * 1000, 1))
# ---- back to the rest pose
inv = np.linalg.inv(np.einsum("vb,bij->vij", w, M)); rest = np.einsum("vij,vj->vi", inv, np.c_[Q, np.ones(len(Q))])[:, :3]
me.vertices.foreach_set("co", rest.astype(np.float32).reshape(-1)); me.update()
o.vertex_groups.clear(); sn_ = sorted(ok)
gs = {}
for i in range(len(Q)):
    for b_ in np.nonzero(w[i])[0]:
        g = gs.get(b_) or gs.setdefault(b_, o.vertex_groups.new(name=sn_[b_])); g.add([i], float(w[i, b_]), "REPLACE")
o.name = "OutfitTop"; objs["skirt"].name = "OutfitSkirt"
for ob in list(bpy.data.objects):
    if ob not in objs.values() and not (os.environ.get("FIT_DEBUG") and ob in (rig, body)): bpy.data.objects.remove(ob)
bpy.ops.file.pack_all(); bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(OUT), compress=True); print("saved", OUT)
