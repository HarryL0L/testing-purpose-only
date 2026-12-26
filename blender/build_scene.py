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
STRIDE = 0.92                             # metres per gait cycle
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


# ------------------------------------------------------------------ character
OUTFIT = os.environ.get("OUTFIT")               # .blend made by fit_outfit.py; without it she wears the built-in uniform
GROUND = -.044                                # her legs are lengthened downwards, so the park sits lower
with bpy.data.libraries.load(os.path.join(ASSETS, "woman_base.blend")) as (src, dst):
    dst.objects = ["rig", "body", "mj", "shirt"]
rig, body, shoes, shirt = dst.objects
if OUTFIT:
    bpy.data.objects.remove(shirt); dst.objects = [rig, body, shoes]
    with bpy.data.libraries.load(OUTFIT) as (s2, d2): d2.objects = ["OutfitTop", "OutfitSkirt"]
    shirt, garment = d2.objects
    bm = bmesh.new(); bm.from_mesh(shirt.data); seen, small = set(), []   # drawstrings hang in front, out of view: leave them off
    for v0_ in bm.verts:
        if v0_ in seen: continue
        isl, todo = [], [v0_]; seen.add(v0_)
        while todo:
            v = todo.pop(); isl.append(v)
            for e in v.link_edges:
                w = e.other_vert(v)
                if w not in seen: seen.add(w); todo.append(w)
        if len(isl) < 1000: small += isl
    bmesh.ops.delete(bm, geom=small, context="VERTS"); bm.to_mesh(shirt.data); bm.free()
    for o in (shirt, garment): link(o)
    shirt.parent = rig; shirt.modifiers.new("Armature", "ARMATURE").object = rig
for o in dst.objects:
    link(o)
    if o.type == "MESH":
        o.data.materials.clear()
        o.data.polygons.foreach_set("use_smooth", [True] * len(o.data.polygons))
bpy.context.view_layer.update()


def bvh(ob):
    return BVHTree.FromPolygons([v.co.copy() for v in ob.data.vertices], [tuple(p.vertices) for p in ob.data.polygons])


def slim_arms(ob, amount):
    """Pull arm vertices towards the arm bones; blends out through the skin weights at shoulder and wrist."""
    names = {g.index: g.name for g in ob.vertex_groups}
    for v in ob.data.vertices:
        off, tot = Vector(), 0
        for g in v.groups:
            n = names[g.group]
            if n.startswith(("upperarm", "lowerarm")) and n in rig.data.bones:
                b_ = rig.data.bones[n]; d = (b_.tail_local - b_.head_local).normalized(); rel = v.co - b_.head_local
                off += (rel - d * rel.dot(d)) * g.weight; tot += g.weight
        if tot > 0: v.co -= off * amount
    ob.data.update()
slim_arms(body, .14)
if not OUTFIT: slim_arms(shirt, .12)
body_tree, shirt_tree = bvh(body), bvh(shirt)


def weave_bump(nt, bsdf, scale, strength, wrinkle=0.0):
    """Fine cloth grain (stretched noise, so it never causes moire) plus optional soft wrinkles."""
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = (1, 1, .35)
    nt.links.new(tc.outputs["Object"], mp.inputs[0])
    gn = nt.nodes.new("ShaderNodeTexNoise"); gn.inputs["Scale"].default_value = scale * 2.2; gn.inputs["Detail"].default_value = 2
    nt.links.new(mp.outputs[0], gn.inputs["Vector"]); prod = gn.outputs[0]
    b1 = nt.nodes.new("ShaderNodeBump"); b1.inputs["Strength"].default_value = strength; b1.inputs["Distance"].default_value = .0008
    nt.links.new(prod, b1.inputs["Height"])
    if wrinkle:
        nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 11; nz.inputs["Detail"].default_value = 3
        nz.inputs["Distortion"].default_value = 1.2
        nt.links.new(tc.outputs["Object"], nz.inputs["Vector"])
        b2 = nt.nodes.new("ShaderNodeBump"); b2.inputs["Strength"].default_value = wrinkle; b2.inputs["Distance"].default_value = .02
        nt.links.new(nz.outputs[0], b2.inputs["Height"]); nt.links.new(b2.outputs[0], b1.inputs["Normal"])
    nt.links.new(b1.outputs[0], bsdf.inputs["Normal"])


def fabric(name, col, rough=.75, sheen=.4, scale=230, strength=.6, wrinkle=0., stripe=None):
    m, nt, b, _ = new_mat(name)
    I = b.inputs
    I["Base Color"].default_value = (*col, 1); I["Roughness"].default_value = rough
    I["Sheen Weight"].default_value = sheen; I["Sheen Roughness"].default_value = .35
    if stripe:                                # white band between two UV-v values
        uv = nt.nodes.new("ShaderNodeUVMap"); sp = nt.nodes.new("ShaderNodeSeparateXYZ"); nt.links.new(uv.outputs[0], sp.inputs[0])
        c = nt.nodes.new("ShaderNodeMath"); c.operation = "COMPARE"
        c.inputs[1].default_value, c.inputs[2].default_value = stripe
        nt.links.new(sp.outputs[1], c.inputs[0])
        mx = nt.nodes.new("ShaderNodeMix"); mx.data_type = "RGBA"
        nt.links.new(c.outputs[0], mx.inputs[0]); mx.inputs[6].default_value = (*col, 1); mx.inputs[7].default_value = (.95, .93, .93, 1)
        nt.links.new(mx.outputs[2], I["Base Color"])
    weave_bump(nt, b, scale, strength, wrinkle)
    return m


PINK = (.92, .54, .61)
white_m = fabric("Blouse", (.86, .89, .95), .8, .25, 260, .45, .0)
pink_m = fabric("PinkCloth", PINK, .7, .4, 230, .6)
skirt_m = fabric("Skirt", PINK, .58, .55, 200, 1.0, .26, stripe=(.12, .012))
sock_m = fabric("Socks", (.92, .90, .90), .85, .6, 330, 1.0)
nt = sock_m.node_tree; b = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
uv = nt.nodes.new("ShaderNodeUVMap"); uv.uv_map = "rib"; sp = nt.nodes.new("ShaderNodeSeparateXYZ"); nt.links.new(uv.outputs[0], sp.inputs[0])
sn = nt.nodes.new("ShaderNodeMath"); sn.operation = "SINE"; nt.links.new(sp.outputs[0], sn.inputs[0])     # ribbed knit
rb = nt.nodes.new("ShaderNodeBump"); rb.inputs["Strength"].default_value = .7; rb.inputs["Distance"].default_value = .0012
nt.links.new(sn.outputs[0], rb.inputs["Height"])
old = b.inputs["Normal"].links[0].from_node; nt.links.new(rb.outputs[0], old.inputs["Normal"])
satin_m, nt, b, _ = new_mat("SatinBow")
b.inputs["Base Color"].default_value = (.23, .012, .022, 1) if OUTFIT else (.90, .34, .47, 1); b.inputs["Roughness"].default_value = .32
b.inputs["Anisotropic"].default_value = .6; b.inputs["Sheen Weight"].default_value = .3; b.inputs["Coat Weight"].default_value = .15
weave_bump(nt, b, 420, .25)
skin_m, nt, b, _ = new_mat("Skin")
t = tex_node(nt, bpy.data.images.load(os.path.join(ASSETS, "skin_diffuse.jpg")))
lift = nt.nodes.new("ShaderNodeMix"); lift.data_type = "RGBA"; lift.inputs[0].default_value = .62
nt.links.new(t.outputs[0], lift.inputs[6]); lift.inputs[7].default_value = (.90, .67, .58, 1)
nt.links.new(lift.outputs[2], b.inputs["Base Color"])
b.inputs["Roughness"].default_value = .45; b.inputs["Subsurface Weight"].default_value = .2
b.inputs["Subsurface Radius"].default_value = (1, .35, .2); b.inputs["Subsurface Scale"].default_value = .01
shoe_m, nt, b, _ = new_mat("PatentShoes")
b.inputs["Base Color"].default_value = (.012, .010, .012, 1); b.inputs["Roughness"].default_value = .22
b.inputs["Coat Weight"].default_value = 1; b.inputs["Coat Roughness"].default_value = .04

body.data.materials.append(skin_m); shoes.data.materials.append(shoe_m)
if not OUTFIT: shirt.data.materials.append(white_m); shirt.data.materials.append(pink_m)


def add_sub(o, lv=2):
    m = o.modifiers.new("Subdiv", "SUBSURF"); m.levels = 0; m.render_levels = lv
def add_solid(o, t):
    m = o.modifiers.new("Thickness", "SOLIDIFY"); m.thickness = t; m.offset = 0

