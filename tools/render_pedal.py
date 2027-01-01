"""Optional 3D art bake of the pedal: blender -b -P tools/render_pedal.py [-- --draft] [-- --dry]"""
import json
import math
import sys
from pathlib import Path

import bpy
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import face_geom as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
DRY = "--dry" in ARGS
OUT = TOOLS / "chassis"
OUT.mkdir(exist_ok=True)
SW, SH = 1280, 628

TILT = math.radians(19.0)
DIST = 23.7
LENS = 70.0
SHX = -0.0316
SHY = 0.0
CAMX = 3.75

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.samples = 24 if DRAFT else 160
scene.cycles.use_denoising = True
prefs = bpy.context.preferences.addons["cycles"].preferences
for backend in ("OPTIX", "CUDA", "HIP", "METAL"):
    try:
        prefs.compute_device_type = backend
        prefs.refresh_devices()
        if any(dev.type == backend for dev in prefs.devices):
            for dev in prefs.devices:
                dev.use = dev.type == backend
            scene.cycles.device = "GPU"
            break
    except (TypeError, RuntimeError):
        continue
scene.render.resolution_x, scene.render.resolution_y = SW, SH
scene.render.resolution_percentage = 100
scene.render.film_transparent = True
scene.render.image_settings.color_mode = "RGBA"
scene.world = bpy.data.worlds.new("Soft studio")
scene.world.use_nodes = True
scene.world.node_tree.nodes["Background"].inputs[0].default_value = (0.42, 0.42, 0.44, 1)
scene.world.node_tree.nodes["Background"].inputs[1].default_value = 0.35
scene.view_settings.view_transform = "Standard"
scene.view_settings.look = "None"


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def material(name, color, metal=0.0, rough=0.4, coat=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.06
    return m


ENAMEL = srgb(G.ENAMEL)
chrome = material("Chrome", (0.86, 0.85, 0.82), 1.0, 0.09)
nickel = material("Satin nickel", (0.62, 0.61, 0.58), 1.0, 0.30)
knob_side = material("Gloss black", (0.008, 0.008, 0.009), 0.0, 0.17, 0.7)
knob_top = material("Matte black top", (0.012, 0.012, 0.013), 0.0, 0.46, 0.15)
white_knob = material("White knob", srgb(G.PALE), 0.0, 0.30, 0.6)
rubber = material("Black plastic", (0.012, 0.012, 0.012), 0.0, 0.45)
red_glass = material("Orange-Red LED", srgb(G.LED_COL), 0.0, 0.08, 0.9)

powder = material("Powder coat", ENAMEL, 0.0, 0.30, 0.55)
nt = powder.node_tree
bsdf = nt.nodes["Principled BSDF"]
tc = nt.nodes.new("ShaderNodeTexCoord")
mp = nt.nodes.new("ShaderNodeMapping")
mp.inputs["Location"].default_value = (0.5, 0.5, 0)
mp.inputs["Scale"].default_value = (1.0 / G.PED_W, 1.0 / G.PED_L, 1)
tex = nt.nodes.new("ShaderNodeTexImage")
tex.image = bpy.data.images.load(str(OUT / G.FACES[0][0]))
tex.extension = "EXTEND"
tex.interpolation = "Cubic"
geo = nt.nodes.new("ShaderNodeNewGeometry")
sep = nt.nodes.new("ShaderNodeSeparateXYZ")
rng_ = nt.nodes.new("ShaderNodeMapRange")
rng_.inputs["From Min"].default_value = 0.55
rng_.inputs["From Max"].default_value = 0.90
mixn = nt.nodes.new("ShaderNodeMix")
mixn.data_type = "RGBA"
mixn.inputs["A"].default_value = (*ENAMEL, 1)
nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
nt.links.new(mp.outputs["Vector"], tex.inputs["Vector"])
nt.links.new(geo.outputs["Normal"], sep.inputs["Vector"])
nt.links.new(sep.outputs["Z"], rng_.inputs["Value"])
nt.links.new(rng_.outputs["Result"], mixn.inputs["Factor"])
nt.links.new(tex.outputs["Color"], mixn.inputs["B"])
nt.links.new(mixn.outputs["Result"], bsdf.inputs["Base Color"])


def finish(obj, name, mat, bevel=0.0, segments=4):
    obj.name = name
    obj.data.materials.append(mat)
    if bevel:
        mod = obj.modifiers.new("Rolled edge", "BEVEL")
        mod.width = bevel
        mod.segments = segments
        normal = obj.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return obj


def box(name, loc, dims, mat, bevel=0.035, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def cyl(name, loc, r, h, mat, rot=(0, 0, 0), bevel=0.012, n=96):
    bpy.ops.mesh.primitive_cylinder_add(vertices=n, radius=r, depth=h, location=loc, rotation=rot)
    o = bpy.context.object
    for f in o.data.polygons:
        f.use_smooth = len(f.vertices) == 4
    return finish(o, name, mat, bevel)


def black_knob(x, y, z0, R, h):
    cyl("Knob foot", (x, y, z0 + 0.03), R, 0.06, knob_side, bevel=0.018)
    cyl("Knob body", (x, y, z0 + 0.04 + (h - 0.04) / 2), R * 0.93, h - 0.04, knob_side, bevel=0.055)
    cyl("Knob top", (x, y, z0 + h + 0.001), R * 0.80, 0.006, knob_top, bevel=0.002)
    return z0 + h + 0.005


def pale_knob(x, y, z0, R, h):
    cyl("Selector foot", (x, y, z0 + 0.025), R, 0.05, white_knob, bevel=0.016)
    cyl("Selector body", (x, y, z0 + 0.03 + (h - 0.03) / 2), R * 0.92, h - 0.03, white_knob, bevel=0.075)
    return z0 + h


def stomp(x, y, z0):
    cyl("Switch washer", (x, y, z0 + 0.010), 0.38, 0.020, nickel, bevel=0.004)
    o = cyl("Switch nut", (x, y, z0 + 0.060), 0.37, 0.080, chrome, bevel=0.014, n=6)
    o.rotation_euler = (0, 0, math.radians(23))
    cyl("Switch collar", (x, y, z0 + 0.135), 0.27, 0.070, chrome, bevel=0.026)
    cyl("Switch bushing", (x, y, z0 + 0.19), 0.19, 0.06, chrome, bevel=0.010)
    cyl("Switch plunger", (x, y, z0 + 0.33), 0.165, 0.20, nickel, bevel=0.045)
    return z0 + 0.43


def area(name, loc, power, color, size, height, aim=(0, 0, 1.0)):
    bpy.ops.object.light_add(type="AREA", location=loc)
    ob = bpy.context.object
    ob.name = name
    ob.rotation_euler = (Vector(aim) - ob.location).to_track_quat("-Z", "Y").to_euler()
    ob.data.energy = power
    ob.data.color = color
    ob.data.shape = "RECTANGLE"
    ob.data.size = size
    ob.data.size_y = height


area("Key softbox", (-7.5, 4.0, 12), 1250, (1.0, 0.97, 0.92), 9, 7)
area("Front fill", (1.5, -11, 7.0), 340, (1.0, 0.98, 0.95), 10, 3)
area("Right edge", (9, 1, 5.5), 360, (0.86, 0.92, 1.0), 4, 6)
area("Back strip", (0, 11, 7.0), 320, (1.0, 0.92, 0.82), 10, 1.2)

desk_mat = material("Desk bounce", srgb((118, 82, 54)), 0.0, 0.56)
H = G.PED_H
bpy.ops.mesh.primitive_plane_add(size=80, location=(0, 0, 0))
catcher = bpy.context.object
catcher.name = "Desk"
catcher.data.materials.append(desk_mat)
catcher.is_shadow_catcher = True

box("Die-cast box", (0, 0, H / 2), (G.PED_W, G.PED_L, H), powder, 0.13, 14)
box("Base plate", (0, 0, 0.012), (G.PED_W - 0.04, G.PED_L - 0.04, 0.05), rubber, 0.01)

anchors = {}
for name, (u, v, r_, h_, kind) in G.KNOBS.items():
    x, y = G.model_xy(u, v)
    R = r_ * G.UNIT
    cyl("Pot nut " + name, (x, y, H + 0.012), R * 1.02, 0.012, nickel, bevel=0.003)
    zt = (black_knob if kind == "black" else pale_knob)(x, y, H + 0.018, R, h_)
    anchors[name] = dict(c=(x, y, zt), ex=(x + R * 0.80, y, zt), ey=(x, y + R * 0.80, zt), ez=(x, y, zt - R * 0.80))

lx, ly = G.model_xy(*G.LED)
lr = G.LED_R * G.UNIT
cyl("LED bezel", (lx, ly, H + 0.010), lr * 1.45, 0.020, chrome, bevel=0.006)
bpy.ops.mesh.primitive_uv_sphere_add(radius=lr, location=(lx, ly, H + 0.016), segments=48, ring_count=24)
o = finish(bpy.context.object, "LED", red_glass)
for f in o.data.polygons:
    f.use_smooth = True

stomps = {}
for name, (u, v) in G.STOMPS.items():
    fx, fy = G.model_xy(u, v)
    stomps[name] = (fx, fy, stomp(fx, fy, H))

for side, vs in ((-1, G.JACKS_LEFT), (1, G.JACKS_RIGHT)):
    for v in vs:
        jy = G.model_xy(0, v)[1]
        jx = side * G.PED_W / 2
        rot = (0, side * math.pi / 2, 0)
        cyl("Jack washer", (jx + side * 0.008, jy, 0.76), 0.25, 0.016, nickel, rot, bevel=0.004)
        cyl("Jack nut", (jx + side * 0.045, jy, 0.76), 0.22, 0.060, rubber, rot, bevel=0.012, n=6)
        cyl("Jack sleeve", (jx + side * 0.10, jy, 0.76), 0.15, 0.06, nickel, rot, bevel=0.012)
        cyl("Jack bore", (jx + side * 0.132, jy, 0.76), 0.095, 0.004, rubber, rot, bevel=0)

target = Vector((CAMX, 0.0, H * 0.55))
bpy.ops.object.camera_add(location=target + Vector((0, -math.sin(TILT) * DIST, math.cos(TILT) * DIST)))
cam = bpy.context.object
cam.rotation_euler = (target - cam.location).to_track_quat("-Z", "Y").to_euler()
cam.data.type = "PERSP"
cam.data.lens = LENS
cam.data.shift_x = SHX
cam.data.shift_y = SHY
scene.camera = cam
bpy.context.view_layer.update()


def pixel(pos):
    v = world_to_camera_view(scene, cam, Vector(pos))
    return [round(SW * v.x, 2), round(SH * (1 - v.y), 2)]


def face_px(u, v, z=H):
    return pixel((*G.model_xy(u, v), z))


layout = {"knobs": {k: {n: pixel(p) for n, p in d.items()} for k, d in anchors.items()}}
layout["led"] = dict(c=pixel((lx, ly, H + 0.016 + lr * 0.5)), ex=pixel((lx + lr, ly, H + 0.03)))
layout["stomps"] = {k: pixel(p) for k, p in stomps.items()}
layout["pips"] = [face_px(u, v) for u, v in G.PIPS]
corners = [pixel((sx * G.PED_W / 2, sy * G.PED_L / 2, z)) for sx in (-1, 1) for sy in (-1, 1) for z in (0, H)]
layout["box"] = [min(c[0] for c in corners), min(c[1] for c in corners), max(c[0] for c in corners), max(c[1] for c in corners)]
print("BOX", layout["box"])
if DRY:
    sys.exit(0)
(OUT / "anchors.json").write_text(json.dumps(layout, indent=1) + "\n")
for face, out in G.FACES:
    tex.image = bpy.data.images.load(str(OUT / face), check_existing=False)
    scene.render.filepath = str(OUT / (out.replace(".png", "_draft.png") if DRAFT else out))
    bpy.ops.render.render(write_still=True)
