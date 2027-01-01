"""The 3D bake (optional: its results are checked in under tools/chassis/, the normal build never needs Blender).

    python tools/make_skin.py build/params.json build/scratch/skins --layout      what stands where
    python tools/face_paint.py                                                    the prints -> build/3d/
    blender -b -P tools/render_pedal.py [-- --draft] [pedal deck codec dips]      the pictures -> build/3d/
    python tools/pack_plates.py                                                   build/3d/ -> tools/chassis/

(Blender 5.x.) Four objects lie on the desk: the pedal (the family's camera tilt, 15 degrees), the plum deck of hidden options,
and the CODEC and DIPS panels (same tilt and size, no perspective). Each is rendered without its moving parts ("base") and
once per position with all of them ("0" left / off, "1" middle, "2" right / on), at twice the screen size, on a
transparent film that carries the shadow on the desk. tools/chassis/desk.png is the desk itself (render_desk.py).
The desk is hidden from every reflection and bounce, so it cannot tint the white knobs or the enamel orange.
All geometry, materials and lighting are original. Positions come from layout.json through geom3d.py.
"""
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import geom3d as G  # noqa: E402

ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
DRAFT = "--draft" in ARGS
WHICH = [a for a in ARGS if a in G.SURFACES] or list(G.SURFACES)
ONE = [a[8:] for a in ARGS if a.startswith("--state=")]
WORK = TOOLS.parent / "build" / "3d"
LAYOUT = json.loads((TOOLS / "chassis" / "layout.json").read_text(encoding="utf-8"))


def srgb(c):
    return tuple(((v / 255.0) / 12.92) if v / 255.0 <= 0.04045 else (((v / 255.0) + 0.055) / 1.055) ** 2.4 for v in c)


def setup():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 24 if DRAFT else 120
    scene.cycles.use_denoising = True
    scene.cycles.pixel_filter_type = "BLACKMAN_HARRIS"
    scene.cycles.filter_width = 1.3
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
    scene.render.resolution_x, scene.render.resolution_y = G.SW, G.SH
    scene.render.resolution_percentage = 100 if DRAFT else 200
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = "RGBA"
    scene.world = bpy.data.worlds.new("Dim studio")
    scene.world.use_nodes = True
    nt = scene.world.node_tree
    bg = nt.nodes["Background"]
    bg.inputs[0].default_value = (0.92, 0.92, 0.95, 1)
    # a dim even room for the paint; the metal mirrors a banded one (bright and dark by how far back it looks)
    ray, mix = nt.nodes.new("ShaderNodeLightPath"), nt.nodes.new("ShaderNodeMapRange")
    mix.inputs["To Min"].default_value = 0.20
    co, sep, ramp = (nt.nodes.new("ShaderNode" + n) for n in ("TexCoord", "SeparateXYZ", "ValToRGB"))
    shift = nt.nodes.new("ShaderNodeMapRange")
    shift.inputs["From Min"].default_value = -1.0
    el = ramp.color_ramp.elements
    bands = [(0.0, 0.10), (0.38, 0.22), (0.50, 0.75), (0.57, 0.95), (0.62, 0.50), (0.68, 0.30), (0.78, 0.85), (1.0, 0.12)]
    while len(el) < len(bands):
        el.new(0.5)
    for e, (at, v) in zip(el, bands):
        e.position = at
        e.color = (v, v, v, 1)
    nt.links.new(co.outputs["Generated"], sep.inputs["Vector"])
    nt.links.new(sep.outputs["Y"], shift.inputs["Value"])
    nt.links.new(shift.outputs["Result"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], mix.inputs["To Max"])
    nt.links.new(ray.outputs["Is Glossy Ray"], mix.inputs["Value"])
    nt.links.new(mix.outputs["Result"], bg.inputs[1])
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    return scene


