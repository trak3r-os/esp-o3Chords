"""Draw the pictures of the case with Blender's Cycles.

    pip install bpy --extra-index-url https://download.blender.org/pypi/
    python3 enclosure/tools/render.py VIEW OUT.png WIDTH HEIGHT SAMPLES

VIEW is hero, module, exploded or top. The printed parts come from stl/ and the
screen shows a real picture of the firmware. The electronics, the keypad and the
stick are only drawn to look right.
"""

import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

view, out = sys.argv[1], str(Path(sys.argv[2]).resolve())
W, H, spp = (int(v) for v in sys.argv[3:6])
ROOT = Path(__file__).resolve().parents[2]
STL = str(ROOT / "enclosure" / "stl") + "/"
FONT = str(ROOT / "enclosure" / "fonts" / "BarlowCondensed-Bold.ttf")
SCREEN = str(ROOT / "docs" / "images" / "ui_play_chord.png")
U = 0.1
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.render.engine = "CYCLES"
sc.cycles.device = "CPU"
sc.cycles.samples = spp
sc.cycles.use_denoising = True
sc.render.film_transparent = True
sc.render.resolution_x = W
sc.render.resolution_y = H
sc.view_settings.view_transform = "AgX"
sc.view_settings.look = "AgX - Medium High Contrast"


def mat(n, c, r=0.5, metal=0):
    m = bpy.data.materials.new(n)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*[((x / 255 + 0.055) / 1.055) ** 2.4 for x in c], 1)
    b.inputs["Roughness"].default_value = r
    b.inputs["Metallic"].default_value = metal
    return m


CREAM = mat("cream", (226, 223, 213), 0.55)
DARK = mat("dark", (38, 40, 44), 0.5)
GREY = mat("grey", (112, 119, 128), 0.5)
RED = mat("red", (240, 82, 48), 0.42)
BLACK = mat("black", (16, 17, 19), 0.35)
STEEL = mat("steel", (170, 172, 176), 0.3, 1)
WHITE = mat("white", (235, 235, 230), 0.6)
PCB = mat("pcb", (18, 64, 120), 0.4)
A_L = math.atan((68 - 20) * 0.72 / 120)
A_R = math.atan((81 - 66) * 0.72 / 120)


def ltop(y):
    return 14.4 + (48.96 - 14.4) * y / 120


def rtop(y):
    return 47.52 + (58.32 - 47.52) * y / 120


def frame(x, y, left):
    """Flat drawings to their place on a lid."""
    z, slope = (ltop(y), A_L) if left else (rtop(y), A_R)
    return Matrix.Translation((x, y, z)) @ Matrix.Rotation(slope, 4, "X")


SC = Matrix.Scale(U, 4)


def place(o, M):
    o.matrix_world = SC @ M


def add(o, m, M, bev=0, smooth=True):
    place(o, M)
    o.data.materials.clear()
    o.data.materials.append(m)
    if bev:
        b = o.modifiers.new("b", "BEVEL")
        b.width = bev
        b.segments = 4
        b.limit_method = "ANGLE"
    if smooth and hasattr(o.data, "polygons"):
        for p in o.data.polygons:
            p.use_smooth = True
    return o


def stl(n, m, M=Matrix.Identity(4)):
    bpy.ops.wm.stl_import(filepath=STL + n + ".stl")
    o = bpy.context.selected_objects[0]
    place(o, M)
    o.data.materials.append(m)
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.shade_auto_smooth(angle=math.radians(28))
    return o


def box(sx, sy, sz, x, y, z, m, F, bev=0):
    bpy.ops.mesh.primitive_cube_add(size=1)
    o = bpy.context.object
    o.data.transform(Matrix.Translation((x, y, z + sz / 2)) @ Matrix.Diagonal((sx, sy, sz, 1)))
    return add(o, m, F, bev, bool(bev))