if not OUTFIT:
    # sleeve cuffs become pink; the blouse gets some ease away from the body
    bm = bmesh.new(); bm.from_mesh(shirt.data)
    bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=(0, 0, .908), plane_no=(0, 0, 1), clear_inner=True)
    A_, B_ = (rig.data.bones["upperarm_l"].head_local, rig.data.bones["upperarm_l"].tail_local); ax_ = (B_ - A_).normalized()
    def along(c): return (Vector((abs(c.x), c.y, c.z)) - A_).dot(ax_)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=1, use_grid_fill=True)
    edge = max(along(v.co) for v in bm.verts if abs(v.co.x) > .2 and v.co.z > 1.05)
    for s_ in (1, -1):                            # cut a clean line for the pink cuffs
        n_ = Vector((ax_.x * s_, ax_.y, ax_.z)); c_ = Vector((A_.x * s_, A_.y, A_.z)) + n_ * (edge - .026)
        g_ = [f for f in bm.faces if f.calc_center_median().x * s_ > .16]
        bmesh.ops.bisect_plane(bm, geom=g_ + list({e for f in g_ for e in f.edges}) + list({v for f in g_ for v in f.verts}), plane_co=c_, plane_no=n_)
    for f in bm.faces:
        if abs(f.calc_center_median().x) > .16 and along(f.calc_center_median()) > edge - .026: f.material_index = 1
    bm.to_mesh(shirt.data); bm.free()
    shirt.data.update()
    nrm = [v.normal.copy() for v in shirt.data.vertices]
    def torso_r(a, z):                            # body surface distance from the waist axis
        d = Vector((math.sin(a), math.cos(a), 0)); o = Vector((0, -.045, z)); h = body_tree.ray_cast(o, d, .24)    # from inside, so arms are never hit
        return (h[0] - o).length if h[0] else .1
    BLOUSE_HEM = .908
    for v, n in zip(shirt.data.vertices, nrm):
        v.co += n * (.003 + .004 * smooth((abs(v.co.x) - .15) / .08))
        if abs(v.co.x) > .16 and v.co.z > 1.0:    # softly puffed sleeve, gathered into the cuff
            v.co += n * .007 * math.sin(math.pi * max(0, min(1, (along(v.co) - .02) / (edge - .024 - .02)))) ** .8
        if v.co.z < 1.16 and abs(v.co.x) < .15:   # classic sailor cut: falls straight from the chest to the hem
            u = (1.16 - v.co.z) / (1.16 - BLOUSE_HEM); a = math.atan2(v.co.x, v.co.y + .045)
            r_ = math.hypot(v.co.x, v.co.y + .045)
            line = (torso_r(a, 1.15) + .008) * (1 - u) + (torso_r(a, .90) + .013) * u - .004 * math.sin(math.pi * u)
            want = max(max(torso_r(a, max(z_, .85)) for z_ in (v.co.z + .02, v.co.z, v.co.z - .02)) + .006, line)
            k = smooth(u / .22); r2 = r_ * (1 - k) + want * k
            v.co.x, v.co.y = math.sin(a) * r2, -.045 + math.cos(a) * r2
    shirt_rest = np.array([v.co[:] for v in shirt.data.vertices])
if OUTFIT:                                    # let the hood lie flatter so her hair can fall over it
    hood = []
    for v in shirt.data.vertices:
        hood.append(smooth((v.co.y - .062) / .03) * smooth((v.co.z - 1.06) / .04) if abs(v.co.x) < .17 else 0)
        if v.co.y > .062 and abs(v.co.x) < .17 and v.co.z > 1.02: v.co.y = .062 + (v.co.y - .062) * .5
    shirt.data.update()
    for o_, sat, val in ((shirt, .55, 1.0), (garment, 1.05, 1.5)):       # neutral cream, slightly brighter plaid
        for m_ in o_.data.materials:
            nt = m_.node_tree; b_ = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"); s_in = b_.inputs["Base Color"]
            if s_in.is_linked:
                src = s_in.links[0].from_socket; hs = nt.nodes.new("ShaderNodeHueSaturation"); hs.inputs["Saturation"].default_value = sat; hs.inputs["Value"].default_value = val
                nt.links.new(src, hs.inputs["Color"]); nt.links.new(hs.outputs[0], s_in)
shirt_tree = bvh(shirt)
add_solid(shoes, .003); add_sub(shoes)


def shell(name, cond, off, mat):
    """Copy part of the body surface, pushed outwards, keeping its skin weights."""
    o = link(body.copy()); o.data = body.data.copy(); o.name = name
    for v, n in zip(o.data.vertices, [v.normal.copy() for v in body.data.vertices]):
        v.co += n * (off(v.co) if callable(off) else off)
    bm = bmesh.new(); bm.from_mesh(o.data)
    orig = [v.co.copy() for v in body.data.vertices]; bm.verts.ensure_lookup_table()
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not cond(orig[v.index])], context="VERTS")
    bm.to_mesh(o.data); bm.free()
    o.data.materials.clear(); o.data.materials.append(mat)
    return o

SOCK_TOP = .405
socks = shell("Socks", lambda c: c.z < SOCK_TOP and abs(c.x) < .3, lambda c: -.003 if c.z < .035 else .0022 * smooth((c.z - .035) / .02) + (.0016 if c.z > SOCK_TOP - .03 else 0), sock_m)
shorts = shell("Shorts", lambda c: .62 < c.z < .90 and abs(c.x) < .24 and c.y > -.2, .0015, shoe_m if OUTFIT else pink_m)
bm = bmesh.new(); bm.from_mesh(socks.data)
for v in bm.verts:
    if v.is_boundary and v.co.z > .3: v.co.z = SOCK_TOP      # straight top edge
rl = bm.loops.layers.uv.new("rib")
for f in bm.faces:
    s_ = 1 if f.calc_center_median().x > 0 else -1
    an_, kn_ = rig.data.bones["foot_l"].head_local, rig.data.bones["calf_l"].head_local
    aa = []
    for l in f.loops:
        t = (l.vert.co.z - an_.z) / (kn_.z - an_.z); c_ = an_.lerp(kn_, max(0, min(1, t)))
        aa.append(math.atan2(l.vert.co.x - c_.x * s_, l.vert.co.y - c_.y - .0))
    for l, a in zip(f.loops, aa):
        if a - aa[0] > math.pi: a -= 2 * math.pi
        if aa[0] - a > math.pi: a += 2 * math.pi
        l[rl].uv = (a * 44, l.vert.co.z)
bm.to_mesh(socks.data); bm.free()
add_solid(socks, .0012); add_sub(socks, 1); add_sub(body, 1)

torso_c = shell("TorsoCollider", lambda c: .82 < c.z < 1.33 or .3 > abs(c.x) > .1 and c.z > 1.0, -.014 if OUTFIT else .002, white_m)
# drop skin that is covered by the blouse, and everything the socks cover
gi = body.vertex_groups["Delete.joepal_crude_t-shirt_female"].index
bm = bmesh.new(); bm.from_mesh(body.data); dl = bm.verts.layers.deform.verify()
lo_ = rig.data.bones["lowerarm_l"]; ld_ = lo_.tail_local - lo_.head_local
def covered(v):                               # everything under the top: torso and arms up to just above the wrists
    if not OUTFIT: return v[dl].get(gi, 0) > .5
    if not .945 < v.co.z < 1.285 and not (abs(v.co.x) > .25 and v.co.z > .9): return False
    q = Vector((abs(v.co.x), v.co.y, v.co.z)); return abs(v.co.x) < .25 or (q - lo_.head_local).dot(ld_) / ld_.length_squared < .84
bmesh.ops.delete(bm, geom=[v for v in bm.verts if covered(v) or v.co.z < SOCK_TOP - .03 and abs(v.co.x) < .3], context="VERTS")
bm.to_mesh(body.data); bm.free()


def nearest_weights(co, source=None):
    """Skin weights of the closest vertex on the blouse."""
    from mathutils.kdtree import KDTree
    if not hasattr(nearest_weights, "kd"):
        kd = KDTree(len(shirt.data.vertices))
        for v in shirt.data.vertices: kd.insert(v.co, v.index)
        kd.balance(); nearest_weights.kd = kd
        nearest_weights.w = [{shirt.vertex_groups[g.group].name: g.weight for g in v.groups} for v in shirt.data.vertices]
    acc = {}
    for _, i, d in nearest_weights.kd.find_n(co, 4):
        for n, w in nearest_weights.w[i].items(): acc[n] = acc.get(n, 0) + w / (d + .004)
    acc = {n: w for n, w in acc.items() if n in rig.data.bones}
    s = sum(acc.values()); return {n: w / s for n, w in acc.items()}


def skin(o, weights):
    for i, ws in enumerate(weights):
        for n, w in ws.items():
            if w > 1e-3:
                (o.vertex_groups.get(n) or o.vertex_groups.new(name=n)).add([i], w, "REPLACE")
    m = o.modifiers.new("Armature", "ARMATURE"); m.object = rig
    o.parent = rig
    return o


def grid_faces(nu, nv, closed=False):
    return [(j * nu + i, j * nu + (i + 1) % nu, (j + 1) * nu + (i + 1) % nu, (j + 1) * nu + i)
            for j in range(nv - 1) for i in range(nu if closed else nu - 1)]


if not OUTFIT:
    # sailor collar: a square flap draped over the shoulder blades, two white stripes round its edge
    def back_y(x, z):
        h = shirt_tree.ray_cast(Vector((x, 1, z)), Vector((0, -1, 0)))
        return h[0].y if h[0] else None
    NU, NV = 41, 31
    cv, cuv = [], []
    Z0, Z1 = 1.322, 1.125
    for j in range(NV):
        for i in range(NU):
            u, v = i / (NU - 1) * 2 - 1, j / (NV - 1)
            x = u * (.106 + .010 * v)
            z = Z0 + (Z1 - Z0) * v - .030 * abs(u) ** 1.5 * (1 - v) ** 2
            y = back_y(x, min(z, 1.30))
            if y is None: y = back_y(x * .8, z - .03) or .03
            near = max(back_y(x * k, min(z, 1.30) + dz) or -1 for k in (.85, 1) for dz in (0, .015, -.015))
            cv.append(Vector((x, max(y, near) + .008 + .004 * v + .003 * v * math.sin(u * 9 + 1), z)))
            cuv.append((u, v))
    for _ in range(6):                             # relax so it hangs like stiff cloth
        cv = [c if i % NU in (0, NU - 1) or not NU <= i < NU * (NV - 1) else
              Vector((c.x, max(c.y, (cv[i-1].y + cv[i+1].y + cv[i-NU].y + cv[i+NU].y) / 4), c.z)) for i, c in enumerate(cv)]
    cf = grid_faces(NU, NV)
    collar = mesh_ob("SailorCollar", [tuple(c) for c in cv], cf, [pink_m, white_m], cuv)
    for p in collar.data.polygons:
        us = sum(abs(cuv[k][0]) for k in p.vertices) / 4; vs = sum(cuv[k][1] for k in p.vertices) / 4
        e = min((1 - us) * .114, (1 - vs) * (Z0 - Z1))
        if .010 < e < .0165 or .022 < e < .0285: p.material_index = 1
    skin(collar, [nearest_weights(c) for c in cv]); collar_pin = [max(.35, 1 - 1.3 * max(0, uv_[1] - .12)) if uv_[1] > .12 else 1 for uv_ in cuv]
    # rolled neck edge of the collar
    ring = []
    for i in range(48):
        a = 2 * math.pi * i / 48
        d = Vector((math.sin(a), math.cos(a), 0)); o = Vector((0, -.022, 1.330 + .012 * math.cos(a)))
        h = body_tree.ray_cast(o + d * .3, -d)
        r_ = (h[0] - o).length if h[0] and (h[0] - o).length < .11 else .07
        for k, (dr, dz) in enumerate(((.004, .012), (.010, .014), (.022, -.006), (.034, -.030))):
            ring.append(o + d * (r_ + dr) + Vector((0, 0, dz)))
    nf = [(i * 4 + k, ((i + 1) % 48) * 4 + k, ((i + 1) % 48) * 4 + k + 1, i * 4 + k + 1) for i in range(48) for k in range(3)]
    neck = mesh_ob("CollarNeck", [tuple(c) for c in ring], nf, [pink_m])
    skin(neck, [nearest_weights(c) for c in ring]); add_solid(neck, .003); add_sub(neck, 1)