def material(name, color, metal=0.0, rough=0.4, coat=0.0, emit=None, power=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = (*color, 1)
    p.inputs["Metallic"].default_value = metal
    p.inputs["Roughness"].default_value = rough
    if coat:
        p.inputs["Coat Weight"].default_value = coat
        p.inputs["Coat Roughness"].default_value = 0.08
    if emit:
        p.inputs["Emission Color"].default_value = (*emit, 1)
        p.inputs["Emission Strength"].default_value = power
    return m


def enamel(name, cam):
    """Speckled enamel with the print on its top; the walls carry the same speckle from wall_<theme>.png."""
    m = material("Enamel", (1, 1, 1), 0.0, 0.40, 0.12)
    nt = m.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Coat Roughness"].default_value = 0.16
    bsdf.inputs["Specular IOR Level"].default_value = 0.16
    new, link = nt.nodes.new, nt.links.new
    w, l = cam.size[0] + 0.1, cam.size[1] + 0.1           # face_paint.Print.texture
    geo = new("ShaderNodeNewGeometry")
    mp = new("ShaderNodeMapping")
    mp.inputs["Location"].default_value = (0.5 - cam.centre[0] / w, 0.5 - cam.centre[1] / l, 0)
    mp.inputs["Scale"].default_value = (1.0 / w, 1.0 / l, 1)
    tex = new("ShaderNodeTexImage")
    tex.image = bpy.data.images.load(str(WORK / ("print_%s.png" % name)))
    tex.extension = "EXTEND"
    tex.interpolation = "Cubic"
    wall = new("ShaderNodeTexImage")
    wall.image = bpy.data.images.load(str(WORK / ("wall_%s.png" % cam.theme)))
    wall.projection = "BOX"
    wall.projection_blend = 0.2
    wmp = new("ShaderNodeMapping")
    wmp.inputs["Scale"].default_value = (0.25, 0.25, 0.25)
    sep = new("ShaderNodeSeparateXYZ")
    top = new("ShaderNodeMapRange")
    top.inputs["From Min"].default_value = 0.80
    top.inputs["From Max"].default_value = 0.97
    mix = new("ShaderNodeMix")
    mix.data_type = "RGBA"
    link(geo.outputs["Position"], mp.inputs["Vector"])
    link(mp.outputs["Vector"], tex.inputs["Vector"])
    link(geo.outputs["Position"], wmp.inputs["Vector"])
    link(wmp.outputs["Vector"], wall.inputs["Vector"])
    link(geo.outputs["Normal"], sep.inputs["Vector"])
    link(sep.outputs["Z"], top.inputs["Value"])
    link(top.outputs["Result"], mix.inputs["Factor"])
    link(wall.outputs["Color"], mix.inputs["A"])
    link(tex.outputs["Color"], mix.inputs["B"])
    link(mix.outputs["Result"], bsdf.inputs["Base Color"])
    return m


def finish(obj, name, mat, bevel=0.0, segments=4):
    obj.name = name
    obj.data.materials.append(mat)
    if bevel:
        mod = obj.modifiers.new("Rolled edge", "BEVEL")
        mod.width = bevel
        mod.segments = segments
        mod.limit_method = "ANGLE"
        normal = obj.modifiers.new("Machined normals", "WEIGHTED_NORMAL")
        normal.keep_sharp = True
    return obj


def box(name, loc, dims, mat, bevel=0.035, segments=4):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    o = bpy.context.object
    o.dimensions = dims
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    return finish(o, name, mat, bevel, segments)


def cyl(name, loc, r, h, mat, rot=(0, 0, 0), bevel=0.012, n=96, r2=None):
    if r2 is None:
        bpy.ops.mesh.primitive_cylinder_add(vertices=n, radius=r, depth=h, location=loc, rotation=rot)
    else:
        bpy.ops.mesh.primitive_cone_add(vertices=n, radius1=r, radius2=r2, depth=h, location=loc, rotation=rot)
    o = bpy.context.object
    for f in o.data.polygons:
        f.use_smooth = len(f.vertices) == 4 and n > 8
    return finish(o, name, mat, bevel)


def prism(name, outline, z0, z1, mat, bevel=0.0, segments=4):
    """A flat outline pulled up from z0 to z1."""
    bm = bmesh.new()
    lo = [bm.verts.new((x, y, z0)) for x, y in outline]
    hi = [bm.verts.new((x, y, z1)) for x, y in outline]
    n = len(outline)
    for i in range(n):
        bm.faces.new((lo[i], lo[(i + 1) % n], hi[(i + 1) % n], hi[i]))
    bm.faces.new(hi)
    bm.faces.new(list(reversed(lo)))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(o)
    return finish(o, name, mat, bevel, segments)


def rounded(cx, cy, w, h, r, n=16):
    pts = []
    for qx, qy, a0 in ((1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)):
        for i in range(n + 1):
            a = math.radians(a0 + 90.0 * i / n)
            pts.append((cx + qx * (w / 2 - r) + r * math.cos(a), cy + qy * (h / 2 - r) + r * math.sin(a)))
    return [p for i, p in enumerate(pts) if math.dist(p, pts[i - 1]) > 1e-5]


def lathe(name, x, y, z0, profile, mat, ribs=0, depth=0.0, seg=360):
    """A turned part from (z, r, rib weight) rings; ribs > 0 cuts that many round flutes where the weight is 1."""
    bm = bmesh.new()
    loops = []
    for zf, rf, kw in profile:
        loop = []
        for i in range(seg):
            a = i * math.tau / seg
            k = 1.0 - depth * kw * abs(math.cos(ribs * a / 2.0)) ** 3 if ribs else 1.0
            loop.append(bm.verts.new((rf * k * math.cos(a), rf * k * math.sin(a), zf)))
        loops.append(loop)
    for la, lb in zip(loops, loops[1:]):
        for i in range(seg):
            j = (i + 1) % seg
            bm.faces.new((la[i], la[j], lb[j], lb[i]))
    bm.faces.new(loops[-1])
    bm.faces.new(list(reversed(loops[0])))
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for f in me.polygons:
        f.use_smooth = len(f.vertices) == 4
    o = bpy.data.objects.new(name, me)
    o.location = (x, y, z0)
    bpy.context.scene.collection.objects.link(o)
    me.materials.append(mat)
    return o


def bake(name):
    scene = setup()
    cam = G.Cam(name)
    H = cam.h
    W, L = cam.size
    cx, cy = cam.centre
    face = cam.theme == "face"

    chrome = material("Chrome", (0.86, 0.86, 0.87), 1.0, 0.10)
    nickel = material("Satin nickel", (0.66, 0.66, 0.67), 1.0, 0.28)
    white = material("White knob", srgb((236, 236, 240)), 0.0, 0.34, 0.15)
    skirt = material("Pale skirt", srgb((190, 195, 205)), 0.0, 0.34, 0.25)
    rubber = material("Black plastic", (0.012, 0.012, 0.012), 0.0, 0.5)
    screwm = material("Steel screw", (0.50, 0.50, 0.52), 1.0, 0.32)
    lens_off = material("Lens off", srgb((96, 20, 44)), 0.0, 0.10, 0.9)
    lens_on = material("Lens on", srgb((255, 120, 160)), 0.0, 0.2, 0.5, srgb((255, 84, 128)), 1.5)
    block = material("DIP block", srgb((178, 6, 44)), 0.0, 0.34, 0.10)
    block.node_tree.nodes["Principled BSDF"].inputs["Specular IOR Level"].default_value = 0.2
    slotm = material("DIP slot", srgb((40, 6, 18)), 0.0, 0.6)
    slide = {("face", 0): (206, 128, 152), ("face", 1): (214, 14, 82), ("hid", 0): (54, 8, 34), ("hid", 1): (255, 108, 156)}
    slide = {k: material("Slide %s %d" % k, srgb(v), 0.0, 0.45) for k, v in slide.items()}
    paint = enamel(name, cam)

    # the desk: only catches the shadow. Reflections and bounced light never see it.
    bpy.ops.mesh.primitive_plane_add(size=80, location=(0, 0, 0))
    table = bpy.context.object
    table.data.materials.append(material("Shadow catcher", (0.5, 0.5, 0.5), 0.0, 1.0))
    table.is_shadow_catcher = True
    table.visible_glossy = table.visible_diffuse = table.visible_transmission = False

    # the enclosure
    if cam.persp:
        prism("Enclosure", rounded(cx, cy, W, L, 0.18), 0.05, H, paint, 0.085, 10)
        prism("Base plate", rounded(cx, cy, W - 0.05, L - 0.05, 0.16), 0.0, 0.05, rubber, 0.0)
        jy = cy + L * 0.24
        for side in (-1, 1):
            px, rot = side * W / 2, (0, math.pi / 2, 0)
            cyl("Jack washer", (px + side * 0.006, jy, 0.62), 0.26, 0.014, rubber, rot, bevel=0.003)
            cyl("Jack nut", (px + side * 0.032, jy, 0.62), 0.225, 0.045, nickel, rot, bevel=0.010, n=6)
            cyl("Jack sleeve", (px + side * 0.066, jy, 0.62), 0.160, 0.045, nickel, rot, bevel=0.010)
            cyl("Jack bore", (px + side * 0.0895, jy, 0.62), 0.105, 0.004, rubber, rot, bevel=0)
    else:
        prism("Panel", rounded(cx, cy, W, L, 0.22), 0.0, H, paint, 0.045, 8)

    block_h = 0.10
    dips = [p for p in LAYOUT[name]["parts"] if p["kind"] == "dip"]
    for a in LAYOUT[name]["print"]:
        if a["t"] != "dipblock":
            continue
        x, y, w, h = a["r"]
        x0, y0 = cam.unproject(x, y, H + block_h)
        x1, y1 = cam.unproject(x + w, y + h, H + block_h)
        o = prism("DIP block", rounded((x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y0 - y1, 0.07), H - 0.01, H + block_h, block, 0.02)
        for p in dips:
            if not x < p["c"][0] < x + w:
                continue
            sx, sy = cam.unproject(*p["c"], H + block_h)
            c = prism("Slot", rounded(sx, sy, 0.25, 0.98, 0.03, 4), H + 0.005, H + block_h + 0.1, slotm)
            c.hide_render = True
            cut = o.modifiers.new("Slot", "BOOLEAN")
            cut.object = c
            cut.solver = "EXACT"
            cut.material_mode = "TRANSFER"
            box("Slot floor", (sx, sy, H + 0.006), (0.25, 0.98, 0.004), slotm, 0)

    # the knobs: a fluted pale skirt and a white cap with a flat, slightly dished top (the pointer is a live strip)
    for p in LAYOUT[name]["parts"]:
        if p["kind"] != "knob":
            continue
        x, y = cam.unproject(*p["c"])
        R = p["r"] / cam.scale(*p["c"])
        h, c = G.KNOB_H * R, G.CAP_R * R
        lathe("Skirt", x, y, H, [(0.00, 0.985 * R, 1), (0.02 * R, R, 1), (0.34 * h, 0.985 * R, 1), (0.40 * h, 0.96 * R, 0.6),
                                 (0.43 * h, 0.90 * R, 0)], skirt, ribs=40, depth=0.045)
        prof = [(0.40 * h, 0.895 * R, 0), (0.80 * h, 0.868 * R, 0)]
        for i in range(1, 9):                                 # the cap's rounded shoulder
            a = math.pi / 2 * i / 8
            prof.append((0.80 * h + 0.20 * h * math.sin(a), c + (0.868 * R - c) * math.cos(a), 0))
        prof += [(h * 0.985, c * 0.965, 0), (h * 0.980, c * 0.90, 0)]
        lathe("Cap", x, y, H, prof, white)

    def area(nm, loc, power, color, size, height, aim=(0, 0, 1.0)):
        # the wide panels get the same lights, further away and larger, so both ends are lit alike
        k = {"pedal": 1.25, "deck": 1.6, "codec": 2.4, "dips": 2.4}[name]
        bpy.ops.object.light_add(type="AREA", location=Vector(loc) * k)
        ob = bpy.context.object
        ob.name = nm
        ob.rotation_euler = (Vector(aim) - ob.location).to_track_quat("-Z", "Y").to_euler()
        ob.data.energy = power * k * k
        ob.data.color = color
        ob.data.shape = "RECTANGLE"
        ob.data.size = size * k
        ob.data.size_y = height * k

    gain = 0.78 if cam.persp else 0.80
    area("Key softbox", (-6.5, 4.5, 9), 1150 * gain, (1.0, 0.985, 0.97), 5, 4)
    area("Front fill", (1.5, -9, 6), 330 * gain, (1.0, 0.99, 0.98), 8, 3)
    area("Right edge", (8, 1, 5), 260 * gain, (0.92, 0.96, 1.0), 4, 6)
    area("Back strip", (0, 9, 6), 260 * gain, (1.0, 0.97, 0.95), 9, 1.2)

    # camera (geom3d.py)
    cd = bpy.data.cameras.new("Camera")
    co = bpy.data.objects.new("Camera", cd)
    scene.collection.objects.link(co)
    scene.camera = co
    co.rotation_euler = (G.TILT, 0, 0)
    back = Vector((0, -G.S, G.C))
    if cam.persp:
        co.location = Vector((0, 0, cam.tz)) + back * G.DIST
        cd.lens = G.LENS
        cd.shift_x = cam.shift_x
    else:
        cd.type = "ORTHO"
        cd.ortho_scale = G.SW / G.SCALE
        up = Vector((0, G.C, G.S))
        co.location = (Vector((0, 0, H)) + Vector(((G.SW / 2 - cam.cx) / G.SCALE, 0, 0))
                       + up * ((cam.cy - G.SH / 2) / G.SCALE) + back * 30)

    # fixed hardware of the moving parts
    spots = {}
    for p in LAYOUT[name]["parts"]:
        x, y = cam.unproject(*p["c"])
        spots[p["name"]] = (x, y)
        if p["kind"] == "toggle":
            cyl("Toggle washer", (x, y, H + 0.006), 0.175, 0.012, nickel, bevel=0.003)
            o = cyl("Toggle nut", (x, y, H + 0.036), 0.160, 0.050, chrome, bevel=0.008, n=6)
            cyl("Toggle bushing", (x, y, H + 0.085), 0.096, 0.060, chrome, bevel=0.010)
            cyl("Toggle well", (x, y, H + 0.116), 0.066, 0.006, rubber, bevel=0)
        elif p["kind"] == "foot":
            cyl("Switch washer", (x, y, H + 0.010), 0.320, 0.020, nickel, bevel=0.004)
            o = cyl("Switch nut", (x, y, H + 0.060), 0.315, 0.084, chrome, bevel=0.014, n=6)
            o.rotation_euler = (0, 0, math.radians(30))
            cyl("Switch bushing", (x, y, H + 0.135), 0.225, 0.09, chrome, bevel=0.012)
            dome = [(0.0, 0.180, 0), (0.15, 0.180, 0)]
            dome += [(0.15 + 0.045 * math.sin(a), 0.140 + 0.040 * math.cos(a), 0) for a in (math.pi / 16 * i for i in range(1, 7))]
            dome += [(0.190 + 0.022 * (1 - (r / 0.145) ** 2), r, 0) for r in (0.14, 0.12, 0.10, 0.08, 0.06, 0.04, 0.02, 0.004)]
            lathe("Switch plunger", x, y, H + 0.14, dome, nickel)
            lx, ly = cam.unproject(p["c"][0], p["patch"][1] + p["lamp"])
            p["lamp_at"] = (lx, ly)
            cyl("Lamp bezel", (lx, ly, H + 0.012), 0.086, 0.030, nickel, bevel=0.010)
        elif p["kind"] == "sw":
            prism("Slide frame", rounded(x, y, 0.66, 0.32, 0.159), H - 0.01, H + 0.035, nickel if face else skirt, 0.012)

    def moving(state):
        """Every moving part in one position; returns the objects."""
        out = []
        for p in LAYOUT[name]["parts"]:
            x, y = spots[p["name"]]
            on = state == 2
            if p["kind"] == "toggle":
                if p["n"] == 2 and state == 1:
                    continue
                ang = (state - 1) * 0.62
                d = Vector((math.sin(ang), 0, math.cos(ang)))
                pivot = Vector((x, y, H + 0.085))
                rot = (0, ang, 0)
                out.append(cyl("Bat", pivot + 0.17 * d, 0.044, 0.34, nickel, rot, 0.006, 48, r2=0.060))
                bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=0.066, location=pivot + 0.335 * d)
                bpy.ops.object.shade_smooth()
                bpy.context.object.data.materials.append(chrome)
                out.append(bpy.context.object)
            elif p["kind"] == "foot":
                lx, ly = p["lamp_at"]
                bpy.ops.mesh.primitive_uv_sphere_add(segments=48, ring_count=24, radius=0.062, location=(lx, ly, H + 0.020))
                bpy.ops.object.shade_smooth()
                bpy.context.object.scale = (1, 1, 0.6)
                bpy.context.object.data.materials.append(lens_on if on else lens_off)
                out.append(bpy.context.object)
            elif p["kind"] == "sw":
                out.append(prism("Slide floor", rounded(x, y, 0.60, 0.26, 0.129), H, H + 0.040, slide[(p["theme"], int(on))], 0.006))
                out.append(cyl("Slide thumb", (x + (0.165 if on else -0.165), y, H + 0.075), 0.117, 0.10, white, bevel=0.030))
            elif p["kind"] == "dip":
                sx, sy = cam.unproject(*p["c"], H + block_h)
                oy = 0.23 if on else -0.23
                out.append(box("DIP lever", (sx, sy + oy, H + 0.075), (0.215, 0.44, 0.13), white, 0.016))
                for i in range(5):
                    out.append(box("DIP groove", (sx, sy + oy + (i - 2) * 0.07, H + 0.1395), (0.15, 0.012, 0.004), skirt, 0))
        return out

    for state in ("base", "0", "1", "2"):
        if (ONE and state not in ONE) or (state == "1" and name == "dips"):
            continue
        objs = [] if state == "base" else moving(int(state))
        scene.render.filepath = str(WORK / ("%s_%s.png" % (name, state)))
        bpy.ops.render.render(write_still=True)
        for o in objs:
            bpy.data.objects.remove(o, do_unlink=True)


for surface in WHICH:
    bake(surface)