def cyl(d, h, x, y, z, m, F, bev=0, n=96, d2=None):
    bpy.ops.mesh.primitive_cone_add(vertices=n, radius1=d / 2, radius2=(d2 or d) / 2, depth=h)
    o = bpy.context.object
    o.data.transform(Matrix.Translation((x, y, z + h / 2)))
    add(o, m, F, bev, False)
    bpy.ops.object.select_all(action="DESELECT")
    o.select_set(True)
    bpy.context.view_layer.objects.active = o
    bpy.ops.object.shade_auto_smooth(angle=math.radians(35))
    return o


def sph(d, x, y, z, sz, m, F):
    bpy.ops.mesh.primitive_uv_sphere_add(radius=d / 2, segments=96, ring_count=48)
    o = bpy.context.object
    o.data.transform(Matrix.Translation((x, y, z)) @ Matrix.Diagonal((1, 1, sz, 1)))
    return add(o, m, F)


def txt(t, s, x, y, z, m, F):
    c = bpy.data.curves.new("t", "FONT")
    c.body = t
    c.size = s
    c.align_x = "CENTER"
    c.align_y = "CENTER"
    c.font = bpy.data.fonts.load(FONT, check_existing=True)
    c.extrude = 0.02
    o = bpy.data.objects.new("t", c)
    sc.collection.objects.link(o)
    o.data.materials.append(m)
    o.matrix_world = SC @ F @ Matrix.Translation((x, y, z))
    return o


ex = 1 if view == "exploded" else 0


def up(k):
    return Matrix.Translation((0, 0, k * ex))


stl("base", CREAM)
CM = up(98)
KM = up(40)
stl("controls", CREAM, CM)
stl("keypad", CREAM, KM)
MF = frame(38, 86, True)
MM = up(44) @ MF  # module
CF = CM @ MF
BF = up(76) @ MF
for s, mm in ((1, DARK), (-1, RED)):
    stl("button", mm, (BF if ex else CF) @ Matrix.Translation((20.8, s * 12.7, -4.5)))
# module
z = -7
box(65.2, 35.1, 1.6, 0, 0, z - 1.6, PCB, MM, 0.2)
box(34.5, 23.4, 1.8, -10.6, -0.2, z, BLACK, MM)
box(12, 12, 5, 21, 0, z, STEEL, MM, 0.3)
cyl(14.6, 16.4, 21, 0, z + 5.6, DARK, MM, 0.5)
cyl(12.6, 0.5, 21, 0, z + 21.8, GREY, MM, 0.15)
box(1.1, 5.4, 0.3, 21, 3.4, z + 22.25, WHITE, MM)
for i in range(24):
    a = 2 * math.pi * i / 24
    o = box(
        0.5,
        0.7,
        12.5,
        0,
        0,
        z + 7,
        BLACK,
        MM
        @ Matrix.Translation((21 + 7.25 * math.cos(a), 7.25 * math.sin(a), 0))
        @ Matrix.Rotation(a, 4, "Z"),
    )
for s in (-1, 1):
    box(6, 3.6, 2, 20.8, s * 12, z, STEEL, MM, 0.2)
    box(3, 1.5, 0.5, 20.8, s * 12, z + 2, CREAM, MM)
if ex:
    for i in range(9):
        cyl(0.6, 9, -21.3 + 2.54 * i, 15.77, z - 10, STEEL, MM, n=12)
    for sx in (-1, 1):
        for sy in (-1, 1):
            cyl(5.4, 0.05, sx * 29.75, sy * 14.75, z, STEEL, MM)
            cyl(3.0, 0.1, sx * 29.75, sy * 14.75, z, BLACK, MM)
# lit screen
img = bpy.data.images.load(SCREEN)
m = bpy.data.materials.new("lcd")
m.use_nodes = True
nt = m.node_tree
nt.nodes.clear()
tx = nt.nodes.new("ShaderNodeTexImage")
tx.image = img
tx.interpolation = "Closest"
em = nt.nodes.new("ShaderNodeEmission")
em.inputs["Strength"].default_value = 2.2
o_ = nt.nodes.new("ShaderNodeOutputMaterial")
nt.links.new(tx.outputs["Color"], em.inputs["Color"])
nt.links.new(em.outputs[0], o_.inputs[0])
bpy.ops.mesh.primitive_plane_add(size=1)
o = bpy.context.object
for uv in o.data.uv_layers[0].data:
    uv.uv = ((12 + 512 * uv.uv[0]) / 536, (12 + 256 * uv.uv[1]) / 280)  # without the frame of the picture