else: cv, cf = [], []
# ---- block heels: the foot is pitched forward, heel pieces are modelled in the flat rest pose
HEEL_PITCH = 24
SOLE = min(v.co.z for v in shoes.data.vertices)
hv, hf, hw = [], [], []
for S, sx in (("l", 1), ("r", -1)):
    an = rig.data.bones[f"foot_{S}"].head_local
    mine = [v.co for v in shoes.data.vertices if v.co.x * sx > 0]
    yb = max(c.y for c in mine); hx = sum(c.x for c in mine if c.y > yb - .05) / sum(1 for c in mine if c.y > yb - .05)
    th = math.radians(HEEL_PITCH)
    flat = Matrix.Rotation(-th, 3, "X")        # undo the pose pitch
    posed = Matrix.Rotation(th, 3, "X")
    ball_z = (posed @ Vector((0, -.105, SOLE - an.z))).z
    hc_ = posed @ Vector((hx - an.x, yb - .041 - an.y, SOLE - an.z))
    HEEL_TIP = (-hc_.y - .006, ball_z)
    b0 = len(hv)
    prof_h = ((0, .92), (.12, .90), (.45, .74), (.8, .66), (.97, .68), (1, .66), (1, 0))
    for t_h, rr in prof_h:
        zc = hc_.z + .006 + (ball_z - hc_.z - .006) * t_h
        for k in range(24):
            a = 2 * math.pi * k / 24; ca, sa = math.cos(a), math.sin(a)
            sq = (abs(ca) ** 4 + abs(sa) ** 4) ** -.25 * .5 + .5      # rounded square section
            slope = math.tan(th) * (1 - t_h) * .028 * sa * rr          # top follows the slanted sole
            q = Vector((hc_.x + .025 * rr * ca * sq, hc_.y + .027 * rr * sa * sq + .004 * t_h, zc + slope))
            hv.append(tuple(flat @ q + an)); hw.append({f"foot_{S}": 1})
    hf += [(b0 + r_ * 24 + k, b0 + r_ * 24 + (k + 1) % 24, b0 + r_ * 24 + 24 + (k + 1) % 24, b0 + r_ * 24 + 24 + k) for r_ in range(len(prof_h) - 1) for k in range(24)]
heels = mesh_ob("Heels", hv, hf, [shoe_m]); skin(heels, hw)

# ---- pleated skirt: knife pleats on a ring of simulated bone chains
WAIST_Z, HEM_Z, PLEATS = .955, .600, 28
if OUTFIT:
    GP = np.array([v.co[:] for v in garment.data.vertices])
    hb = GP[(GP[:, 2] > .87) & (GP[:, 2] < .93)]; sh_ = np.array([0, -.033]) - (hb.min(0) + hb.max(0))[:2] / 2; GP[:, :2] += sh_; print("skirt centred by mm", (sh_ * 1000).round(1))
    WAIST_Z, HEM_Z = float(GP[:, 2].max()) - .012, float(GP[:, 2].min()) + .012
WC = Vector((0, -.045, 0))
def body_radius(a, z):
    d = Vector((math.sin(a), math.cos(a), 0)); o = Vector((WC.x, WC.y, z))
    best = 0
    for t in (body_tree,):
        h = t.ray_cast(o + d * .24, -d, .24)
        if h[0]: best = max(best, (h[0] - o).length)
    return best
def skirt_r(a, v):
    z = WAIST_Z + (HEM_Z - WAIST_Z) * v
    clear = max(body_radius(a, zz) for zz in (z, z - .015, z + .015)) + .013 * smooth(v / .1)
    return max(body_radius(a, WAIST_Z) + .006 + .106 * v ** .85, clear)     # soft A-line that clears the hips
rad = np.array([[skirt_r(2 * math.pi * i / 96, v) for i in range(96)] for v in np.linspace(0, 1, 9)])
if OUTFIT:                                    # smooth surface through the middle of the real pleats, pushed clear of her hips
    ga, gr = np.arctan2(GP[:, 0] - WC.x, GP[:, 1] - WC.y), np.hypot(GP[:, 0] - WC.x, GP[:, 1] - WC.y); raw = np.zeros((9, 96))
    for j in range(9):
        z = WAIST_Z + (HEM_Z - WAIST_Z) * j / 8
        for i in range(96):
            da = np.abs((ga - 2 * math.pi * i / 96 + math.pi) % (2 * math.pi) - math.pi); w_ = np.exp(-(da / .12) ** 2 - ((GP[:, 2] - z) / .018) ** 2)
            raw[j, i] = (gr * w_).sum() / w_.sum() if w_.sum() > 1e-4 else np.nan
    for j in range(7, -1, -1): raw[j] = np.where(np.isnan(raw[j]), raw[j + 1], raw[j])
    rad = raw.copy()
    for _ in range(3): rad = (np.roll(rad, 1, 1) + rad * 2 + np.roll(rad, -1, 1)) / 4
    raw = rad.copy()
    need = np.array([[body_radius(2 * math.pi * i / 96, WAIST_Z + (HEM_Z - WAIST_Z) * j / 8) + (-.006 if j == 0 else .005 + .006 * smooth(j / 2)) for i in range(96)] for j in range(9)])
    rad = np.maximum(rad, need); print("skirt eased outwards by up to mm", round(float((rad - raw).max()) * 1000, 1))
for _ in range(3): rad = (np.roll(rad, 1, 1) + rad * 2 + np.roll(rad, -1, 1)) / 4
def skirt_p(a, v, off=0):
    i = (a / (2 * math.pi) * 96) % 96; i0 = int(i); fi = i - i0; j = min(v * 8, 7.999); j0 = int(j); fj = j - j0
    r_ = ((rad[j0, i0] * (1 - fi) + rad[j0, (i0 + 1) % 96] * fi) * (1 - fj) + (rad[j0 + 1, i0] * (1 - fi) + rad[j0 + 1, (i0 + 1) % 96] * fi) * fj) + off
    return Vector((WC.x + math.sin(a) * r_, WC.y + math.cos(a) * r_, WAIST_Z + (HEM_Z - WAIST_Z) * v))
PX, PY = 112, 26                               # cloth-solver grid that the pleats ride on
prof = ((0, 0), (.33, .15), (.66, .5), (.97, 1), (1.0, .93), (.93, .30), (.62, -.10), (.60, -.22), (.8, -.2), (.995, -.12))
sv, suv, sw = [], [], []
ROWS = 25
for j in range(ROWS):
    v = j / (ROWS - 1)
    for p in range(PLEATS):
        rnd = math.sin(p * 12.9898) * 43758.5; rnd -= math.floor(rnd)
        for u, d in prof:
            depth = (.0025 + .013 * v) * (.85 + .4 * rnd)
            a = 2 * math.pi * (p + u) / PLEATS + .02 * (rnd - .5) * v
            sv.append(skirt_p(a, v, d * depth)); suv.append((p + u, 1 - v))
            sw.append((a / (2 * math.pi) * PX % PX, v * (PY - 1), d * depth))
nu = PLEATS * len(prof)
if OUTFIT:                                    # every vertex of the real skirt remembers its place on the solver grid
    sv, suv, sw = [], [], []
    for g_ in GP:
        a = math.atan2(g_[0] - WC.x, g_[1] - WC.y) % (2 * math.pi); v = max(0, min(1, (WAIST_Z - g_[2]) / (WAIST_Z - HEM_Z)))
        q_old = raw_p = None
        i_ = a / (2 * math.pi) * 96; i0 = int(i_) % 96; fi = i_ - int(i_); j_ = min(v * 8, 7.999); j0 = int(j_); fj = j_ - j0
        rr_ = (raw[j0, i0] * (1 - fi) + raw[j0, (i0 + 1) % 96] * fi) * (1 - fj) + (raw[j0 + 1, i0] * (1 - fi) + raw[j0 + 1, (i0 + 1) % 96] * fi) * fj
        dep_ = math.hypot(g_[0] - WC.x, g_[1] - WC.y) - rr_
        if dep_ < 0: dep_ = -.005 * math.tanh(-dep_ / .005)      # inner folds stay off her legs
        q = skirt_p(a, v, dep_); q.z = g_[2]
        sv.append(q); sw.append((a / (2 * math.pi) * PX % PX, v * (PY - 1), dep_))
    skirt = garment; skirt.name = "PleatedSkirt"
    skirt.data.vertices.foreach_set("co", [x for q in sv for x in q]); skirt.data.update()
