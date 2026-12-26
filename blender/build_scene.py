"""Builds sakura_walk.blend: follow-cam of a woman strolling down a cherry-blossom path.

    python build_scene.py [out.blend]        (needs `pip install bpy numpy`)
    blender -b -P build_scene.py -- out.blend

She walks on the spot while the park slides past by exactly one tile per loop,
so the last frame flows seamlessly into the first. LOOK=day gives a sunny version.
"""
import bpy, bmesh, math, os, random, sys
import numpy as np
from mathutils import Vector, Matrix, Quaternion
from mathutils.bvhtree import BVHTree

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "assets")
OUT = sys.argv[-1] if sys.argv[-1].endswith(".blend") else os.path.join(HERE, "sakura_walk.blend")
NIGHT = os.environ.get("LOOK", "night") == "night"

FPS, STEP_FRAMES, CYCLES = 24, 26, 6      # one gait cycle = two steps
FRAMES = STEP_FRAMES * CYCLES             # loop length
STRIDE = 0.80                             # metres per gait cycle
TILE = STRIDE * CYCLES                    # park repeats at this distance
PATH_W = 1.45                             # half width of the path
random.seed(7)
rng = np.random.default_rng(7)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.frame_start, scene.frame_end = 1, FRAMES
scene.render.fps = FPS


def link(ob, parent=None):
    scene.collection.objects.link(ob)
    if parent:
        ob.parent = parent
    return ob


def smooth(x):
    x = max(0.0, min(1.0, x))
    return x * x * (3 - 2 * x)


# ------------------------------------------------------------------ materials
def new_mat(name):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    nt.links.new(bsdf.outputs[0], out.inputs[0])
    return m, nt, bsdf, out


def tex_node(nt, img, vec=None, data=False):
    n = nt.nodes.new("ShaderNodeTexImage")
    n.image = img
    if data:
        img.colorspace_settings.name = "Non-Color"
    if vec:
        nt.links.new(vec, n.inputs[0])
    return n


def pbr(name, stem, tint=None, bump=1.0):
    m, nt, b, _ = new_mat(name)
    def im(k):
        return bpy.data.images.load(os.path.join(ASSETS, f"{stem}_{k}_1k.jpg"))
    d = tex_node(nt, im("diff"))
    col = d.outputs[0]
    if tint:
        mix = nt.nodes.new("ShaderNodeVectorMath"); mix.operation = "MULTIPLY"
        nt.links.new(col, mix.inputs[0]); mix.inputs[1].default_value = tint
        col = mix.outputs[0]
    nt.links.new(col, b.inputs["Base Color"])
    nt.links.new(tex_node(nt, im("rough"), data=True).outputs[0], b.inputs["Roughness"])
    nm = nt.nodes.new("ShaderNodeNormalMap"); nm.inputs[0].default_value = bump
    nt.links.new(tex_node(nt, im("nor_gl"), data=True).outputs[0], nm.inputs[1])
    nt.links.new(nm.outputs[0], b.inputs["Normal"])
    return m


def leaf_mat(name, colors, trans):
    """Thin translucent material with per-petal colour variation."""
    m, nt, b, out = new_mat(name)
    g = nt.nodes.new("ShaderNodeNewGeometry")
    r = nt.nodes.new("ShaderNodeValToRGB")
    els = r.color_ramp.elements
    els[0].color, els[1].color = (*colors[0], 1), (*colors[-1], 1)
    for i, c in enumerate(colors[1:-1], 1):
        els.new(i / (len(colors) - 1)).color = (*c, 1)
    nt.links.new(g.outputs["Random Per Island"], r.inputs[0])
    nt.links.new(r.outputs[0], b.inputs["Base Color"])
    b.inputs["Roughness"].default_value = .55
    t = nt.nodes.new("ShaderNodeBsdfTranslucent"); nt.links.new(r.outputs[0], t.inputs[0])
    mx = nt.nodes.new("ShaderNodeMixShader"); mx.inputs[0].default_value = trans
    nt.links.new(b.outputs[0], mx.inputs[1]); nt.links.new(t.outputs[0], mx.inputs[2])
    nt.links.new(mx.outputs[0], out.inputs[0])
    return m


def mesh_ob(name, verts, faces, mats, uvs=None, parent=None, face_mats=None, smooth_=True):
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    for m in mats: me.materials.append(m)
    if uvs:
        lay = me.uv_layers.new().data
        for l in me.loops: lay[l.index].uv = uvs[l.vertex_index]
    if smooth_: me.polygons.foreach_set("use_smooth", [True] * len(me.polygons))
    me.update()
    return link(bpy.data.objects.new(name, me), parent)


def curves(ob):
    for l in ob.animation_data.action.layers:
        for s in l.strips:
            for cb in s.channelbags: yield from cb.fcurves


def rot(axis, deg):
    return Matrix.Rotation(math.radians(deg), 3, axis)


# ------------------------------------------------------------------ character: one complete downloaded model
# Body, hair, gown, stockings and shoes come from the same artist, so nothing has to be fitted to anything.
GLB = os.environ.get("CHARACTER", os.path.join(HERE, "character.glb"))
HEIGHT, GROUND = 1.68, 0.0
before = set(bpy.data.objects)
bpy.ops.import_scene.gltf(filepath=GLB); bpy.context.view_layer.update()
new = [o for o in bpy.data.objects if o not in before]
parts = {int(o.name.split("_")[1]): o for o in new if o.type == "MESH"}
raw = {k: np.array([(o.matrix_world @ v.co)[:] for v in o.data.vertices]) for k, o in parts.items()}
allv = np.concatenate(list(raw.values())); lo, hi = allv.min(0), allv.max(0); SC = HEIGHT / (hi[2] - lo[2])
P = {}
for k, o in parts.items():
    q = (raw[k] - [(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2]]) * SC * [-1, -1, 1] + [0, .15, 0]     # face -Y, hips at y = 0
    o.parent = None; o.matrix_world = Matrix(); me = o.data
    if me.has_custom_normals:
        bpy.context.view_layer.objects.active = o; bpy.ops.mesh.customdata_custom_splitnormals_clear()
    me.vertices.foreach_set("co", q.astype(np.float32).reshape(-1))
    bm = bmesh.new(); bm.from_mesh(me); bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=2e-5)
    for f in bm.faces: f.smooth = True
    bm.to_mesh(me); bm.free(); me.update()
    P[k] = np.array([v.co[:] for v in me.vertices]); o.name = f"Lady_{k:02d}"
for o in new:
    if o.type != "MESH": bpy.data.objects.remove(o)
HAIR, DRESS = (27, 31), (8, 9, 10, 11)
HEAD = (4, 5, 6, 7, *range(15, 21), *range(28, 31), *range(32, 45))