o.data.transform(Matrix.Translation((-10.7, 1.7, z + 1.86)) @ Matrix.Diagonal((29.42, 14.7, 1, 1)))
place(o, MM)
o.data.materials.append(m)
# joystick
JF = Matrix.Translation((38, 42, 0))
box(32, 24, 1.6, 0, 0, 9.5, PCB, JF)
box(17, 17, 10, 0, 0, 11.1, DARK, JF, 0.6)
cyl(12, 9, 0, 0, 20, BLACK, JF, 0.4)
sph(21, 0, 0, 33.5, 0.55, DARK, JF)
cyl(17, 1.2, 0, 0, 38.2, DARK, JF, 0.5)
# keypad
KF = (up(70) if ex else KM) @ frame(121, 60, False)
box(69, 65.5, 2.2, 0, 0, -1.0, BLACK, KF, 0.6)
box(60, 47, 8, 0, 0, -8, BLACK, KF)
keys = ["123A", "456B", "789C", "*0#D"]
px, py = 15.9, 15.0
for r, row in enumerate(keys):
    for c, k in enumerate(row):
        x = (c - 1.5) * px
        y = (1.5 - r) * py
        mt = GREY if c == 3 else (RED if k == "*" else DARK)
        o = box(13.4, 12.6, 6.2, x, y, 1.2, mt, KF, 1.5)
        txt(k, 6.6, x, y + (-0.9 if k == "*" else 0), 7.45, WHITE, KF)
# screws
if not ex:
    for (x, y), l in [
        ((8, 8), 1),
        ((8, 112), 1),
        ((63, 8), 1),
        ((63, 112), 1),
        ((82, 8), 0),
        ((82, 112), 0),
        ((161, 8), 0),
        ((161, 112), 0),
    ]:
        F = Matrix.Translation((x, y, (ltop(y) if l else rtop(y))))
        cyl(5.6, 1.2, 0, 0, -1.5, STEEL, F, 0.3)
        cyl(2.6, 0.1, 0, 0, -0.33, BLACK, F, n=6)
# light


def area(loc, size, power, tgt=(8.5, 6, 2)):
    l = bpy.data.lights.new("a", "AREA")
    l.size = size
    l.energy = power
    o = bpy.data.objects.new("a", l)
    sc.collection.objects.link(o)
    o.location = loc
    o.rotation_euler = (Vector(tgt) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()


area((-14, 16, 26), 12, 4300)
area((28, -10, 22), 16, 2600)
area((8, 34, 14), 10, 2200)
w = bpy.data.worlds.new("w")
sc.world = w
w.use_nodes = True
w.node_tree.nodes["Background"].inputs[0].default_value = (0.55, 0.57, 0.62, 1)
w.node_tree.nodes["Background"].inputs[1].default_value = 0.7
cam = bpy.data.cameras.new("c")
co = bpy.data.objects.new("c", cam)
sc.collection.objects.link(co)
sc.camera = co
cam.lens = 85
cam.clip_end = 1000
V = {
    "hero": ((-15, -33, 40), (8.35, 5.75, 2.5), 22.0),
    "exploded": ((-17, -46, 25), (8.6, 6, 7.4), 27),
    "module": ((1.0, -9.5, 20.5), (3.95, 7.6, 3.4), 9.6),
    "top": ((8.45, -22, 44), (8.45, 5.7, 3), 19.5),
}[view]
loc, tgt, span = V
d = Vector(tgt) - Vector(loc)
co.location = loc
co.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
cam.sensor_fit = "HORIZONTAL"
cam.lens = 36 * d.length / span
sc.render.filepath = out
sc.render.image_settings.file_format = "PNG"
sc.render.image_settings.color_mode = "RGBA"
bpy.ops.render.render(write_still=True)