else: skirt = mesh_ob("PleatedSkirt", [tuple(c) for c in sv], grid_faces(nu, ROWS, True), [skirt_m], suv)
HEADC = Vector((0, -.045, 1.470))
if OUTFIT:                                    # the ribbed hem goes over the waistband: widen it wherever the skirt is wider
    grow, SQ = np.zeros(72), np.array([q[:] for q in sv]); sa, sr = np.arctan2(SQ[:, 0] - WC.x, SQ[:, 1] - WC.y), np.hypot(SQ[:, 0] - WC.x, SQ[:, 1] - WC.y)
    HQ = np.array([v.co[:] for v in shirt.data.vertices]); tq = (np.abs(HQ[:, 0]) < .19) & (HQ[:, 2] < 1.03)
    ha, hr_ = np.arctan2(HQ[:, 0] - WC.x, HQ[:, 1] - WC.y), np.hypot(HQ[:, 0] - WC.x, HQ[:, 1] - WC.y); hem_z = HQ[tq][:, 2].min()
    for i in range(72):
        near_ = lambda a: np.abs((a - 2 * math.pi * i / 72 + math.pi) % (2 * math.pi) - math.pi) < .08
        a_, b_ = near_(sa) & (SQ[:, 2] > hem_z - .015), near_(ha) & tq & (HQ[:, 2] < hem_z + .05)
        if a_.any() and b_.any(): grow[i] = max(0, sr[a_].max() + .006 - hr_[b_].min())
    grow = np.maximum.reduce([np.roll(grow, k) for k in (-1, 0, 1)])
    for _ in range(3): grow = (np.roll(grow, 1) + 2 * grow + np.roll(grow, -1)) / 4
    print("hem widened by up to mm", round(grow.max() * 1000, 1), "hem z", round(hem_z, 3))
    for i in np.nonzero(np.abs(HQ[:, 0]) < .19)[0]:
        t = 1 - smooth((HQ[i, 2] - hem_z - .05) / .11)
        if t <= 0: continue
        u = ha[i] / (2 * math.pi) * 72 % 72; k = int(u); g_ = (grow[k % 72] * (1 - u + k) + grow[(k + 1) % 72] * (u - k)) * t
        shirt.data.vertices[i].co.x += math.sin(ha[i]) * g_; shirt.data.vertices[i].co.y += math.cos(ha[i]) * g_
    shirt.data.update()
# ---- hair: guide strands grown from the scalp, then ~40k rendered strands around them
gs = body.vertex_groups["scalp"].index
scalp = {v.index for v in body.data.vertices if any(g.group == gs and g.weight > .4 for g in v.groups)}
tris = [[body.data.vertices[i].co.copy() for i in p.vertices] for p in body.data.polygons if all(i in scalp for i in p.vertices)]
area = np.array([((q[2] - q[0]).cross(q[3 % len(q)] - q[1])).length for q in tris]); area /= area.sum()
print("scalp polys", len(tris))
STR_PTS, HAIR_END = 36, .99
collide = BVHTree.FromPolygons([v.co.copy() for v in shirt.data.vertices] + [Vector(c) for c in cv],
                               [tuple(p.vertices) for p in shirt.data.polygons] + [tuple(len(shirt.data.vertices) + k for k in q) for q in cf])
def grow(root, nrm_, layer, end):
    """Comb a strand: over the skull towards the crown/back, then straight down the back."""
    pts = [root - nrm_ * .007]
    p = root.copy(); d = (nrm_ * .04 + Vector((0, .8, .02))).normalized()
    total, step = 0, .012
    # where across the back this strand ends up: gathered so the collar stays visible
    x_goal = math.copysign(.086 * min(1, abs(root.x) / .062) ** .75, root.x)
    while p.z > end and total < .9:
        lay = .02 + (layer - .02) * smooth(total / .09)   # lift off the scalp gradually, so roots never kink
        AX, AY, AZ = .074 * (1 + lay), .092 * (1 + lay), .099 * (1 + lay)
        rel = p - HEADC
        n = Vector((rel.x / AX ** 2, rel.y / AY ** 2, max(rel.z, 0) / AZ ** 2)).normalized()
        back = smooth((rel.y + .045) / .075)              # 0 at the face, 1 once behind the ears
        fall = max(back * smooth((1.532 - p.z) / .05), smooth((1.44 - p.z) / .03))
        comb = Vector((rel.x * 2.0, 1.0, .10 if rel.y < 0 else -.7))   # brushed back over the crown
        down = Vector(((x_goal - p.x) * (2.2 if p.z < 1.46 else .5), .10 * (1 - back), -1))
        want = comb.normalized() * (1 - fall) + down * fall
        want -= n * min(0, want.dot(n)) if p.z > 1.40 else Vector()
        d = (d * .6 + want.normalized() * .4).normalized()
        p = p + d * step; total += step
        rel = p - HEADC
        # skull shell above ear height, a straight curtain below it (no curling under)
        e = Vector((rel.x / AX, rel.y / AY, max(rel.z, 0) / AZ))
        if e.length < 1 and p.z > 1.37:
            w_ = smooth((p.z - 1.37) / .06); e2 = e.normalized()
            q = HEADC + Vector((e2.x * AX, e2.y * AY, e2.z * AZ if rel.z > 0 else rel.z))
            p = p.lerp(q, w_)
        elif e.length > 1.035 and p.z > 1.37:  # ...and never balloon away from the head
            k_ = 1.035 / e.length; tz = p.z if rel.z < 0 else HEADC.z + rel.z * k_
            p = Vector((HEADC.x + rel.x * k_, HEADC.y + rel.y * k_, tz))
        if p.z < 1.42:                         # drape over collar and back
            h = collide.ray_cast(Vector((max(-.13, min(.13, p.x)), .6, min(p.z, 1.335 if OUTFIT else 1.30))), Vector((0, -1, 0)))
            floor_y = (h[0].y if h[0] else .03) + .013 + layer * .14
            if p.y < floor_y: p.y += (floor_y - p.y) * smooth((1.42 - p.z) / .10)
            else: p.y += (floor_y - p.y) * .10 * smooth((1.36 - p.z) / .10)
        d = (p - pts[-1]).normalized() if (p - pts[-1]).length > 1e-5 else d
        pts.append(p.copy())
    P = np.array([list(q) for q in pts]); L = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))])
    t_ = np.linspace(0, L[-1], STR_PTS)
    return np.stack([np.interp(t_, L, P[:, k]) for k in range(3)], 1)
NG = 2200
guides, roots = [], []
for q in (tris[i] for i in rng.choice(len(tris), NG, p=area)):
    a, c = rng.random(2)
    r0 = (q[0] * (1 - a) + q[1] * a) * (1 - c) + (q[3 % len(q)] * (1 - a) + q[2] * a) * c
    n0 = (r0 - HEADC).normalized()
    x_end = HAIR_END + .11 * (abs(r0.x) / .074) ** 1.6 + .13 * rng.random() ** 1.8   # layered, V-shaped ends
    crown = smooth((r0.z - 1.49) / .035)       # lie flatter on top of the head
    guides.append(grow(r0, n0, .05 + (.17 - .13 * crown) * rng.random() ** 1.2, x_end)); roots.append(list(r0))
guides = np.array(guides); roots = np.array(roots)
for _ in range(5):                             # iron out kinks along each strand
    guides[:, 1:-1] = (guides[:, :-2] + 2 * guides[:, 1:-1] + guides[:, 2:]) / 4
# loose waves: neighbouring locks share a phase, amplitude grows towards the tips
tg = np.linspace(0, 1, STR_PTS)[None, :]
lock = np.round(roots[:, 0] / .013) * 1.9 + np.round(roots[:, 2] / .03) * .8
low = np.clip((1.40 - guides[:, :, 2]) / .32, 0, 1) ** 1.3
wave = guides[:, :, 2] * 34 + lock[:, None] + rng.normal(0, .25, (NG, 1))
guides[:, :, 0] += .0125 * low * np.sin(wave) - guides[:, :, 0] * .16 * low
guides[:, :, 1] += .0085 * low * (np.cos(wave) + 1)
NC = 20
parent_i = np.repeat(np.arange(NG), NC); N = len(parent_i)
t_ = np.linspace(0, 1, STR_PTS)[None, :, None]
spread = rng.normal(0, 1, (N, 1, 3)) * np.array([.0046, .0032, .0032])
top_ = np.clip((roots[parent_i, 2] - 1.49) / .035, 0, 1)[:, None, None]
spread = spread * (1 - top_ * np.array([0, .3, .75]))
rn_ = roots - np.array(HEADC); rn_ = (rn_ / np.linalg.norm(rn_, axis=1, keepdims=True))[parent_i][:, None, :]
out_ = np.clip((spread * rn_).sum(2, keepdims=True), 0, None) * rn_      # outward part of the scatter...
spread = spread - out_ * (1 - np.clip(t_ / .14, 0, 1))                   # ...fades in, so no root floats off the scalp
tip = rng.normal(0, 1, (N, 1, 3)) * np.array([.0050, .0045, .012])
freq, phs = rng.uniform(1, 3, (N, 1, 1)), rng.uniform(0, 6.28, (N, 1, 3))
strands = guides[parent_i] + spread * (1 - .45 * np.sin(np.pi * t_) ** 2) + tip * t_ ** 3 + np.sin(t_ * 6.28 * freq + phs) * .0016 * t_ * (1 - .7 * top_ * (t_ < .3))
fly = rng.random(N) < .025                     # a few flyaways catch the rim light
strands[fly] += (np.sin(t_ * 5 + phs[fly]) * .016 * t_ ** 2)
strands = strands.astype(np.float32)

hc = bpy.data.hair_curves.new("Hair")
hc.add_curves([STR_PTS] * N)
hc.attributes["position"].data.foreach_set("vector", strands.reshape(-1))
ra = hc.attributes.new("radius", "FLOAT", "POINT") if "radius" not in hc.attributes else hc.attributes["radius"]
ra.data.foreach_set("value", np.broadcast_to(.00016 * (1 - .75 * t_[0, :, 0] ** 4), (N, STR_PTS)).astype(np.float32).reshape(-1))
tone = hc.attributes.new("tone", "FLOAT", "CURVE")      # colour varies lock by lock, like real hair
tone.data.foreach_set("value", np.clip(rng.normal(.42, .13, NG)[parent_i] + rng.normal(0, .13, N), 0, 1).astype(np.float32))
hair = link(bpy.data.objects.new("Hair", hc))
hair_m = bpy.data.materials.new("Hair"); hair_m.use_nodes = True; nt = hair_m.node_tree; nt.nodes.clear()
hb = nt.nodes.new("ShaderNodeBsdfHairPrincipled"); hb.parametrization = "COLOR"
ci = nt.nodes.new("ShaderNodeAttribute"); ci.attribute_name = "tone"; rp = nt.nodes.new("ShaderNodeValToRGB")
rp.color_ramp.elements[0].color = (.020, .009, .0065, 1); rp.color_ramp.elements[1].color = (.125, .056, .036, 1)
nt.links.new(ci.outputs["Fac"], rp.inputs[0]); nt.links.new(rp.outputs[0], hb.inputs["Color"])
hb.inputs["Roughness"].default_value = .26; hb.inputs["Radial Roughness"].default_value = .45
ho = nt.nodes.new("ShaderNodeOutputMaterial"); nt.links.new(hb.outputs[0], ho.inputs[0])
hc.materials.append(hair_m)
scalp_m, nt, b, _ = new_mat("ScalpUnderHair"); b.inputs["Base Color"].default_value = (.035, .017, .012, 1); b.inputs["Roughness"].default_value = .9
body.data.materials.append(scalp_m)
for p in body.data.polygons:
    if any(i in scalp for i in p.vertices): p.material_index = 1