# ---- joints, measured on the mesh
J = dict(pelvis=(0, 0, .93), spine_01=(0, 0, 1.02), spine_02=(0, 0, 1.12), spine_03=(0, 0, 1.22), neck_01=(0, .010, 1.40), head=(0, .010, 1.465))
parent = dict(pelvis=None, spine_01="pelvis", spine_02="spine_01", spine_03="spine_02", neck_01="spine_03", head="neck_01")
for S, sx in (("l", 1), ("r", -1)):
    for n, p, c in (("clavicle", "spine_03", (.02, 0, 1.36)), ("upperarm", "clavicle", (.125, .015, 1.342)), ("lowerarm", "upperarm", (.285, .018, 1.215)),
                    ("hand", "lowerarm", (.425, .013, 1.112)), ("thigh", "pelvis", (.080, 0, .88)), ("calf", "thigh", (.092, .036, .49)), ("foot", "calf", (.086, .062, .115)), ("ball", "foot", (.082, .000, .012))):
        J[f"{n}_{S}"] = (c[0] * sx, c[1], c[2]); parent[f"{n}_{S}"] = p if p in J else f"{p}_{S}"
head_ = {k: Vector(v) for k, v in J.items()}; order = list(J); I3 = Matrix.Identity(3); FWD = Vector((0, -1, 0)); X = Vector((1, 0, 0))
BI = {n: i for i, n in enumerate(order)}
ss = lambda x: (lambda t: t * t * (3 - 2 * t))(np.clip(x, 0, 1))


def chain(w, val, names, cuts):
    """Soft hand-over from bone to bone as `val` passes each (centre, half width)."""
    prev = np.ones(len(val))
    for i, n in enumerate(names):
        nxt = ss((val - cuts[i][0] + cuts[i][1]) / (2 * cuts[i][1])) if i < len(cuts) else np.zeros(len(val))
        w[:, BI[n]] += prev * (1 - nxt); prev = prev * nxt


def body_weights(q):
    n = len(q); W = np.zeros((n, len(order))); ax, z = np.abs(q[:, 0]), q[:, 2]
    T = np.zeros_like(W); chain(T, z, ["pelvis", "spine_01", "spine_02", "spine_03", "neck_01", "head"], [(1.02, .05), (1.12, .05), (1.22, .05), (1.40, .025), (1.47, .02)])
    for S, sx in (("l", 1), ("r", -1)):
        side = q[:, 0] * sx > 0
        a, b, c = (np.array(J[f"{k}_l"]) for k in ("upperarm", "lowerarm", "hand")); d = b - a; L = np.linalg.norm(d); d = d / L
        m = q * [sx, 1, 1]; t = (m - a) @ d
        arm = np.zeros_like(W); chain(arm, t, [f"upperarm_{S}", f"lowerarm_{S}", f"hand_{S}"], [(L, .030), (L + np.linalg.norm(c - b), .018)])
        wa = ss((t + .030) / .065) * ((z > 1.0) | (ax > .30) & (z > .85)) * (ax > .10)                 # shoulder
        cl = ss((ax - .05) / .07) * ss((z - 1.27) / .06) * .55               # a little clavicle
        leg = np.zeros_like(W); chain(leg, -z, [f"thigh_{S}", f"calf_{S}", f"foot_{S}", f"ball_{S}"], [(-.49, .055), (-.122, .022), (0, .01)][:2] + [(9, .01)])
        toe = ss((.012 - q[:, 1]) / .03) * (z < .10); ft = leg[:, BI[f"foot_{S}"]].copy(); leg[:, BI[f"foot_{S}"]] = ft * (1 - toe); leg[:, BI[f"ball_{S}"]] = ft * toe
        wl = ss((.93 - z) / .11) * (ax < .28)
        base = T * (1 - cl)[:, None]; base[:, BI[f"clavicle_{S}"]] += cl
        full = base * (1 - np.maximum(wa, wl))[:, None] + arm * wa[:, None] + leg * wl[:, None]
        W[side | (np.abs(q[:, 0]) < 1e-6)] = full[side | (np.abs(q[:, 0]) < 1e-6)]
    return W / W.sum(1, keepdims=True)


# ------------------------------------------------------------------ walk
def aim(rest_dir, rest_hinge, new_dir, hinge):
    def frame(d, h):
        d = d.normalized(); h = (h - d * h.dot(d)).normalized()
        return Matrix((d, h, d.cross(h))).transposed()
    return frame(new_dir, hinge) @ frame(rest_dir, rest_hinge).transposed()


