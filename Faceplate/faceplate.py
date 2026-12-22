"""Builds and renders the converter's front panel in Blender.

    pip install bpy numpy pillow
    python3 faceplate.py --out ../Assets [--width 3600] [--samples 96] [--blend panel.blend]

Everything is modelled in millimetres. Positions were measured from the maker's straight-on
photograph; x runs right from the panel's left edge and y runs down from its top edge.
Writes faceplate_off.png, faceplate_on.png (the same panel with every lamp lit) and layout.json.
"""
import argparse
import json
import math
import os
import tempfile

import bpy
import numpy as np
from bpy_extras.object_utils import world_to_camera_view
from mathutils import Vector
from PIL import Image, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
W, H = 482.6, 43.7
MARGIN_X, MARGIN_Y = 3.0, 2.0

INPUT_X = [65, 75, 85, 100, 110, 125, 135]
RATE_Y = [10.5, 16.2, 21.95, 27.65, 33.4]
SCREWS = [(x, y) for x in (31.1, 171.8, 312.4, 451.7) for y in (11.9, 31.6)]
SLOTS = [(x, y) for x in (8.65, W - 8.65) for y in (5.8, 37.8)]
BUTTON_X = [370.6, 390.1, 409.6, 429.1]
BUTTON_Y = 27.5
LED_Y = 28.95
SELECT = (50.0, 30.2)


def loc(x, y, z=0.0):
    return Vector((x - W / 2, H / 2 - y, z))


# ---------------------------------------------------------------- materials
def material(name, colour, rough=0.5, metal=0.0, emit=None, strength=0.0, bump=None, coat=0.0, specular=0.5):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    b = nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*colour, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    b.inputs["Coat Weight"].default_value = coat
    b.inputs["Specular IOR Level"].default_value = specular
    if emit:
        b.inputs["Emission Color"].default_value = (*emit, 1)
        b.inputs["Emission Strength"].default_value = strength
    if bump:
        scale, height, tint = bump
        noise = nodes.new("ShaderNodeTexNoise")
        coords = nodes.new("ShaderNodeTexCoord")
        links.new(coords.outputs["Object"], noise.inputs["Vector"])
        noise.inputs["Scale"].default_value = scale
        noise.inputs["Detail"].default_value = 3
        node = nodes.new("ShaderNodeBump")
        node.inputs["Strength"].default_value = 0.35
        node.inputs["Distance"].default_value = height
        links.new(noise.outputs["Fac"], node.inputs["Height"])
        links.new(node.outputs["Normal"], b.inputs["Normal"])
        ramp = nodes.new("ShaderNodeValToRGB")
        ramp.color_ramp.elements[0].position, ramp.color_ramp.elements[1].position = 0.3, 0.7
        ramp.color_ramp.elements[0].color = (*[c * (1 - tint) for c in colour], 1)
        ramp.color_ramp.elements[1].color = (*[c * (1 + tint) for c in colour], 1)
        links.new(noise.outputs["Fac"], ramp.inputs["Fac"])
        links.new(ramp.outputs["Color"], b.inputs["Base Color"])
    return m


# ---------------------------------------------------------------- geometry
def add(obj, mat):
    bpy.context.collection.objects.link(obj)
    if mat:
        obj.data.materials.append(mat)
    return obj


def mesh(name, verts, faces, mat, smooth=False):
    me = bpy.data.meshes.new(name)
    me.from_pydata([tuple(v) for v in verts], [], faces)
    me.update()
    if smooth:
        me.shade_smooth()
    return add(bpy.data.objects.new(name, me), mat)