# ---- satin hair bow
BOWC = Vector((0, .094, 1.490))
def bow(part):
    v, f = [], []
    def surf(fn, nu, nv):
        b0 = len(v)
        for j in range(nv):
            for i in range(nu): v.append(fn(i / (nu - 1), j / (nv - 1)))
        f.extend(tuple(b0 + k for k in q) for q in grid_faces(nu, nv))
    for s in (-1, 1):
        def loop(u, w, s=s):                   # u round the loop, w across the ribbon
            a = 2 * math.pi * u; L = .088
            r_ = (1 - math.cos(a)) / 2
            wd = .012 + .036 * r_ ** .8
            fold = .005 * math.sin(w * math.pi * 3) * (1 - r_ * .6)
            return Vector((s * L * r_, .015 * math.sin(a) * (1.2 - .4 * r_) + fold - .012 * r_, (w - .5) * 2 * wd - .010 * r_ ** 2 + .006 * r_))
        if part == "loops": surf(loop, 41, 13)
        def tail(u, w, s=s):
            wd = .010 + .021 * u
            notch = .022 * (1 - abs(2 * w - 1)) * smooth((u - .8) / .2)
            return Vector((s * (.006 + .050 * u + .012 * math.sin(u * 3)) + (w - .5) * 2 * wd, .006 + .030 * smooth(u * 2) + .004 * math.sin(u * 7 + w * 2) * u, -.012 - .150 * u + notch))
        if part == "tails": surf(lambda i_, j_, t=tail: t(j_, i_), 9, 27)
    def knot(u, w):
        a = 2 * math.pi * u
        return Vector((math.cos(a) * .013 * (1 + .25 * (2 * w - 1) ** 2), math.sin(a) * .017, (w - .5) * .036))
    if part == "loops": surf(knot, 21, 9)
    return v, f