def spin(v, a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return v[0] * c - v[1] * s, v[0] * s + v[1] * c


FOOT_H = J["foot_l"][2]; BALL, HEEL, STANCE = (.062, -FOOT_H), (-.030, -FOOT_H), .62   # she stands in high heels in the rest pose


def foot_path(p):
    """Ankle (forward, height) and toe-up pitch for gait phase p; the stance foot is pinned to the ground."""
    def stance(p):
        y = (.30 - p) * STRIDE
        a, piv = (9 * (1 - smooth(p / .1)), HEEL) if p < .1 else (-40 * smooth((p - .34) / .36), BALL)
        r = spin(piv, a)
        return y + piv[0] - r[0], FOOT_H + piv[1] - r[1], a
    if p < STANCE: return stance(p)
    u = (p - STANCE) / (1 - STANCE); y0, z0, a0 = stance(STANCE - 1e-6); y1, z1, a1 = stance(0); v = -STRIDE * (1 - STANCE)
    y = (2*u**3 - 3*u**2 + 1) * y0 + (u**3 - 2*u**2 + u) * v * .4 + (-2*u**3 + 3*u**2) * y1 + (u**3 - u**2) * v * .6
    return y, z0 + (z1 - z0) * smooth(u) + .03 * math.sin(math.pi * u) ** 2, a0 + (a1 - a0) * smooth(u * 1.05)


max_reach = 0
def body_pose(f):
    global max_reach
    ph = (f / STEP_FRAMES) % 1.0; w = 2 * math.pi * ph; loop = f / FRAMES * 2 * math.pi; R = {}
    pelvis = rot("Z", -7 * math.cos(w)) @ rot("Y", 4.2 * math.sin(w + .35))
    hips = head_["pelvis"] + Vector((.020 * math.sin(w + .2), 0, -.022 - .010 * math.cos(2 * w - .5)))
    R["pelvis"] = pelvis
    R["spine_01"] = rot("Z", -2 * math.cos(w)) @ rot("Y", 1.4 * math.sin(w + .35))
    R["spine_02"] = rot("Z", 2 * math.cos(w)) @ rot("Y", -.9 * math.sin(w))
    R["spine_03"] = rot("Z", 5 * math.cos(w)) @ rot("Y", -1.8 * math.sin(w))
    R["neck_01"] = rot("Z", 2 * math.cos(w))
    R["head"] = rot("Z", 2 * math.sin(loop)) @ rot("Y", 2.5 * math.sin(loop + 1)) @ rot("X", 1.2 * math.sin(2 * w))
    for S, sx, pp in (("l", 1, ph), ("r", -1, (ph + .5) % 1)):
        up, lo_, ft, ball = f"thigh_{S}", f"calf_{S}", f"foot_{S}", f"ball_{S}"
        y, z, a = foot_path(pp); hip = hips + pelvis @ (head_[up] - head_["pelvis"])
        ank = Vector((sx * .046, 0, z + GROUND)) + FWD * (y - .012) + Vector((0, head_[up].y, 0))
        d1, d2 = head_[lo_] - head_[up], head_[ft] - head_[lo_]; l1, l2 = d1.length, d2.length
        v = ank - hip; max_reach = max(max_reach, v.length / (l1 + l2)); d = min(v.length, (l1 + l2) * .9985); v.normalize()
        hinge = (X - v * X.dot(v)).normalized(); fw = v.cross(hinge)
        if fw.dot(FWD) < 0: fw = -fw
        c = (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d); knee = hip + v * (l1 * c) + fw * (l1 * math.sqrt(max(0, 1 - c * c)))
        R[up] = aim(d1, X, knee - hip, hinge); R[lo_] = aim(d2, X, hip + v * d - knee, hinge)
        R[ft] = rot("Z", sx * 4) @ rot("X", -a); R[ball] = rot("Z", sx * 4) @ rot("X", -a * (.15 if a < 0 else 1))
    chest = R["spine_03"]
    for S, sx, pp in (("l", 1, ph), ("r", -1, (ph + .5) % 1)):
        sw = -math.cos(2 * math.pi * pp - .15); n = lambda k: f"{k}_{S}"; hd = -math.cos(2 * math.pi * pp - .75)
        R[n("clavicle")] = chest @ rot("Y", sx * 3)
        def dirv(out, fwd): return (Vector((sx * math.sin(math.radians(out)), 0, -math.cos(math.radians(out)))) + FWD * math.tan(math.radians(fwd))).normalized()
        u_dir, l_dir, h_dir = dirv(32, 13 * sw - 3), dirv(25, 17 * sw + 12), dirv(33, 15 * hd + 12)       # clear of the wide skirt
        U0, L0 = head_[n("lowerarm")] - head_[n("upperarm")], head_[n("hand")] - head_[n("lowerarm")]
        for k, d0, d1_ in (("upperarm", U0, u_dir), ("lowerarm", L0, l_dir), ("hand", L0, h_dir)):
            R[n(k)] = aim(d0, d0.cross(FWD), d1_, d1_.cross(FWD + Vector((-sx * .25, 0, 0))))
    return R, hips


def fk(f):
    R, hips = body_pose(f); G = {}
    for n in order:
        p = parent[n]; pos = hips if p is None else G[p][1] + G[p][0] @ (head_[n] - head_[p]); G[n] = (R[n], pos)
    return G


POSE = [fk(f) for f in range(FRAMES)]; print("max leg reach", round(max_reach, 4))
BM = np.zeros((FRAMES, len(order), 3, 4))                       # 3x4 skinning matrices for every frame
for f, G in enumerate(POSE):
    for n, (R, pos) in G.items():
        r = np.array(R); BM[f, BI[n], :, :3] = r; BM[f, BI[n], :, 3] = np.array(pos) - r @ np.array(J[n])
def lbs(q, W, f):
    M = np.tensordot(W, BM[f % FRAMES], (1, 0)); return np.einsum("nij,nj->ni", M[:, :, :3], q) + M[:, :, 3]


# ------------------------------------------------------------------ gown physics: a polar sheet follows the skirt, the real layers ride on it
NA, NV = 72, 22; ZW = 1.125; TAU = 2 * math.pi
D8 = P[8]; sk8 = D8[D8[:, 2] < ZW]; ga, gr = np.arctan2(sk8[:, 0], sk8[:, 1]), np.hypot(sk8[:, 0], sk8[:, 1])
adist = lambda a, b: np.abs((a - b + math.pi) % TAU - math.pi)
ang = np.arange(NA) / NA * TAU; zh = np.zeros(NA)
for i, a in enumerate(ang): zh[i] = np.sort(sk8[adist(ga, a) < .11][:, 2])[:3].mean()
for _ in range(2): zh = (np.roll(zh, 1) + 2 * zh + np.roll(zh, -1)) / 4
rest = np.zeros((NV, NA, 3)); vv = np.arange(NV) / (NV - 1)
rr = np.full((NV, NA), np.nan)
for j in range(NV):
    for i, a in enumerate(ang):
        z = ZW + (zh[i] - ZW) * vv[j]; w = np.exp(-(adist(ga, a) / .10) ** 2 - ((sk8[:, 2] - z) / .022) ** 2)
        if w.sum() > .05: rr[j, i] = (w * gr).sum() / w.sum()
for i in range(NA):
    ok = ~np.isnan(rr[:, i]); rr[:, i] = np.interp(vv, vv[ok], rr[ok, i])
for _ in range(3): rr = (np.roll(rr, 1, 1) + 2 * rr + np.roll(rr, -1, 1)) / 4; rr[1:-1] = (rr[:-2] + 2 * rr[1:-1] + rr[2:]) / 4
rest[..., 0], rest[..., 1], rest[..., 2] = np.sin(ang) * rr, np.cos(ang) * rr, ZW + (zh - ZW) * vv[:, None]
print("skirt radius front/side/back", rr[-1, NA // 2].round(2), rr[-1, NA // 4].round(2), rr[-1, 0].round(2), "hem height front/back", zh[NA // 2].round(2), zh[0].round(2))


def frames_(G):
    du = np.roll(G, -1, 1) - np.roll(G, 1, 1); dv = np.gradient(G, axis=0); n = np.cross(du, dv)
    n /= np.linalg.norm(n, axis=2, keepdims=True); dv = dv / np.linalg.norm(dv, axis=2, keepdims=True); return np.stack([np.cross(n, dv), dv, n], 2)
def grid_at(A, ai, vi):
    a0, v0 = ai.astype(int) % NA, np.minimum(vi.astype(int), NV - 2); fa, fv = (ai % 1), vi - v0; a1 = (a0 + 1) % NA
    sh = (-1,) + (1,) * (A.ndim - 2); fa, fv = fa.reshape(sh), fv.reshape(sh)
    return (A[v0, a0] * (1 - fa) + A[v0, a1] * fa) * (1 - fv) + (A[v0 + 1, a0] * (1 - fa) + A[v0 + 1, a1] * fa) * fv


rq = rest.reshape(-1, 3); top_w = body_weights(rq * [.35, .35, 1]); hold = 1 - ss(vv / .22)          # waistband belongs to the torso
pel = np.zeros_like(top_w); pel[:, BI["pelvis"]] = 1; h_ = np.repeat(hold, NA)[:, None]; rw = top_w * h_ + pel * (1 - h_)
LEGS = [("thigh_l", "calf_l", .080, .056), ("calf_l", "foot_l", .056, .040), ("thigh_r", "calf_r", .080, .056), ("calf_r", "foot_r", .056, .040)]
def collide(x, f, sub):
    """Push cloth out of the legs (tapered capsules)."""
    G0, G1 = POSE[f % FRAMES], POSE[(f + 1) % FRAMES]
    for a, b, ra, rb in LEGS:
        A = np.array(G0[a][1].lerp(G1[a][1], sub)); B = np.array(G0[b][1].lerp(G1[b][1], sub)); d = B - A
        t = np.clip(((x - A) @ d) / (d @ d), 0, 1); c = A + t[..., None] * d; r = ra + (rb - ra) * t + .012
        e = x - c; l = np.linalg.norm(e, axis=-1); m = l < r
        x[m] = c[m] + e[m] / np.maximum(l[m], 1e-6)[:, None] * r[m][:, None]
    return x


SUB, LAPS = 3, 5
def wind(f, z, a):                              # slow breeze from the front plus travelling ripples; periodic over the loop
    t = TAU * f / FRAMES
    return .5 + .3 * np.sin(2 * t) + .25 * np.sin(5 * t + a * 2 - z * 7) + .2 * np.sin(9 * t - a * 3 - z * 11)
LV = np.linalg.norm(np.diff(rest, axis=0), axis=2); LA = np.linalg.norm(np.roll(rest, -1, 1) - rest, axis=2); LD = np.linalg.norm(rest[2:] - rest[:-2], axis=2)
stiff = (.30 * (1 - vv) ** 1.5 + .0065)[:, None, None]
x = lbs(rq, rw, 0).reshape(rest.shape); xp = x.copy(); skirt_sim = []
for f in range(-(LAPS - 1) * FRAMES, FRAMES):
    T0, T1 = lbs(rq, rw, f).reshape(rest.shape), lbs(rq, rw, f + 1).reshape(rest.shape)
    if f >= 0: skirt_sim.append(x.copy())
    for s in range(SUB):
        u = (s + 1) / SUB; tg = T0 * (1 - u) + T1 * u; vel = (x - xp) * .972; xp = x.copy()
        g = wind(f + u, rest[..., 2], ang) * vv[:, None] ** 1.5
        x = x + vel + (tg - x) * stiff; x[..., 1] += g * .00016; x[..., 0] += .00010 * g * math.sin(TAU * 2 * (f + u) / FRAMES); x[..., 2] -= .00010 * vv[:, None]
        for _ in range(5):
            for o_ in (0, 1):                    # vertical threads
                a, b = x[o_:-1:2], x[o_ + 1::2]; d = b - a; l = np.linalg.norm(d, axis=2); c = d * ((l - LV[o_::2]) / l / 2)[..., None] * .9
                x[o_:-1:2] += c; x[o_ + 1::2] -= c
            d = np.roll(x, -1, 1) - x; l = np.linalg.norm(d, axis=2); c = d * ((l - LA) / l / 2)[..., None] * .45; x += c - np.roll(c, 1, 1)
            d = x[2:] - x[:-2]; l = np.linalg.norm(d, axis=2); c = d * ((l - LD) / l / 2)[..., None] * .22; x[:-2] += c; x[2:] -= c
            x[:2] = tg[:2]
        x = collide(x, f, u); x[:2] = tg[:2]
print("gown loop gap mm", round(float(np.abs(x - skirt_sim[0]).max()) * 1000, 2), "hem travel mm", (np.ptp(np.array([np.einsum('ij,vj->vi', np.array(POSE[f]['pelvis'][0]).T, s[-1] - np.array(POSE[f]['pelvis'][1])) for f, s in enumerate(skirt_sim)]), axis=0).mean(0) * 1000).round(0))

# ------------------------------------------------------------------ hair physics: a block of hanging chains carries the sculpted locks
HXn, HYn, HZn = 9, 6, 13
hx, hy, hz = np.linspace(-.40, .40, HXn), np.linspace(-.12, .68, HYn), np.linspace(1.62, .58, HZn)
hrest = np.stack(np.meshgrid(hz, hx, hy, indexing="ij"), -1)[..., [1, 2, 0]]; hq = hrest.reshape(-1, 3)
def one(n, q): W = np.zeros((len(q), len(order))); W[:, BI[n]] = 1; return W
hu = np.clip((1.50 - hz) / (1.50 - .58), 0, 1); chestw = np.repeat(.80 * ss(hu * 1.8), HXn * HYn)[:, None]
hw = one("head", hq) * (1 - chestw) + one("spine_03", hq) * chestw
hst = (.45 * (1 - hu) ** 2 + .010)[:, None, None, None]; HL = hz[0] - hz[1]
x = lbs(hq, hw, 0).reshape(hrest.shape); xp = x.copy(); hair_sim = []
hu3 = hu[:, None, None]
for f in range(-(LAPS - 1) * FRAMES, FRAMES):
    T0, T1 = lbs(hq, hw, f).reshape(hrest.shape), lbs(hq, hw, f + 1).reshape(hrest.shape)
    if f >= 0: hair_sim.append(x.copy())
    for s in range(SUB):
        u = (s + 1) / SUB; tg = T0 * (1 - u) + T1 * u; vel = (x - xp) * .955; xp = x.copy()
        g = wind(f + u, hrest[..., 2], hrest[..., 0] * 5 + hrest[..., 1] * 3) * hu3 ** 1.3
        x = x + vel + (tg - x) * hst; x[..., 1] += .00030 * (g - .5 * hu3 ** 1.3); x[..., 0] += .00022 * hu3 * np.sin(TAU * 3 * (f + u) / FRAMES + hrest[..., 1] * 4 - hrest[..., 2] * 5)
        lim = .10 * hu3[..., None] + .002; e = x - tg; l = np.linalg.norm(e, axis=-1, keepdims=True); x = tg + e * np.minimum(1, lim / np.maximum(l, 1e-9))
        x[..., 1] = np.maximum(x[..., 1], tg[..., 1] - .012)      # the back holds it
        for k in range(1, HZn):                  # locks keep their length
            d = x[k] - x[k - 1]; x[k] = x[k - 1] + d / np.linalg.norm(d, axis=-1, keepdims=True) * HL
        x[0] = tg[0]
print("hair loop gap mm", round(float(np.abs(x - hair_sim[0]).max()) * 1000, 2), "tip travel mm", (np.ptp(np.array(hair_sim)[:, -3], axis=0).reshape(-1, 3).mean(0) * 1000).round(0))
def lattice(q):
    out = []
    ix = np.clip((q[:, 0] - hx[0]) / (hx[1] - hx[0]), 0, HXn - 1.001); iy = np.clip((q[:, 1] - hy[0]) / (hy[1] - hy[0]), 0, HYn - 1.001); iz = np.clip((hz[0] - q[:, 2]) / HL, 0, HZn - 1.001)
    for c in range(8):
        a, b, d = c & 1, c >> 1 & 1, c >> 2; i, j, k = ix.astype(int), iy.astype(int), iz.astype(int)
        out.append((k + d, i + a, j + b, (np.where(a, ix - i, 1 - ix + i) * np.where(b, iy - j, 1 - iy + j) * np.where(d, iz - k, 1 - iz + k))[:, None]))
    return out


# ------------------------------------------------------------------ put every vertex in its place for every frame, store as shape keys
def bake(o, frames):
    o.shape_key_add(name="Basis")
    for i, a in enumerate(frames): o.shape_key_add(name=f"f{i + 1}", from_mix=False).data.foreach_set("co", a.astype(np.float32).reshape(-1))
    sk = o.data.shape_keys; sk.use_relative = False
    for kb in sk.key_blocks: kb.interpolation = "KEY_LINEAR"
    for i in (0, len(frames) - 1): sk.eval_time = sk.key_blocks[i + 1].frame; sk.keyframe_insert("eval_time", frame=i + 1)
    for c in curves(sk):
        for k in c.keyframe_points: k.interpolation = "LINEAR"


F0 = frames_(rest); FR = [frames_(g) for g in skirt_sim]
RID = np.array([0, -.0, 0])
for k, o in parts.items():
    q = P[k]; fr = []
    if k in HAIR:
        lt = lattice(q); wh = one("head", q); near = ss((1.56 - q[:, 2]) / .16)[:, None]; off = q - sum(hrest[a, b, c] * w for a, b, c, w in lt)
        for f in range(FRAMES + 1):
            H = hair_sim[f % FRAMES]; rh = lbs(q, wh, f); R = np.array(POSE[f % FRAMES]["head"][0])
            fr.append(rh * (1 - near) + (sum(H[a, b, c] * w for a, b, c, w in lt) + off @ R.T) * near)
    elif k in DRESS:
        W = body_weights(q); a = np.arctan2(q[:, 0], q[:, 1]) % TAU; ai = a / TAU * NA
        i0 = ai.astype(int) % NA; zz = zh[i0] * (1 - ai % 1) + zh[(i0 + 1) % NA] * (ai % 1); vi = np.clip((ZW - q[:, 2]) / (ZW - zz), 0, 1) * (NV - 1.0001)
        onsk = ss((ZW + .012 - q[:, 2]) / .03)
        if k == 11: onsk = np.where((q[:, 2] > 1.08) & (np.abs(q[:, 0]) < .15), onsk, 0)        # roses at the waist; bows on shoes and arm stay put
        if k == 9: onsk = np.ones(len(q)) * onsk
        d0 = q - grid_at(rest, ai, vi); loc = np.einsum("nij,nj->ni", grid_at(F0, ai, vi), d0); onsk = onsk[:, None]
        for f in range(FRAMES + 1):
            g = f % FRAMES; b_ = lbs(q, W, f); s = grid_at(skirt_sim[g], ai, vi) + np.einsum("nij,ni->nj", grid_at(FR[g], ai, vi), loc); fr.append(b_ * (1 - onsk) + s * onsk)
    else:
        W = one("head", q) if k in HEAD else body_weights(q)
        if k == 13: W = one("neck_01", q)
        fr = [lbs(q, W, f) for f in range(FRAMES + 1)]
    bake(o, fr)
    if k in (*HAIR, 8, 10, 2, 21, 25, 23, 22, 14, 24, 26): m = o.modifiers.new("Subdiv", "SUBSURF"); m.levels = 0; m.render_levels = 1

# ------------------------------------------------------------------ materials: keep the painted textures, give each fabric its own finish
def finish(k, rough, spec=.5, **kw):
    for m in parts[k].data.materials:
        nt = m.node_tree; b = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
        for l in list(b.inputs["Roughness"].links) + list(b.inputs["Metallic"].links): nt.links.remove(l)
        b.inputs["Roughness"].default_value = rough; b.inputs["Specular IOR Level"].default_value = spec
        for n, v in kw.items(): b.inputs[n.replace("_", " ")].default_value = v
        yield nt, b
def fine_bump(nt, b, scale, strength, dist=.0006):
    uv = nt.nodes.new("ShaderNodeTexCoord"); mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = scale
    nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 1; nz.inputs["Detail"].default_value = 3; bp = nt.nodes.new("ShaderNodeBump")
    bp.inputs["Strength"].default_value = strength; bp.inputs["Distance"].default_value = dist
    nt.links.new(uv.outputs["UV"], mp.inputs[0]); nt.links.new(mp.outputs[0], nz.inputs["Vector"]); nt.links.new(nz.outputs[0], bp.inputs["Height"]); nt.links.new(bp.outputs[0], b.inputs["Normal"])
for k in (*HAIR, 28, 29, 30):
    for nt, b in finish(k, .34, .55, Anisotropic=.6, Sheen_Weight=.08): 
        fine_bump(nt, b, (260, 3, 1), .75, .0016)
        lk = b.inputs["Base Color"].links                 # thousands of slightly lighter and darker strands
        if lk:
            src = lk[0].from_socket; tc = nt.nodes.new("ShaderNodeTexCoord"); mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = (170, 1.6, 1)
            nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 1; nz.inputs["Detail"].default_value = 4; nz.inputs["Roughness"].default_value = .65
            mr = nt.nodes.new("ShaderNodeMapRange"); hs = nt.nodes.new("ShaderNodeHueSaturation")
            for i_, v_ in enumerate((.32, .68, .50, 1.16), 1): mr.inputs[i_].default_value = v_
            nt.links.new(tc.outputs["UV"], mp.inputs[0]); nt.links.new(mp.outputs[0], nz.inputs["Vector"]); nt.links.new(nz.outputs[0], mr.inputs[0])
            nt.links.new(mr.outputs[0], hs.inputs["Value"]); hs.inputs["Saturation"].default_value = 1.12; nt.links.new(src, hs.inputs["Color"]); nt.links.new(hs.outputs[0], b.inputs["Base Color"])
for k in (8, 10):
    for nt, b in finish(k, .42, .5, Sheen_Weight=.25, Sheen_Roughness=.4): fine_bump(nt, b, (500, 900, 1), .22)
for k in (9, 11, 12, 13, 15): list(finish(k, .30, .7, Coat_Weight=.25))
for k in (39, 40, 41): list(finish(k, .25, .8, Metallic=.55))
for k in (2,): list(finish(k, .46, .4, Subsurface_Weight=.12, Subsurface_Scale=.01))
for k in (21, 22): list(finish(k, .50, .4, Sheen_Weight=.35))
for k in (25, 3, 14): list(finish(k, .38, .5, Sheen_Weight=.3))
for k in (24, 26): list(finish(k, .16, .6, Coat_Weight=.6, Coat_Roughness=.05))


# ------------------------------------------------------------------ park
world_root = link(bpy.data.objects.new("Park", None))
world_root.location.z = GROUND
for fr, y in ((1, 0), (FRAMES + 1, TILE)):
    world_root.location.y = y
    world_root.keyframe_insert("location", index=1, frame=fr)
NT = range(-8, 1)                            # tiles in front of / beside her

path_m = pbr("Path", "square_concrete_pavers", (.42, .45, .58) if NIGHT else (1.55, 1.42, 1.45))
def wet(m):
    """Rain-wet stone: a flat, mirror-like water film whose puddles tile along the walk."""
    nt = m.node_tree
    b = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    tc = nt.nodes.new("ShaderNodeTexCoord"); sp = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Object"], sp.inputs[0])
    cb = nt.nodes.new("ShaderNodeCombineXYZ"); nt.links.new(sp.outputs[0], cb.inputs[0])
    ang = nt.nodes.new("ShaderNodeMath"); ang.operation = "MULTIPLY"; ang.inputs[1].default_value = 2 * math.pi / TILE
    nt.links.new(sp.outputs[1], ang.inputs[0])
    for i, op in ((1, "COSINE"), (2, "SINE")):       # wrap y round a cylinder so the noise is periodic
        tr = nt.nodes.new("ShaderNodeMath"); tr.operation = op; nt.links.new(ang.outputs[0], tr.inputs[0])
        sc = nt.nodes.new("ShaderNodeMath"); sc.operation = "MULTIPLY"; sc.inputs[1].default_value = TILE / 2 / math.pi
        nt.links.new(tr.outputs[0], sc.inputs[0]); nt.links.new(sc.outputs[0], cb.inputs[i])
    nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 1.6
    nt.links.new(cb.outputs[0], nz.inputs["Vector"])
    mr = nt.nodes.new("ShaderNodeMapRange")
    for i, v in enumerate((.32, .52, .45, 1), 1): mr.inputs[i].default_value = v
    nt.links.new(nz.outputs[0], mr.inputs[0]); nt.links.new(mr.outputs[0], b.inputs["Coat Weight"])
    b.inputs["Coat Roughness"].default_value = .07; b.inputs["Coat IOR"].default_value = 2.3
if NIGHT: wet(path_m)
grass_m = pbr("Ground", "leafy_grass", (.45, .8, .5) if NIGHT else (.75, 1.05, .5))
bark_m = pbr("SakuraBark", "sakura_bark", bump=1.2)
curb_m, nt, b, _ = new_mat("Curb"); b.inputs[0].default_value = (.62, .58, .56, 1); b.inputs["Roughness"].default_value = .8
blade_m = leaf_mat("GrassBlades", [(.10, .24, .03), (.17, .36, .05), (.27, .45, .08)], .4)
petal_m = leaf_mat("Petals", [(.95, .50, .62), (.97, .68, .76), (1.0, .84, .88), (.98, .60, .70)], .45)
daisy_m, nt, b, _ = new_mat("Daisy"); b.inputs[0].default_value = (.95, .93, .9, 1)


def tiled(name, make):
    first = make()
    first.parent = world_root
    for i in NT:
        o = first if i == NT[0] else link(first.copy(), world_root)
        o.name = f"{name}_{i}"
        o.location.y = i * TILE
    return first


def strip(name, x0, x1, z, mat, rep):
    """Flat ground strip; the texture repeats a whole number of times per tile."""
    s = rep / TILE
    v = [(x0, 0, z), (x1, 0, z), (x1, TILE, z), (x0, TILE, z)]
    return lambda: mesh_ob(name, v, [(0, 1, 2, 3)], [mat], [(a * s, c * s) for a, c, _ in v])


tiled("Path", strip("Path", -PATH_W, PATH_W, 0, path_m, 2))
tiled("LawnL", strip("LawnL", -40, -PATH_W, .01, grass_m, 3))
tiled("LawnR", strip("LawnR", PATH_W, 40, .01, grass_m, 3))
def curb():
    v, fc = [], []
    for sx in (-1, 1):
        a, c = sx * PATH_W, sx * (PATH_W + .10)
        for k in range(6):
            y0, y1, i = k * TILE / 6 + .006, (k + 1) * TILE / 6 - .006, len(v)
            v += [(x, y, z) for x in (a, c) for y in (y0, y1) for z in (-.02, .07)]
            fc += [tuple(i + j for j in q) for q in ((0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(1,5,7,3))]
    return mesh_ob("Curb", v, fc, [curb_m], smooth_=False)
tiled("Curb", curb)


def blades():
    v, fc = [], []
    for _ in range(26000):
        sx = random.choice((-1, 1))
        d = random.random() ** 1.7 * 7
        x, y = sx * (PATH_W + .11 + d), random.uniform(0, TILE)
        h = random.uniform(.05, .13) * (1 + d * .05); w = random.uniform(.0025, .005) * (1 + d * .3)
        a = random.uniform(0, 6.28); lean = random.uniform(.01, .06); la = random.uniform(0, 6.28)
        dx, dy, lx, ly = w * math.cos(a), w * math.sin(a), lean * math.cos(la), lean * math.sin(la)
        i = len(v)
        v += [(x - dx, y - dy, 0), (x + dx, y + dy, 0), (x + dx * .7 + lx * .35, y + dy * .7 + ly * .35, h * .6),
              (x - dx * .7 + lx * .35, y - dy * .7 + ly * .35, h * .6), (x + lx, y + ly, h)]
        fc += [(i, i + 1, i + 2, i + 3), (i + 3, i + 2, i + 4)]
    return mesh_ob("Grass", v, fc, [blade_m])
tiled("Grass", blades)


def petal(v, fc, c, m, s):
    """One slightly cupped, notched petal; 3 faces, one mesh island."""
    i = len(v)
    for x, y, z in ((0, 0, 0), (-.42, .55, .12), (-.2, 1, .2), (0, .86, .13), (.2, 1, .2), (.42, .55, .12)):
        v.append(tuple(c + m @ Vector((x * s, y * s, z * s))))
    fc += [(i, i + 5, i + 4, i + 3), (i, i + 3, i + 2, i + 1)]


def rand_rot():
    return Quaternion((random.gauss(0, 1), random.gauss(0, 1), random.gauss(0, 1), random.gauss(0, 1))).normalized().to_matrix()


def ground_petals():
    v, fc = [], []
    for _ in range(1500):
        side = random.random() < .6
        x = random.choice((-1, 1)) * (PATH_W - abs(random.gauss(0, .45))) if side else random.uniform(-4, 4)
        z = .008 if abs(x) < PATH_W else .05
        m = rot("Z", random.uniform(0, 360)) @ rot("X", random.uniform(-14, 14)) @ rot("Y", random.uniform(-14, 14))
        petal(v, fc, Vector((x, random.uniform(0, TILE), z)), m, random.uniform(.016, .026))
    return mesh_ob("FallenPetals", v, fc, [petal_m])
tiled("FallenPetals", ground_petals)


def tree(name, seed, lean):
    """Recursive cherry tree arching over the path; blossoms are real five-petal flowers."""
    random.seed(seed)
    v, fc, uv, spots = [], [], [], []

    def limb(p, d, r, length, level):
        segs = 6 if level < 2 else 4
        sides = (12, 8, 6, 4)[min(level, 3)]
        base = len(v)
        pts = []
        for s in range(segs + 1):
            u = s / segs
            q = d.to_track_quat("Z", "X").to_matrix()
            rr = r * (1 - .45 * u) * (1 + (.55 * (1 - u) ** 6 if level == 0 else 0))
            for k in range(sides):
                a = 2 * math.pi * k / sides
                v.append(tuple(p + q @ Vector((math.cos(a) * rr, math.sin(a) * rr, 0))))
                uv.append((k / sides * 2, (p.z + s * .05) * 1.0))
            if s:
                for k in range(sides):
                    a, b_ = base + (s - 1) * sides, base + s * sides
                    fc.append((a + k, a + (k + 1) % sides, b_ + (k + 1) % sides, b_ + k))
            pts.append((p.copy(), d.copy(), rr))
            j = .10 if level == 0 else .2
            d = (d + Vector((random.uniform(-j, j), random.uniform(-j, j), random.uniform(-j, j) + (-.05 if level > 1 else .03)))).normalized()
            p = p + d * (length / segs)
        if level >= 2:
            spots.extend(a for a, _, _ in pts[1:])
        if level == 3:
            return
        for c in range((4, 4, 4)[level]):
            at = pts[-1 - (c % (2 if level == 0 else 4))]
            side = Vector((random.uniform(-1, 1) + (lean * .9 if level == 0 and c < 2 else 0), random.uniform(-1, 1), random.uniform(.05, .7)))
            nd = (at[1] * .55 + side.normalized()).normalized()
            limb(at[0], nd, at[2] * .72, length * random.uniform(.62, .85), level + 1)

    limb(Vector((0, 0, -.05)), Vector((lean * .12, 0, 1)), .15, 1.9, 0)
    trunk = mesh_ob(name, v, fc, [bark_m], uv, world_root)
    bv, bf = [], []
    for s in spots:
        for _ in range(26):
            c = s + Vector((random.gauss(0, .12), random.gauss(0, .12), random.gauss(0, .10)))
            if c.z < 1.95: continue
            m = rand_rot(); size = random.uniform(.021, .034)
            for k in range(5):
                petal(bv, bf, c, m @ rot("Z", 72 * k) @ rot("X", 18), size)
    print(name, "flower faces", len(bf))
    return trunk, mesh_ob(name + "_Blossom", bv, bf, [petal_m], None, world_root)


for nm, seed, x, y, lean in (("TreeL", 3, -2.75, 1.1, 1), ("TreeR", 11, 2.85, 3.9, -1)):
    pair = tree(nm, seed, lean)
    for i in NT:
        for src in pair:
            o = src if i == NT[0] else link(src.copy(), world_root)
            o.location = (x, y + i * TILE, 0)
    for i in list(NT):                       # second, looser row fills the horizon
        for src in pair:
            o = link(src.copy(), world_root)
            o.location = (x * 2.7, y + 2.2 + i * TILE, 0)
            o.rotation_euler.z = 2.1; o.scale = (1.15,) * 3

if NIGHT:                                    # paper lanterns on posts, glowing pink light into the trees
    lamp_m, nt, b, _ = new_mat("Lantern"); b.inputs["Emission Color"].default_value = (1, .58, .30, 1); b.inputs["Emission Strength"].default_value = 9
    post_m, nt, b, _ = new_mat("Post"); b.inputs[0].default_value = (.03, .02, .02, 1); b.inputs["Roughness"].default_value = .35
    def lathe(name, prof, mat):
        n = 20; v, fc = [], []
        for rr, z in prof:
            v += [(rr * math.cos(2 * math.pi * k / n), rr * math.sin(2 * math.pi * k / n), z) for k in range(n)]
        for a in range(len(prof) - 1):
            fc += [(a * n + k, a * n + (k + 1) % n, (a + 1) * n + (k + 1) % n, (a + 1) * n + k) for k in range(n)]
        return mesh_ob(name, v, fc, [mat], None, world_root)
    parts = [lathe("Lantern", [(.04, 1.26), (.10, 1.29), (.13, 1.38), (.13, 1.46), (.10, 1.55), (.04, 1.58)], lamp_m),
             lathe("LanternPost", [(.05, 0), (.022, .06), (.022, 1.24), (.06, 1.25), (.05, 1.27)], post_m),
             lathe("LanternCap", [(.055, 1.57), (.05, 1.60), (.001, 1.62)], post_m)]
    up = bpy.data.lights.new("BlossomGlow", "POINT"); up.energy, up.color, up.shadow_soft_size = 110, (1, .50, .62), .35
    lan = bpy.data.lights.new("LanternGlow", "POINT"); lan.energy, lan.color, lan.shadow_soft_size = 10, (1, .62, .36), .14
    for j, (x, y) in enumerate(((-2.35, .2), (2.35, 2.0), (-2.35, 3.05), (2.35, 4.85))):
        for i in NT:
            for src in parts:
                o = src if (i, j) == (NT[0], 0) else link(src.copy(), world_root)
                o.location = (x, y + i * TILE, 0)
            if i > -4: link(bpy.data.objects.new("LanternGlow", lan), world_root).location = (x * .93, y + i * TILE, 1.42)
    for i in range(-5, 1):
        for x, y in ((-2.3, 1.9), (2.4, 4.7)):
            link(bpy.data.objects.new("BlossomGlow", up), world_root).location = (x, y + i * TILE, 1.5)

# drifting petals: each falls from above the frame to below the ground a whole number of times per loop
random.seed(21)
pv, pf = [], []
petal(pv, pf, Vector((0, -.012, 0)), I3, .026)
pm = mesh_ob("Petal", pv, pf, [petal_m])
fall_root = link(bpy.data.objects.new("DriftingPetals", None)); fall_root.location.z = GROUND
for i in range(420):
    o = pm if i == 0 else link(pm.copy())
    o.parent = fall_root
    k = random.choice((1, 1, 2))
    x0, y0, off = random.uniform(-2.4, 2.4), random.uniform(-7, 2.5), random.uniform(0, 1)
    amp, n1, ph0 = random.uniform(.05, .22), random.choice((2, 3, 4)), random.uniform(0, 6.28)
    spin = [random.choice((-2, -1, 1, 2)) for _ in range(3)]; r0 = [random.uniform(0, 6.28) for _ in range(3)]
    before = None
    for f in range(0, FRAMES + 1, 3):
        t = f / FRAMES
        c = (t * k + off) % 1.0
        wrap = before is not None and c < before
        if wrap:                             # jump happens out of sight, held with a constant key
            for fc_ in o.animation_data.action.layers[0].strips[0].channelbags[0].fcurves:
                if fc_.data_path == "location": fc_.keyframe_points[-1].interpolation = "CONSTANT"
        before = c
        a = 2 * math.pi * t
        o.location = (x0 + amp * math.sin(n1 * a + ph0) + .7 * (c - .5), y0 + TILE / k * .55 * c, 3.7 - 4.0 * c)
        o.rotation_euler = [r0[j] + spin[j] * a for j in range(3)]
        o.keyframe_insert("location", frame=f + 1); o.keyframe_insert("rotation_euler", frame=f + 1)

for c in curves(world_root):
    for k in c.keyframe_points: k.interpolation = "LINEAR"

w = bpy.data.worlds.new("Sky"); scene.world = w; w.use_nodes = True
nt = w.node_tree; bg = nt.nodes["Background"]
env = nt.nodes.new("ShaderNodeTexEnvironment"); env.image = bpy.data.images.load(os.path.join(ASSETS, "meadow_2_2k.hdr"))
mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Rotation"].default_value[2] = math.radians(190)
tc = nt.nodes.new("ShaderNodeTexCoord")
nt.links.new(tc.outputs["Generated"], mp.inputs[0]); nt.links.new(mp.outputs[0], env.inputs[0]); nt.links.new(env.outputs[0], bg.inputs[0])
bg.inputs[1].default_value = .035 if NIGHT else .75


def light(name, kind, energy, color, loc, target, size):
    d = bpy.data.lights.new(name, kind); d.energy, d.color = energy, color
    if kind == "SUN": d.angle = math.radians(size)
    else: d.shape = "DISK"; d.size = size
    o = link(bpy.data.objects.new(name, d)); o.location = loc
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    return o
if NIGHT:
    # two matched lights do most of the work: a soft white key and a cool rim from the opposite side
    light("Key_White", "AREA", 95, (1, .97, .95), (-2.0, 2.6, 2.6), (0, 0, 1.0), .8)
    light("Rim_Cyan", "AREA", 120, (.42, .86, 1), (2.3, -1.5, 2.3), (0, 0, 1.0), .6)
    light("Rim_Pink", "AREA", 60, (1, .72, .86), (-2.2, -1.6, 2.2), (0, 0, 1.0), .7)
    light("Hair_Top", "AREA", 34, (1, .95, .92), (0, .9, 2.9), (0, 0, 1.3), .7)
else:
    light("Sun", "SUN", 4.0, (1, .92, .80), (3.0, -3.0, 5.0), (0, 0, 1), 1.5)
    light("Key_Soft", "AREA", 55, (1, .95, .93), (-1.7, 2.6, 2.5), (0, 0, 1.1), 1.6)

cam = link(bpy.data.objects.new("FollowCam", bpy.data.cameras.new("FollowCam"))); scene.camera = cam
cam.data.lens = 85; cam.data.sensor_fit = "VERTICAL"; cam.data.sensor_height = 36
look = link(bpy.data.objects.new("CameraTarget", None))
con = cam.constraints.new("TRACK_TO"); con.target = look; con.track_axis = "TRACK_NEGATIVE_Z"; con.up_axis = "UP_Y"
for f in range(0, FRAMES + 1, 3):
    a = 2 * math.pi * f / FRAMES
    push = smooth(.5 - .5 * math.cos(a))      # full body -> hair, bow and collar -> full body
    st = 2 * math.pi * f / STEP_FRAMES
    orb, dist = math.radians(23 * math.sin(a)), 5.15 - 1.15 * push      # swings round her back, never far enough to see her face
    cam.location = (dist * math.sin(orb) + .006 * math.sin(st), .15 + dist * math.cos(orb), 1.30 + .10 * push + .005 * math.cos(2 * st))
    look.location = (0, .16, .80 + .16 * push + .003 * math.cos(2 * st + 1))
    cam.data.dof.focus_distance = (cam.location - look.location).length - .15
    for o in (cam, look): o.keyframe_insert("location", frame=f + 1)
    cam.data.dof.keyframe_insert("focus_distance", frame=f + 1)
cam.data.dof.use_dof = True; cam.data.dof.aperture_fstop = 2.8

r = scene.render
r.engine = "CYCLES"; r.resolution_x, r.resolution_y = 1080, 1920
r.use_persistent_data = True
r.image_settings.file_format = "PNG"; r.filepath = "//frames/"
cy = scene.cycles
cy.samples = 32; cy.use_adaptive_sampling = True; cy.adaptive_threshold = .06
cy.use_denoising = True; cy.denoiser = "OPENIMAGEDENOISE"
cy.max_bounces = 5; cy.diffuse_bounces = 1; cy.glossy_bounces = 2; cy.transmission_bounces = 3
cy.transparent_max_bounces = 8; cy.caustics_reflective = cy.caustics_refractive = False
r.hair_type = "STRAND" if hasattr(r, "hair_type") else None
scene.view_settings.view_transform = "Khronos PBR Neutral"

bpy.context.preferences.filepaths.save_version = 0
bpy.ops.file.pack_all()
bpy.ops.wm.save_as_mainfile(filepath=OUT, compress=True)
print("saved", OUT)