def rounded(w, h, r, n=10):
    pts = []
    for cx, cy, a0 in ((w / 2 - r, h / 2 - r, 0), (-w / 2 + r, h / 2 - r, 90), (-w / 2 + r, -h / 2 + r, 180), (w / 2 - r, -h / 2 + r, 270)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def plate(name, outline, holes, z0, z1, bevel, mat):
    """Solid plate from z0 to z1 with holes. Curves handle the holes without booleans."""
    cu = bpy.data.curves.new(name, "CURVE")
    cu.dimensions, cu.fill_mode = "2D", "BOTH"
    cu.extrude = (z1 - z0) / 2 - bevel
    cu.bevel_depth, cu.bevel_resolution, cu.offset = bevel, 3, -bevel
    for ring in [outline] + holes:
        sp = cu.splines.new("POLY")
        sp.points.add(len(ring) - 1)
        for p, (x, y) in zip(sp.points, ring):
            p.co = (x, y, 0, 1)
        sp.use_cyclic_u = True
    ob = add(bpy.data.objects.new(name, cu), mat)
    ob.location.z = (z0 + z1) / 2
    return ob


def lathe(name, profile, centre, mat, n=72):
    """Surface of revolution from (radius, z) pairs, starting on the axis."""
    c = loc(*centre)
    verts, faces = [(c.x, c.y, profile[0][1])], []
    for r, z in profile[1:]:
        verts += [(c.x + r * math.cos(2 * math.pi * i / n), c.y + r * math.sin(2 * math.pi * i / n), z) for i in range(n)]
    faces += [(0, 1 + i, 1 + (i + 1) % n) for i in range(n)]
    for k in range(len(profile) - 2):
        a, b = 1 + k * n, 1 + (k + 1) * n
        faces += [(a + i, b + i, b + (i + 1) % n, a + (i + 1) % n) for i in range(n)]
    ob = mesh(name, verts, faces, mat, True)
    ob.modifiers.new("edges", "EDGE_SPLIT").split_angle = math.radians(40)
    return ob


def stroke(name, pts, width, mat, closed=False, z=0.02):
    """Flat printed line through panel points, mitred at the corners."""
    p = [np.array(q, float) for q in pts]
    n = len(p)
    verts, faces = [], []
    for i in range(n):
        a = p[i] - p[i - 1] if (closed or i > 0) else p[1] - p[0]
        b = p[(i + 1) % n] - p[i] if (closed or i < n - 1) else a
        a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
        t = (a + b) / np.linalg.norm(a + b)
        m = np.array([-t[1], t[0]]) * width / 2 / max(0.3, float(np.dot(t, a)))
        verts += [loc(*(p[i] + m), z), loc(*(p[i] - m), z)]
    for i in range(n if closed else n - 1):
        j = (i + 1) % n
        faces.append((2 * i, 2 * j, 2 * j + 1, 2 * i + 1))
    return mesh(name, verts, faces, mat)


def box(x0, y0, x1, y1, r, width, mat):
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    stroke("box", [(cx + x, cy + y) for x, y in rounded(x1 - x0, y1 - y0, r)], width, mat, closed=True)


FONTS = {}


def text(body, x, y, cap, width, mat, font="NimbusSans-Bold.otf", align="c", z=0.02, outline=0.0, shear=0.0, weight=None):
    """Printed text. y is the centre of the capitals, cap their height, width the printed width."""
    if weight is None:
        weight = 0.0 if outline else 0.13               # the original legends are a heavier cut
    if font not in FONTS:
        FONTS[font] = bpy.data.fonts.load(os.path.join(HERE, "fonts", font))

    def bounds(s):
        cu = bpy.data.curves.new("t", "FONT")
        cu.body, cu.font, cu.size, cu.shear, cu.offset = s, FONTS[font], 10, shear, weight
        ob = add(bpy.data.objects.new("t", cu), None)
        bpy.context.view_layer.update()
        me = bpy.data.meshes.new_from_object(ob.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        v = np.array([w.co[:] for w in me.vertices])
        bpy.data.meshes.remove(me)
        return ob, v.min(0), v.max(0)

    probe, _, top = bounds("H")
    bpy.data.objects.remove(probe)
    ob, lo, hi = bounds(body)
    sy = cap / top[1]
    sx = width / (hi[0] - lo[0])
    left = {"c": x - width / 2, "l": x, "r": x - width}[align]
    ob.scale = (sx, sy, 1)
    ob.location = loc(left, y + cap / 2, z) - Vector((lo[0] * sx, 0, 0))
    if outline:
        ob.data.fill_mode = "NONE"
        ob.data.bevel_depth = outline / 2 / sy
        ob.scale.z = 0.05
    ob.data.materials.append(mat)
    return ob


# ---------------------------------------------------------------- the panel
def build():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    paint = material("paint", (0.108, 0.140, 0.172), 0.55, bump=(2.6, 0.05, 0.10))
    white = material("white ink", (0.95, 0.96, 0.97), 0.6)
    silver = material("silver ink", (0.55, 0.61, 0.64), 0.6)
    red = material("red ink", (0.72, 0.06, 0.03), 0.6)
    black = material("black plastic", (0.007, 0.007, 0.008), 0.5, bump=(3.5, 0.02, 0.1), specular=0.22)
    cap = material("key cap", (0.009, 0.009, 0.010), 0.42, specular=0.25)
    screw = material("black screw", (0.016, 0.015, 0.014), 0.42, 0.4, specular=0.35)
    deep = material("shadow", (0.002, 0.002, 0.002), 1.0, specular=0.0)
    lamps = {}

    def circle(x, y, r, n=48):
        c = loc(x, y)
        return [(c.x + r * math.cos(2 * math.pi * i / n), c.y + r * math.sin(2 * math.pi * i / n)) for i in range(n)]

    holes = []
    for x, y in SLOTS:
        c = loc(x, y)
        holes.append([(c.x + a, c.y + b) for a, b in rounded(9.9, 7.3, 3.4)])
    leds = [("input%d" % (i + 1), x, LED_Y, "green") for i, x in enumerate(INPUT_X)]
    leds += [(n, 162.3, y, c) for n, y, c in zip(("48k", "44k1", "32k", "x2", "master"), RATE_Y, ("green",) * 3 + ("amber",) * 2)]
    holes += [circle(x, y, 1.22) for _, x, y, _ in leds]
    holes.append(circle(*SELECT, 3.85))
    plate("panel", rounded(W, H, 1.0), holes, -3.0, 0.0, 0.25, paint)
    mesh("inside", [loc(-20, -20, -7), loc(W + 20, -20, -7), loc(W + 20, H + 20, -7), loc(-20, H + 20, -7)], [(0, 1, 2, 3)], deep)

    # Lamps
    glass = {"green": ((0.004, 0.055, 0.032), (0.26, 1.0, 0.02)), "amber": ((0.16, 0.115, 0.018), (1.0, 0.30, 0.0))}
    for name, x, y, colour in leds:
        body, glow = glass[colour]
        lamps[name] = (material("lamp " + name, body, 0.22, emit=glow), (x, y, 0.2), 2.75)
        lathe(name, [(0, 0.45), (0.5, 0.36), (0.9, 0.12), (1.14, -0.35), (1.14, -3)], (x, y), lamps[name][0], 40)

    # Source selector
    lathe("selector", [(0, 2.9), (2.0, 2.93), (2.75, 3.0), (3.05, 2.9), (3.2, 2.6), (3.25, -3)], SELECT, cap)

    # Panel screws: countersunk, cross recess
    for i, (x, y) in enumerate(SCREWS):
        lathe("screw", [(0, 0.40), (0.55, 0.38), (1.6, 0.30), (2.55, 0.12), (2.9, -0.1), (2.9, -0.6)], (x, y), screw)
        turn = (0.35, 0.05, 0.2, 0.75, 0.1, 0.55, 0.3, 0.0)[i]
        c = loc(x, y, 0.45)
        for k in (0, 1):
            a = turn + k * math.pi / 2
            u, v = Vector((math.cos(a), math.sin(a), 0)), Vector((-math.sin(a), math.cos(a), 0))
            mesh("cross", [c + u * s * 1.5 + v * t * 0.42 for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1))], [(0, 1, 2, 3)], deep)

    # Illuminated keys
    for name, x, label, ink, width in zip(("mute", "inv", "dre", "set"), BUTTON_X, ("MUTE", "INV", "DRE", "SET"),
                                          (white, white, white, red), (9.1, 5.3, 6.3, 6.5)):
        c = loc(x, BUTTON_Y)
        shift = lambda pts, dy=0.0: [(c.x + a, c.y + b + dy) for a, b in pts]
        plate("bezel", shift(rounded(19.35, 15.8, 0.35, 4)), [shift(rounded(12.7, 13.1, 0.4, 4), -0.35)], 0.0, 3.2, 0.25, black)
        mesh("well", [(c.x + a, c.y + b, 0.05) for a, b in ((-6.4, -7), (6.4, -7), (6.4, 6.4), (-6.4, 6.4))], [(0, 1, 2, 3)], deep)
        notch = [(-5.6, -6.2), (5.6, -6.2), (5.6, 5.4), (2.62, 5.4), (2.62, 3.35), (-2.62, 3.35), (-2.62, 5.4), (-5.6, 5.4)]
        plate("cap", shift(notch), [], 0.2, 4.6, 0.3, cap)
        lamps[name] = (material("lamp " + name, (0.006, 0.09, 0.045), 0.3, emit=(0.005, 1.0, 0.03)), (x, BUTTON_Y - 4.75, 4.3), 5.0)
        plate("window", shift([(-2.45, 3.5), (2.45, 3.5), (2.45, 5.75), (-2.45, 5.75)]), [], 0.3, 4.35, 0.12, lamps[name][0])
        text(label, x, 28.8, 3.15, width, ink, "BarlowCondensed-Medium.ttf", z=4.63)

    # Printed legends: input section
    box(36.9, 12.45, 143.6, 41.9, 1.7, 0.48, white)
    text("DI Source", 90.2, 14.75, 2.0, 13.1, white)
    text("AES3", 74.95, 21.4, 2.0, 7.1, white)
    stroke("rule", [(64.75, 21.35), (70.45, 21.35)], 0.36, white)
    stroke("rule", [(79.35, 21.35), (85.05, 21.35)], 0.36, white)
    text("OPT", 99.95, 21.4, 2.0, 5.5, white)
    text("RCA", 110.0, 21.4, 2.0, 5.8, white)
    text("BNC / SDIF", 130.1, 21.4, 2.0, 15.0, white)
    for i, (x, level) in enumerate(zip(INPUT_X, ("\u22124", "\u22122", "\u22121", "+12", "+18", "+22", "+28"))):
        text("DI%d" % (i + 1), x - 0.1, 25.0, 2.0, 4.0 if i == 0 else 4.35, white)
        text(level, x - 0.1, 33.4, 1.8, 3.3 if i < 3 else 4.8, red)

    # Rate section
    box(145.1, 1.85, 165.6, 41.9, 1.7, 0.48, white)
    text("Rate", 155.2, 4.3, 2.0, 6.1, white)
    for label, y, width in zip(("48kHz", "44.1kHz", "32kHz", "x2", "Master"), RATE_Y, (8.1, 10.5, 8.1, 3.0, 9.3)):
        text(label, 159.0, y + 0.1, 2.0, width, white, align="r")

    # Centre emblem: original artwork in the footprint of the maker's mark. Samples become a wave.
    text("Reference", 256.1, 32.0, 19.0, 85.6, silver, "NimbusSans-Regular.otf", shear=0.42, weight=0.12)
    x0, x1, mid, amp = 216.5, 299.0, 11.3, 8.2
    wave = lambda x: mid - amp * math.sin(2 * math.pi * (x - x0) / (x1 - x0) * 1.5)
    steps, count, joint = [], 14, 0.55
    for i in range(int(count * joint)):
        a, b = x0 + (x1 - x0) * i / count, x0 + (x1 - x0) * (i + 1) / count
        steps += [(a, wave(a)), (b, wave(a))]
    end = steps[-1][0]
    steps.append((end, wave(end)))
    steps += [(end + (x1 - end) * i / 60, wave(end + (x1 - end) * i / 60)) for i in range(1, 61)]
    stroke("samples to wave", steps, 0.75, silver)

    # Model name
    text("Dream", 332.4, 9.5, 6.4, 27.7, white, "NimbusSans-BoldItalic.otf", align="l", shear=0.12)
    text("DA-2", 363.3, 9.5, 6.3, 21.4, white, "NimbusSans-BoldItalic.otf", align="l", outline=0.42, shear=0.12)
    text("Dynamic Range Enhanced", 390.1, 7.6, 2.3, 39.7, white, "NimbusSans-BoldItalic.otf", align="l", shear=0.1)
    text("D/A converter", 390.1, 11.6, 2.3, 21.5, white, "NimbusSans-BoldItalic.otf", align="l", shear=0.1)

    # Secondary functions of the keys
    for label, x, y, width in (("Inputs", 369.2, 38.4, 8.4), ("Level", 388.5, 38.4, 6.9), ("Master", 407.9, 38.4, 8.9), ("Split96", 388.5, 41.4, 9.0)):
        text(label, x, y, 1.75, width, red)
    for pts in ([(374.3, 38.4), (384.2, 38.4)], [(392.8, 38.4), (402.6, 38.4)], [(413.2, 38.4), (427.4, 38.4), (427.4, 35.9)],
                [(369.0, 40.0), (369.0, 41.4), (383.0, 41.4)]):
        stroke("rule", pts, 0.28, red)
    return lamps