near = guides[(np.abs(guides[:, :, 2] - BOWC.z) < .02) & (np.abs(guides[:, :, 0]) < .03)]
BOWC.y = float(np.percentile(near[:, 1], 98)) + .006         # sits on the outside of the hair
bv_, bf_ = bow("loops")
tilt_m = Matrix.Rotation(math.radians(-14), 3, "X")
bow_ob = mesh_ob("HairBow", [tuple(BOWC + Vector((0, .016, 0)) + tilt_m @ c * .98) for c in bv_], bf_, [satin_m])
skin(bow_ob, [{"head": 1}] * len(bv_)); add_solid(bow_ob, .0012); add_sub(bow_ob, 1)
tv_, tf_ = bow("tails")
tails = mesh_ob("BowTails", [tuple(BOWC + Vector((0, .016, 0)) + tilt_m @ c * .98) for c in tv_], tf_, [satin_m])
skin(tails, [{"head": 1}] * len(tv_)); tails_pin = [max(.05, 1 - (i % (9 * 27)) // 9 / 3) for i in range(len(tv_))]

# hair motion cage: HC columns x HS rows of nodes hanging down the back
HC, HS = 7, 7
HX, HT = .095, 1.42
hz = [HT - (HT - HAIR_END) * k / (HS - 1) for k in range(HS)]
allp = guides.reshape(-1, 3)
cage0 = []
for c in range(HC):
    x = -HX + 2 * HX * c / (HC - 1); col = []
    for z in hz:
        near = allp[(np.abs(allp[:, 2] - z) < .02) & (np.abs(allp[:, 0] - x) < .035)]
        col.append(Vector((x, float(near[:, 1].mean()) if len(near) else (col[-1].y if col else .03), z)))
    cage0.append(col)

# bones for skirt chains and hair cage
bpy.context.view_layer.objects.active = rig; rig.select_set(True)
bpy.ops.object.mode_set(mode="EDIT")
def ebone(n, h, t):
    e = rig.data.edit_bones.new(n); e.head, e.tail = h, t; e.use_deform = True
for c in range(HC):
    for k in range(HS): ebone(f"hair_{c}_{k}", cage0[c][k], cage0[c][k] - Vector((0, 0, .03)))
bpy.ops.object.mode_set(mode="OBJECT")
skirt.parent = rig; add_solid(skirt, .0012)
cage = mesh_ob("HairCage", [tuple(p) for col in cage0 for p in col], [], [scalp_m], smooth_=False)
at = cage.data.attributes.new("rest", "FLOAT_VECTOR", "POINT"); at.data.foreach_set("vector", [x for col in cage0 for p in col for x in p])
skin(cage, [{f"hair_{c}_{k}": 1} for c in range(HC) for k in range(HS)]); cage.hide_render = True

# invisible hull of the hair, so the bow tails lie on top of it
hx_ = [-.09 + .18 * i / 12 for i in range(13)]; hzz = [1.56 - .55 * j / 22 for j in range(23)]
shv, shw = [], []
for z in hzz:
    for x in hx_:
        nr = allp[(np.abs(allp[:, 2] - z) < .02) & (np.abs(allp[:, 0] - x) < .018)]
        y = float(np.percentile(nr[:, 1], 96)) + .004 if len(nr) > 4 else -.01
        shv.append((x, y, z))
        if z >= HT: shw.append({"head": 1})
        else:
            gx_ = min(HC - 1.001, max(0, (x + HX) / (2 * HX) * (HC - 1))); gz_ = min(HS - 1.001, (HT - z) / (HT - HAIR_END) * (HS - 1))
            a_, b2 = int(gx_), int(gz_); u_, w_ = gx_ - a_, gz_ - b2
            shw.append({f"hair_{a_}_{b2}": (1-u_)*(1-w_), f"hair_{a_+1}_{b2}": u_*(1-w_), f"hair_{a_}_{b2+1}": (1-u_)*w_, f"hair_{a_+1}_{b2+1}": u_*w_})
hull = mesh_ob("HairHull", shv, grid_faces(13, 23), [scalp_m]); skin(hull, shw)

P = strands.reshape(-1, 3)
gx = np.clip((P[:, 0] + HX) / (2 * HX) * (HC - 1), 0, HC - 1.001); gz = np.clip((HT - P[:, 2]) / (HT - HAIR_END) * (HS - 1), 0, HS - 1.001)
cx, cz = gx.astype(int), gz.astype(int); fx, fz = gx - cx, gz - cz
for n, (a, b_) in enumerate(((0, 0), (1, 0), (0, 1), (1, 1))):
    ia = hc.attributes.new(f"ci{n}", "INT", "POINT"); ia.data.foreach_set("value", ((cx + a) * HS + cz + b_).astype(np.int32))
    wa = hc.attributes.new(f"cw{n}", "FLOAT", "POINT"); wa.data.foreach_set("value", ((fx if a else 1 - fx) * (fz if b_ else 1 - fz)).astype(np.float32))
ng = bpy.data.node_groups.new("HairFollow", "GeometryNodeTree")
ng.interface.new_socket("Geometry", in_out="INPUT", socket_type="NodeSocketGeometry")
ng.interface.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
N_ = ng.nodes.new; L_ = ng.links.new
gin, gout, oi, sp_ = N_("NodeGroupInput"), N_("NodeGroupOutput"), N_("GeometryNodeObjectInfo"), N_("GeometryNodeSetPosition")
oi.transform_space = "RELATIVE"; oi.inputs[0].default_value = cage
pos_, rst = N_("GeometryNodeInputPosition"), N_("GeometryNodeInputNamedAttribute")
rst.data_type = "FLOAT_VECTOR"; rst.inputs[0].default_value = "rest"
df = N_("ShaderNodeVectorMath"); df.operation = "SUBTRACT"; L_(pos_.outputs[0], df.inputs[0]); L_(rst.outputs[0], df.inputs[1])
acc = None
for n in range(4):
    si, ai, aw = N_("GeometryNodeSampleIndex"), N_("GeometryNodeInputNamedAttribute"), N_("GeometryNodeInputNamedAttribute")
    si.data_type = "FLOAT_VECTOR"; si.domain = "POINT"
    ai.data_type = "INT"; ai.inputs[0].default_value = f"ci{n}"; aw.data_type = "FLOAT"; aw.inputs[0].default_value = f"cw{n}"
    L_(oi.outputs["Geometry"], si.inputs["Geometry"]); L_(df.outputs[0], si.inputs["Value"]); L_(ai.outputs[0], si.inputs["Index"])
    sc = N_("ShaderNodeVectorMath"); sc.operation = "SCALE"; L_(si.outputs[0], sc.inputs[0]); L_(aw.outputs[0], sc.inputs["Scale"])
    if acc is None: acc = sc.outputs[0]
    else:
        ad = N_("ShaderNodeVectorMath"); L_(acc, ad.inputs[0]); L_(sc.outputs[0], ad.inputs[1]); acc = ad.outputs[0]
L_(gin.outputs[0], sp_.inputs["Geometry"]); L_(acc, sp_.inputs["Offset"]); L_(sp_.outputs[0], gout.inputs[0])
hm = hair.modifiers.new("Follow", "NODES"); hm.node_group = ng
hb_ = rig.data.bones["head"]
hair.parent, hair.parent_type, hair.parent_bone = rig, "BONE", "head"
hair.matrix_parent_inverse = (hb_.matrix_local @ Matrix.Translation((0, hb_.length, 0))).inverted()

# ------------------------------------------------------------------ animation
rest4 = {b.name: b.matrix_local.copy() for b in rig.data.bones}
head_ = {b.name: b.head_local.copy() for b in rig.data.bones}
tail_ = {b.name: b.tail_local.copy() for b in rig.data.bones}
parent = {b.name: (b.parent.name if b.parent else None) for b in rig.data.bones}
order = [b.name for b in rig.data.bones if not b.name.startswith(("skirt_", "hair_"))]
I3 = Matrix.Identity(3)
FWD = Vector((0, -1, 0))                       # she faces -Y; her left is +X


def rot(axis, deg):
    return Matrix.Rotation(math.radians(deg), 3, axis)


def aim(rest_dir, rest_hinge, new_dir, hinge):
    def frame(d, h):
        d = d.normalized(); h = (h - d * h.dot(d)).normalized()
        return Matrix((d, h, d.cross(h))).transposed()
    return frame(new_dir, hinge) @ frame(rest_dir, rest_hinge).transposed()


def spin(v, a):                                # toe-up rotation in the forward/up plane
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return v[0] * c - v[1] * s, v[0] * s + v[1] * c
BALL = spin((.105, SOLE - head_["foot_l"].z), -HEEL_PITCH)       # (forward, up) from the ankle
HEEL = (HEEL_TIP[0], BALL[1])
FOOT_H = -BALL[1]
STANCE = .62


def foot_path(p):
    """Ankle (forward, height) and toe-up pitch for gait phase p; the stance foot is pinned to the ground."""
    def stance(p):
        y = (.30 - p) * STRIDE
        a, piv = (13 * (1 - smooth(p / .1)), HEEL) if p < .1 else (-48 * smooth((p - .32) / .38), BALL)
        r = spin(piv, a)
        return y + piv[0] - r[0], FOOT_H + piv[1] - r[1], a
    if p < STANCE: return stance(p)
    u = (p - STANCE) / (1 - STANCE)
    y0, z0, a0 = stance(STANCE - 1e-6); y1, z1, a1 = stance(0)
    v = -STRIDE * (1 - STANCE)
    y = (2*u**3 - 3*u**2 + 1) * y0 + (u**3 - 2*u**2 + u) * v * .4 + (-2*u**3 + 3*u**2) * y1 + (u**3 - u**2) * v * .6
    return y, z0 + (z1 - z0) * smooth(u) + .03 * math.sin(math.pi * u) ** 2, a0 + (a1 - a0) * smooth(u * 1.05)


max_reach = 0
def body_pose(f):
    global max_reach
    ph = (f / STEP_FRAMES) % 1.0; w = 2 * math.pi * ph; loop = f / FRAMES * 2 * math.pi
    R = {}
    pelvis = rot("Z", -6 * math.cos(w)) @ rot("Y", 3.4 * math.sin(w + .35))
    hips = head_["pelvis"] + Vector((.017 * math.sin(w + .2), 0, .004 - .011 * math.cos(2 * w - .5)))
    R["pelvis"] = pelvis
    R["spine_01"] = rot("Z", -2 * math.cos(w)) @ rot("Y", 1.2 * math.sin(w + .35))
    R["spine_02"] = rot("Z", 2 * math.cos(w)) @ rot("Y", -.8 * math.sin(w))
    R["spine_03"] = rot("Z", 5 * math.cos(w)) @ rot("Y", -1.6 * math.sin(w))
    R["neck_01"] = rot("Z", 2 * math.cos(w))
    R["head"] = rot("Z", 2 * math.sin(loop)) @ rot("Y", 2.5 * math.sin(loop + 1)) @ rot("X", 1.2 * math.sin(2 * w))
    for S, sx, pp in (("l", 1, ph), ("r", -1, (ph + .5) % 1)):
        up, lo, ft, ball = f"thigh_{S}", f"calf_{S}", f"foot_{S}", f"ball_{S}"
        y, z, a = foot_path(pp)
        hip = hips + pelvis @ (head_[up] - head_["pelvis"])
        ank = Vector((sx * .042, 0, z + GROUND)) + FWD * (y - .012) + Vector((0, head_[up].y, 0))
        d1, d2 = head_[lo] - head_[up], head_[ft] - head_[lo]
        l1, l2 = d1.length, d2.length
        v = ank - hip; max_reach = max(max_reach, v.length / (l1 + l2))
        d = min(v.length, (l1 + l2) * .9995); v.normalize()
        X = Vector((1, 0, 0))
        hinge = (X - v * X.dot(v)).normalized()
        fw = v.cross(hinge)
        if fw.dot(FWD) < 0: fw = -fw
        c = (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d)
        knee = hip + v * (l1 * c) + fw * (l1 * math.sqrt(max(0, 1 - c * c)))
        R[up] = aim(d1, X, knee - hip, hinge); R[lo] = aim(d2, X, hip + v * d - knee, hinge)
        R[ft] = rot("Z", sx * 4) @ rot("X", HEEL_PITCH - a); R[ball] = rot("Z", sx * 4) @ rot("X", -a * (.3 if a < 0 else 1))
    chest = R["spine_03"]
    for S, sx, pp in (("l", 1, ph), ("r", -1, (ph + .5) % 1)):
        sw = -math.cos(2 * math.pi * pp - .15)   # arm swings opposite to its own leg
        n = lambda k: f"{k}_{S}"
        R[n("clavicle")] = chest @ rot("Y", sx * 4)
        def dirv(out, fwd): return Vector((sx * math.sin(math.radians(out)), 0, -math.cos(math.radians(out)))) + FWD * math.tan(math.radians(fwd))
        hinge_r = Vector((sx * .55, .0, .65)).cross(head_[n("lowerarm")] - head_[n("upperarm")])
        u_dir, l_dir, h_dir = dirv(19, 17 * sw - 3), dirv(11, 21 * sw + 13), dirv(6, 21 * sw + 15)
        U0 = tail_[n("upperarm")] - head_[n("upperarm")]; L0 = tail_[n("lowerarm")] - head_[n("lowerarm")]
        H0 = head_[n("middle_01")] - head_[n("hand")]
        bend0 = U0.cross(L0)                       # natural elbow axis in the rest pose
        bend1 = Vector((-1, 0, 0)) if bend0.x < 0 else Vector((1, 0, 0))
        R[n("upperarm")] = aim(U0, bend0, u_dir, bend1 + Vector((0, .25 * sx, 0)))
        R[n("lowerarm")] = aim(L0, bend0, l_dir, bend1 + Vector((0, .25 * sx, 0)))
        palm0 = (head_[n("index_01")] - head_[n("pinky_01")])
        R[n("hand")] = aim(H0, palm0, h_dir, FWD + Vector((sx * .30, 0, 0)))
        fwd_axis = (R[n("hand")] @ palm0).normalized()
        for i, fin in enumerate(("index", "middle", "ring", "pinky")):
            for j in (1, 2, 3):
                R[n(f"{fin}_0{j}")] = Matrix.Rotation(math.radians(sx * -(9 + 4 * i) * j * .6), 3, fwd_axis) @ R[n("hand")]
    return R, hips


def fk(f):
    R, hips = body_pose(f); G = {}
    for n in order:
        p = parent[n]
        if n not in R: R[n] = R[p] if p else I3
        pos = head_[n] if p is None else G[p][1] + G[p][0] @ (head_[n] - head_[p])
        G[n] = (R[n], hips if n == "pelvis" else pos)
    return G


def carry(G, bone, p):                          # move a rest-space point rigidly with a bone
    R, pos = G[bone]; return pos + R @ (p - head_[bone])


hr = [[p.copy() for p in col] for col in cage0]; hrp = [[p.copy() for p in col] for col in cage0]


def simulate(G, f):
    lp = 2 * math.pi * f / FRAMES
    gust = .0008 * (1 + math.sin(2 * lp) + .6 * math.sin(5 * lp + 1))
    # hair: heavy strands swinging from the head, resting on the back
    for c in range(HC):
        hr[c][0] = carry(G, "head", cage0[c][0])
        for k in range(1, HS):
            cur = hr[c][k]; u = k / (HS - 1)
            t = carry(G, "head", cage0[c][k]).lerp(carry(G, "spine_03", cage0[c][k]), .75 * smooth(u * 1.4))
            new = cur + (cur - hrp[c][k]) * .90 + (t - cur) * (.26 - .14 * u) + Vector((gust * .9 * math.sin(2 * lp + c * .5), gust * .9 * u, -.0008))
            hrp[c][k] = cur
            L = (cage0[c][k] - cage0[c][k - 1]).length
            new = hr[c][k - 1] + (new - hr[c][k - 1]).normalized() * L
            R, pos = G["spine_03"]                 # keep it outside the blouse
            loc = R.transposed() @ (new - pos) + head_["spine_03"]
            loc.y = max(loc.y, cage0[c][k].y - .003)
            new = pos + R @ (loc - head_["spine_03"])
            dv = new - t; lim = .006 + .050 * u
            hr[c][k] = t + dv * (min(1, lim / dv.length) if dv.length > 0 else 1)
    for k in range(1, HS):
        off = [hr[c][k] - cage0[c][k] for c in range(HC)]
        for c in range(HC):
            hr[c][k] = cage0[c][k] + off[c] * .6 + (off[max(0, c - 1)] + off[min(HC - 1, c + 1)]) * .2


rig.animation_data_create(); rig.animation_data.action = bpy.data.actions.new("Stroll")
for pb in rig.pose.bones: pb.rotation_mode = "QUATERNION"
last_q = {}
def key_bone(n, Gl, f):
    """Key a bone so its armature-space matrix equals Gl."""
    p = parent[n]
    rel = (rest4[p].inverted() @ rest4[n]) if p else rest4[n]
    B = (GM[p] @ rel).inverted() @ Gl if p else rel.inverted() @ Gl
    loc, q, _ = B.decompose()
    if n in last_q and q.dot(last_q[n]) < 0: q.negate()
    last_q[n] = q; pb = rig.pose.bones[n]
    pb.rotation_quaternion = q; pb.keyframe_insert("rotation_quaternion", frame=f + 1)
    if p is None or n == "pelvis": pb.location = loc; pb.keyframe_insert("location", frame=f + 1)
for f in range(-FRAMES, FRAMES + 1):           # the first pass lets skirt and hair settle into the loop
    G = fk(f % FRAMES if f < FRAMES else FRAMES); simulate(G, f)
    if f < 0: continue
    GM = {}
    for n in order:
        GM[n] = Matrix.Translation(G[n][1]) @ (G[n][0] @ rest4[n].to_3x3()).to_4x4(); key_bone(n, GM[n], f)
    for c in range(HC):
        for k in range(HS):
            n = f"hair_{c}_{k}"; key_bone(n, Matrix.Translation(hr[c][k]) @ rest4[n].to_3x3().to_4x4(), f)
print("max leg reach", round(max_reach, 4))


# ------------------------------------------------------------------ cloth simulation
def collider(o, outer=.004, friction=6):
    m = o.modifiers.new("Collision", "COLLISION")
    o.collision.thickness_outer, o.collision.thickness_inner = outer, .02
    o.collision.cloth_friction = friction; o.collision.use_culling = True
    o.hide_render = True
    return o
legs_c = collider(shell("LegCollider", lambda c: SOCK_TOP - .4 < c.z < .97 and (abs(c.x) < .24 or c.z < .5), .004, white_m), .005)
sock_c = link(socks.copy()); sock_c.data = socks.data.copy(); sock_c.name = "SockCollider"
for m in [m for m in sock_c.modifiers if m.type != "ARMATURE"]: sock_c.modifiers.remove(m)
collider(sock_c, .005)
collider(torso_c, .003); collider(hull, .002, 2)

pv = [skirt_p(2 * math.pi * i / PX, j / (PY - 1)) for j in range(PY) for i in range(PX)]
proxy = mesh_ob("SkirtCloth", [tuple(q) for q in pv], grid_faces(PX, PY, True), [pink_m])
pw = []
for q in pv:
    v = (WAIST_Z - q.z) / (WAIST_Z - HEM_Z); w0 = nearest_weights(q); t = smooth(v / .15)
    ws = {n: x * (1 - t) for n, x in w0.items()}; ws["pelvis"] = ws.get("pelvis", 0) + t; pw.append(ws)
skin(proxy, pw)


XF = 40                                        # frames of cross-fade that close the loop
SIM0 = 2 * FRAMES + 1 - XF - 2 * STEP_FRAMES    # two steps of warm-up, then the cross-fade lead-in
def cloth(o, pin, mass, tension, bend, coll, against, air=1.0, damp=5, stiff=1.0):
    g = o.vertex_groups.new(name="Pin")
    for i, w in enumerate(pin):
        if w > 0: g.add([i], w, "REPLACE")
    m = o.modifiers.new("Cloth", "CLOTH"); st = m.settings
    st.quality, st.mass, st.air_damping = 8, mass, air
    st.tension_stiffness = st.compression_stiffness = tension; st.shear_stiffness = tension * .5
    st.bending_stiffness = bend; st.tension_damping = st.compression_damping = st.shear_damping = damp; st.bending_damping = .6
    st.vertex_group_mass = "Pin"; st.pin_stiffness = stiff
    grp = bpy.data.collections.new(o.name + "_hits")          # each garment only collides with what it touches
    for x in against: grp.objects.link(x)
    st.effector_weights.gravity = .6
    m.collision_settings.collection = grp
    m.collision_settings.collision_quality = 4; m.collision_settings.distance_min = coll
    m.point_cache.frame_start, m.point_cache.frame_end = SIM0, 3 * FRAMES + 1
    return m
# a faint pull towards the flared shape stands in for the stiffness of pressed pleats
cloth(proxy, [1 if i < 2 * PX else .025 * (1 - .6 * (i // PX) / PY) for i in range(PX * PY)], .20, 18, 9, .004, (legs_c, sock_c))
collider(proxy, .004)
if not OUTFIT:
    sp_ = []
    for v in shirt.data.vertices:                  # held at yoke and shoulder seams, free below
        if abs(v.co.x) > .16 and v.co.z > 1.0: sp_.append(max(.75, 1 - max(0, along(v.co) - .04) / .12))   # puff keeps its shape
        else:
            side = smooth((abs(v.co.x) - .075) / .04)          # side seams stay put up to the armpit
            sp_.append(max(.22, 1 - max(0, 1.19 - .10 * side - v.co.z) / .07))
    cloth(shirt, sp_, .16, 15, 12, .003, (torso_c, proxy))
    collider(shirt, .003); shirt.hide_render = False
    cloth(collar, collar_pin, .25, 25, 30, .003, (shirt,))
else:
    hp = []                                    # seams, neckline and front hold; hood, back, waist and sleeves move
    for v, h_ in zip(shirt.data.vertices, hood):
        x, y, z = abs(v.co.x), v.co.y, v.co.z
        if x > .19: k = .35 + .65 * smooth((x - .33) / .04)                       # sleeve, firm again at the cuff
        else:
            k = 1 - .55 * smooth((1.19 - z) / .08) * smooth((y + .06) / .05)
            k = max(k, smooth((1.03 - z) / .035) * .9, smooth((x - .10) / .04) * smooth((z - 1.08) / .06))
            k = k * (1 - h_) + (.16 + .84 * smooth((z - 1.25) / .05)) * h_
        hp.append(max(.15, min(1, k)))
    cl_ = cloth(shirt, hp, .30, 15, 6, .003, (torso_c,), stiff=.6); cl_.settings.effector_weights.gravity = .25
    shirt.hide_render = False
cloth(tails, tails_pin, .15, 15, 3.0, .003, (hull,))
bpy.ops.object.effector_add(type="WIND", rotation=(math.radians(-90), 0, 0)); wind = bpy.context.object
wind.field.strength = 12; wind.field.noise = 0

# loop the walk so the cloth can warm up on earlier steps, keep the last full lap
allc = [c for l in rig.animation_data.action.layers for s in l.strips for cb in s.channelbags for c in cb.fcurves]
for c in allc: c.modifiers.new("CYCLES")
scene.frame_end = 3 * FRAMES + 1
rig.animation_data.action.update_tag(); rig.update_tag()      # make the cyclic modifiers take effect
solved = (proxy, tails, shirt) if OUTFIT else (proxy, shirt, collar, tails)
sims = {o.name: [] for o in solved}
off_ = [hair, body, shoes, socks, shorts, bow_ob, heels, skirt] + ([] if OUTFIT else [neck])
for o in off_: o.hide_viewport = True
for f in range(SIM0, 3 * FRAMES + 2):
    scene.frame_set(f); dg = bpy.context.evaluated_depsgraph_get()
    if f > 2 * FRAMES - XF:
        for o in solved:
            me = o.evaluated_get(dg).data; a = np.empty(len(me.vertices) * 3, np.float32)
            me.vertices.foreach_get("co", a); sims[o.name].append(a.reshape(-1, 3))
for o in off_: o.hide_viewport = False
for c in allc: c.modifiers.remove(c.modifiers[0])
scene.frame_end = FRAMES; scene.frame_set(1)
baked = {}
for n, fr in sims.items():
    out = []
    for f in range(FRAMES + 1):                # cross-fade the end of the lap into the previous lap
        k = smooth((f - (FRAMES - XF)) / XF)
        cur = fr[XF + f]                       # lead-in frame f - FRAMES sits at index f - FRAMES + XF
        out.append(cur if k == 0 else cur * (1 - k) + fr[f - FRAMES + XF] * k)
    baked[n] = np.array(out)
    ref = {"SkirtCloth": pv, "SailorCollar": cv}.get(n) if n in ("SkirtCloth", "SailorCollar") else None
    if ref: print("cloth", n, "hem travel mm", (np.ptp(baked[n][:, -20], axis=0) * 1000).round(1))
    print("cloth", n, "loop gap mm", round(float(np.abs(out[0] - out[-1]).max()) * 1000, 3),
          "max step mm", round(float(np.linalg.norm(np.diff(baked[n], axis=0), axis=2).max()) * 1000, 1))


def bake(o, frames):
    """Store per-frame vertex positions as absolute shape keys played back by eval_time."""
    for m in [m for m in o.modifiers if m.type in ("CLOTH", "ARMATURE", "COLLISION")]: o.modifiers.remove(m)
    o.shape_key_add(name="Basis")
    for i, a in enumerate(frames):
        o.shape_key_add(name=f"f{i + 1}", from_mix=False).data.foreach_set("co", a.astype(np.float32).reshape(-1))
    sk_ = o.data.shape_keys; sk_.use_relative = False
    for i, kb in enumerate(sk_.key_blocks): kb.interpolation = "KEY_LINEAR"
    for i in (0, len(frames) - 1):
        sk_.eval_time = sk_.key_blocks[i + 1].frame; sk_.keyframe_insert("eval_time", frame=i + 1)
    for c in curves(sk_):
        for k in c.keyframe_points: k.interpolation = "LINEAR"


# rebuild the knife pleats on top of the simulated surface, frame by frame
S_ = np.array(sw); ai, vi, dep = S_[:, 0], np.minimum(S_[:, 1], PY - 1.0001), S_[:, 2]
a0, v0 = ai.astype(int) % PX, vi.astype(int); fa, fv = (ai - ai.astype(int))[:, None], (vi - v0)[:, None]; a1 = (a0 + 1) % PX
pleat, local = [], None
def frames_(G_):
    du = np.roll(G_, -1, 1) - np.roll(G_, 1, 1); dv = np.gradient(G_, axis=0)
    nn = np.cross(dv, du); nn /= np.linalg.norm(nn, axis=2, keepdims=True); dv = dv / np.linalg.norm(dv, axis=2, keepdims=True)
    if (nn[0] * (G_[0] - G_[0].mean(0))).sum() < 0: nn = -nn
    return np.cross(nn, dv), dv, nn
for a in baked["SkirtCloth"]:
    G_ = a.reshape(PY, PX, 3)
    for _ in range(2): G_ = np.concatenate([G_[:1], (np.roll(G_[1:], 1, 1) + 2 * G_[1:] + np.roll(G_[1:], -1, 1)) / 4])
    du = np.roll(G_, -1, 1) - np.roll(G_, 1, 1); dv = np.gradient(G_, axis=0)
    nn = np.cross(dv, du); nn /= np.linalg.norm(nn, axis=2, keepdims=True)
    if (nn[0] * (G_[0] - G_[0].mean(0))).sum() < 0: nn = -nn
    bl = lambda A: (A[v0, a0] * (1 - fa) + A[v0, a1] * fa) * (1 - fv) + (A[v0 + 1, a0] * (1 - fa) + A[v0 + 1, a1] * fa) * fv
    if OUTFIT:
        fr_ = frames_(G_)
        if local is None:
            R0 = np.array([q[:] for q in pv]).reshape(PY, PX, 3); f0 = frames_(R0); d0 = np.array([q[:] for q in sv]) - bl(R0)
            local = [(d0 * bl(k)).sum(1, keepdims=True) for k in f0]
        pleat.append(bl(G_) + sum(l * bl(k) for l, k in zip(local, fr_)))
    else: pleat.append(bl(G_) + bl(nn) * dep[:, None])
bake(skirt, pleat); bake(tails, baked["BowTails"])
if not OUTFIT: bake(collar, baked["SailorCollar"]); bake(shirt, baked[shirt.name])
else:
    n_ = np.array(hood) > .8; T_ = baked[shirt.name][:, n_]; c_ = T_ - baked[shirt.name][:, np.array(hp) > .99].mean(1, keepdims=True)
    print("hood moves on its own by mm", (np.ptp(c_, axis=0).mean(0) * 1000).round(1)); bake(shirt, baked[shirt.name])


if not OUTFIT:
    # ---- sewn-in folds: drawn as ridge lines on a height map, applied as real displacement on the fine mesh
    FW, FH = 1536, 1024
    Z0, Z1, SL = .89, 1.27, .24                   # body part covers these heights; sleeves cover SL metres along the arm
    BR = .135                                     # average body radius, turns angles into metres
    def ridge(img, X, Y, pts, width, amp, wrap):
        """One soft fold: rounded crest, a shallow valley on either side, fading out at both ends."""
        P_ = np.array(pts); best = np.full(X.shape, 9.); tt = np.zeros(X.shape); L_ = len(P_) - 1
        for n_ in range(L_):
            a, b_ = P_[n_], P_[n_ + 1]; d = b_ - a
            dx = (X - a[0] + wrap / 2) % wrap - wrap / 2; dy = Y - a[1]
            t = np.clip((dx * d[0] + dy * d[1]) / (d @ d), 0, 1); q = np.hypot(dx - t * d[0], dy - t * d[1])
            m_ = q < best; best[m_] = q[m_]; tt[m_] = (n_ + t[m_]) / L_
        x_ = best / width; img += amp * np.sin(np.pi * np.clip(tt, 0, 1) ** .7) ** .7 * (1 - .9 * x_ ** 2) * np.exp(-x_ ** 2 * .9)
    def bend(p0, p1, sag, n=7):
        p0, p1 = np.array(p0, float), np.array(p1, float); d = p1 - p0; nn_ = np.array([-d[1], d[0]])
        return [p0 + d * t + nn_ * sag * math.sin(math.pi * t) for t in np.linspace(0, 1, n)]
    frng = np.random.default_rng(12)
    yy, xx = np.mgrid[0:FH, 0:FW]; BV = .6        # lower 60 % of the map = body, upper 35 % = sleeves
    Xb, Zb = (xx / FW - .5) * 2 * np.pi * BR, Z0 + yy / FH / BV * (Z1 - Z0); wb = 2 * np.pi * BR
    CZ = min(c[2] for c in cv)                    # folds start just under the collar
    still, swing = np.zeros((FH, FW)), np.zeros((FH, FW))
    for a in np.linspace(-2.6, 2.6, 8):          # long drapes hanging from the shoulder blades to the hem
        a += frng.normal(0, .10); x0 = a * BR; top = CZ - frng.uniform(.0, .07)
        ridge(still, Xb, Zb, bend((x0 * .93, top), (x0 * 1.02 + frng.normal(0, .010), Z0 - .06), frng.normal(0, .05)), frng.uniform(.015, .023), frng.uniform(.0030, .0052), wb)
    for sd in (-1, 1):                            # pull lines running from the armpits
        ap = sd * 1.42 * BR
        for k_, (dx, dz) in enumerate(((.085, -.050), (.062, -.115))):
            ridge(still, Xb, Zb, bend((ap - sd * .008, CZ + .012 - .012 * k_), (ap - sd * dx, CZ + .012 + dz), sd * .12), .0120, .0036 - .0006 * k_, wb)
        for k_ in range(2):                       # twist creases across the small of the back, one side per step
            z_ = .985 + .030 * k_
            ridge(swing, Xb, Zb, bend((sd * 1.25 * BR, z_ + .02), (sd * .18 * BR, z_ - .022), sd * .16), .014, sd * .0028, wb)
    hem = Zb - BLOUSE_HEM
    still += -.0011 * np.exp(-((hem - .017) / .0016) ** 2) + .0009 * (hem < .017)          # turned and stitched hem
    AR = .055; Xs = (xx / FW - .5) * 2 * np.pi * AR; Ss = (yy / FH - .63) / .35 * SL; ws = 2 * np.pi * AR
    slv = np.zeros((FH, FW)); cuff_ = edge - .026
    for k_ in range(15):                          # gathers above the cuff
        x0 = (k_ / 15 - .5) * ws + frng.normal(0, .003)
        ridge(slv, Xs, Ss, bend((x0, cuff_ + .010), (x0 + frng.normal(0, .006), cuff_ - frng.uniform(.030, .062)), frng.normal(0, .06)), .0062, frng.uniform(.0018, .0028), ws)
    for k_ in range(2):                           # soft creases crossing the sleeve from the underarm
        x0 = frng.uniform(-.5, .5) * ws
        ridge(slv, Xs, Ss, bend((x0, .035 + .012 * k_), (x0 + .085, .060 + .014 * k_), .18), .0120, .0022, ws)
    slv *= np.clip((cuff_ - Ss) / .004, 0, 1)
    slv += -.0010 * np.exp(-((Ss - cuff_) / .0018) ** 2)
    isb = yy / FH < BV
    still, swing = np.where(isb, still * np.clip((CZ + .03 - Zb) / .03, 0, 1), slv), np.where(isb, swing, 0)
    def height_tex(name, a):
        im = bpy.data.images.new(name, FW, FH, float_buffer=True, is_data=True); px = np.ones((FH, FW, 4), np.float32)
        px[..., :3] = np.clip(.5 + a / .02, 0, 1)[..., None]; im.pixels.foreach_set(px.reshape(-1)); im.pack()
        t = bpy.data.textures.new(name, "IMAGE"); t.image = im; t.extension = "EXTEND"; return t
    fuv = shirt.data.uv_layers.new(name="folds").data
    for p in shirt.data.polygons:
        c = shirt_rest[list(p.vertices)]; mid = c.mean(0); arm_ = abs(mid[0]) > .16 and mid[2] > 1.0
        us = []
        for q in c:
            if arm_:
                s_ = 1 if mid[0] > 0 else -1; rel = Vector((abs(q[0]), q[1], q[2])) - A_; al = rel.dot(ax_); off = rel - ax_ * al
                e1 = Vector((0, 1, 0)) - ax_ * ax_.y; e1.normalize(); e2 = ax_.cross(e1)
                us.append([math.atan2(off.dot(e2), off.dot(e1)) / 2 / math.pi + .5, .63 + max(0, min(1, al / SL)) * .35])
            else: us.append([math.atan2(q[0], q[1] + .045) / 2 / math.pi + .5, max(0, min(1, (q[2] - Z0) / (Z1 - Z0))) * BV * .998])
        if max(u[0] for u in us) - min(u[0] for u in us) > .5:                              # seam at the centre front
            for u in us: u[0] += 1 if u[0] < .5 else 0
            for u in us: u[0] = min(u[0], 1)
        for li, u in zip(p.loop_indices, us): fuv[li].uv = u
    add_sub(shirt, 3)
    for nm, a in (("FoldsStill", still), ("FoldsSwing", swing)):
        m = shirt.modifiers.new(nm, "DISPLACE"); m.texture = height_tex(nm, a); m.texture_coords = "UV"; m.uv_layer = "folds"
        m.mid_level = .5; m.strength = .02
    for f in range(0, FRAMES + 1, 2):             # creases travel from side to side as the hips and shoulders twist
        m.strength = .02 * math.sin(2 * math.pi * f / (2 * STEP_FRAMES)); m.keyframe_insert("strength", frame=f + 1)
    add_solid(shirt, .0016)
    add_solid(collar, .003); add_sub(collar, 1)
else: add_sub(shirt, 1)
add_solid(tails, .0012); add_sub(tails, 1)
for o in (proxy, legs_c, sock_c, torso_c, hull, wind): bpy.data.objects.remove(o)
for g in [g for g in bpy.data.collections if g.name.endswith("_hits")]: bpy.data.collections.remove(g)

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
    for j, (x, y) in enumerate(((-1.85, .2), (1.85, 2.0), (-1.85, 3.05), (1.85, 4.85))):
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
    light("Rim_Cyan", "AREA", 85, (.42, .86, 1), (2.3, -1.5, 2.3), (0, 0, 1.0), .6)
    light("Rim_Pink", "AREA", 26, (1, .70, .80), (-2.2, -1.6, 2.2), (0, 0, 1.0), .7)
    light("Hair_Top", "AREA", 22, (1, .95, .92), (0, .9, 2.9), (0, 0, 1.3), .7)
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
    cam.location = (.50 * math.sin(a) + .006 * math.sin(st), 4.60 - 1.87 * push, 1.38 + .06 * push + .005 * math.cos(2 * st))
    look.location = (0, -.03, .76 + .46 * push + .003 * math.cos(2 * st + 1))
    cam.data.dof.focus_distance = (cam.location - look.location).length - .06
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