# ---------------------------------------------------------------- light, camera, render
def light(name, centre, size, target, strength, colour=(1, 1, 1)):
    ob = mesh(name, [(-size[0] / 2, -size[1] / 2, 0), (size[0] / 2, -size[1] / 2, 0), (size[0] / 2, size[1] / 2, 0), (-size[0] / 2, size[1] / 2, 0)],
              [(0, 1, 2, 3)], material(name, (0, 0, 0), emit=colour, strength=strength))
    ob.location = centre
    ob.rotation_euler = (Vector(target) - Vector(centre)).to_track_quat("Z", "Y").to_euler()
    ob.visible_camera = False
    return ob


def studio(width, samples):
    sc = bpy.context.scene
    light("key", (-90, 330, 420), (560, 170), (0, 0, 0), 8.6, (1.0, 0.985, 0.96))
    light("fill", (240, -260, 520), (420, 160), (40, 0, 0), 2.2, (0.93, 0.96, 1.0))
    light("strip", (-430, 60, 260), (60, 260), (-100, 0, 0), 5.0)
    sc.world = bpy.data.worlds.new("world")
    sc.world.use_nodes = True
    sc.world.node_tree.nodes["Background"].inputs[0].default_value = (0.75, 0.8, 0.85, 1)
    sc.world.node_tree.nodes["Background"].inputs[1].default_value = 0.36

    cam = bpy.data.cameras.new("camera")
    distance = 1500.0
    cam.sensor_width = 36
    cam.lens = 36 * distance / (W + 2 * MARGIN_X)
    cam.clip_end = 5000
    ob = add(bpy.data.objects.new("camera", cam), None)
    ob.location = (0, 0, distance)
    sc.camera = ob

    r = sc.render
    r.engine = "CYCLES"
    r.resolution_x = width
    r.resolution_y = 2 * round(width * (H + 2 * MARGIN_Y) / (W + 2 * MARGIN_X) / 2)
    r.image_settings.file_format = "PNG"
    r.image_settings.color_mode = "RGB"
    sc.view_settings.view_transform = "Standard"
    sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 5
    sc.cycles.seed = 1
    return sc


def render(path):
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    return np.asarray(Image.open(path).convert("RGB")).copy()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--width", type=int, default=3600)
    ap.add_argument("--samples", type=int, default=96)
    ap.add_argument("--blend")
    args = ap.parse_args()

    lamps = build()
    sc = studio(args.width, args.samples)
    rw, rh = sc.render.resolution_x, sc.render.resolution_y
    os.makedirs(args.out, exist_ok=True)
    if args.blend:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(args.blend))

    off = render(os.path.join(os.path.abspath(args.out), "faceplate_off.png"))
    on = off.copy()
    layout = {"width": rw, "height": rh, "lamps": {}}
    scale = rw / (W + 2 * MARGIN_X)
    strengths = {"mute": 2.0, "inv": 2.0, "dre": 2.0, "set": 2.0, "x2": 1.7, "master": 1.7}
    sc.render.use_border, sc.render.use_crop_to_border = True, True
    with tempfile.TemporaryDirectory() as tmp:
        for name, (mat, centre, reach) in lamps.items():
            emission = mat.node_tree.nodes["Principled BSDF"].inputs["Emission Strength"]
            emission.default_value = strengths.get(name, 2.6)
            p = world_to_camera_view(sc, sc.camera, loc(*centre))
            cx, cy, half = p.x * rw, (1 - p.y) * rh, int(reach * scale)
            x0, y0 = int(cx) - half, int(cy) - half
            x1, y1 = x0 + 2 * half, y0 + 2 * half
            sc.render.border_min_x, sc.render.border_max_x = x0 / rw, x1 / rw
            sc.render.border_min_y, sc.render.border_max_y = 1 - y1 / rh, 1 - y0 / rh
            tile = render(os.path.join(tmp, "lamp.png"))
            emission.default_value = 0.0
            th, tw = tile.shape[:2]
            # Fade each tile into the dark panel so that its edge cannot show
            gy, gx = np.mgrid[0:th, 0:tw]
            d = np.hypot((gx - tw / 2) / (tw / 2), (gy - th / 2) / (th / 2))
            mask = np.clip((1.0 - d) / 0.25, 0, 1)[..., None]
            base = on[y0:y0 + th, x0:x0 + tw].astype(float)
            # Lens glow around the lamp, as a camera or an eye sees it
            glow = Image.fromarray(np.clip(tile - base, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.9 * scale))
            tile = np.clip(tile + 0.55 * np.asarray(glow, float), 0, 255)
            on[y0:y0 + th, x0:x0 + tw] = np.round(base + mask * (tile - base)).astype(np.uint8)
            layout["lamps"][name] = [x0, y0, tw, th]
    Image.fromarray(on).save(os.path.join(args.out, "faceplate_on.png"))
    with open(os.path.join(args.out, "layout.json"), "w") as f:
        json.dump(layout, f, indent=1)


main()
