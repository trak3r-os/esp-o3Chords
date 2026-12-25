from __future__ import annotations

"""
CadQuery model of the o3Chords case.

    base      electronics, joystick, USB-C opening
    controls  left lid: joystick opening and the screen module (1.3" OLED,
              encoder, BAK and CON on one 65.2 x 35.1 mm board)
    keypad    right lid: 4x4 keypad (Adafruit PID 3844 footprint)
    button    cap for BAK and CON, print two
    fit_test  only the part of the left lid that touches the module

    python3 enclosure.py                             # export to stl/ and step/
    python3 enclosure.py --part fit_test             # one part
    python3 enclosure.py --format none --viewer      # preview in OCP CAD Viewer

Millimetres. X to the right, Y towards the rear USB port, Z up. The parts are
exported where they sit in the instrument, except button and fit_test.
"""

import argparse
import importlib.util
import subprocess
import sys
import time
import types
from dataclasses import dataclass
from math import atan, degrees, hypot
from pathlib import Path


def _install_ivtk_stubs_if_needed() -> None:
    # Some CadQuery Python environments ship without the IVtk helper modules.
    # They are only needed for VTK display paths, not for solid generation.
    missing = set()
    for module_name in ("OCP.IVtkOCC", "OCP.IVtkVTK"):
        try:
            if importlib.util.find_spec(module_name) is None:
                missing.add(module_name)
        except ModuleNotFoundError:
            missing.add(module_name)

    if "OCP.IVtkOCC" in missing:
        mod = types.ModuleType("OCP.IVtkOCC")

        class IVtkOCC_Shape:
            def __init__(self, *args, **kwargs):
                pass

        class IVtkOCC_ShapeMesher:
            def __init__(self, *args, **kwargs):
                pass

            def Build(self, *args, **kwargs):
                pass

        mod.IVtkOCC_Shape = IVtkOCC_Shape
        mod.IVtkOCC_ShapeMesher = IVtkOCC_ShapeMesher
        sys.modules["OCP.IVtkOCC"] = mod

    if "OCP.IVtkVTK" in missing:
        mod = types.ModuleType("OCP.IVtkVTK")

        class IVtkVTK_ShapeData:
            pass

        mod.IVtkVTK_ShapeData = IVtkVTK_ShapeData
        sys.modules["OCP.IVtkVTK"] = mod


_install_ivtk_stubs_if_needed()

import cadquery as cq
from cadquery import exporters
from cadquery.occ_impl import shapes as cq_shapes


def _patch_shape_hash() -> None:
    def _safe_hash_code(self) -> int:
        try:
            return self.wrapped.HashCode(2147483647)
        except Exception:
            return hash(self.wrapped)

    cq_shapes.Shape.hashCode = _safe_hash_code
    cq_shapes.Shape.__hash__ = lambda self: _safe_hash_code(self)


_patch_shape_hash()


# Barlow Condensed, SIL Open Font License 1.1 (fonts/OFL.txt).
LABEL_FONT = Path(__file__).resolve().parent / "fonts" / "BarlowCondensed-Bold.ttf"


@dataclass(frozen=True)
class EnclosureParams:
    wall: float = 3.0
    floor_th: float = 3.0
    lid_th: float = 3.0
    outer_y: float = 120.0
    # The screen module is 65.2 wide and the lid tongue takes 1.85 on each side.
    left_w: float = 70.0
    right_w: float = 90.0
    div_wall: float = 3.0
    seam: float = 0.2
    height_scale: float = 0.72

    left_front_nom: float = 20.0
    left_back_nom: float = 68.0
    right_front_nom: float = 66.0
    right_back_nom: float = 81.0

    lid_fit_gap: float = 0.25
    lid_tongue_wall: float = 1.6
    lid_tongue_depth: float = 2.8

    screw_inset: float = 8.0
    left_inner_screw_inset: float = 10.0
    right_inner_screw_inset: float = 6.0
    screw_od: float = 8.0
    screw_tap_d: float = 2.5
    screw_clear_d: float = 3.4
    screw_head_d: float = 6.3
    screw_head_depth: float = 1.45

    corner_r: float = 6.0
    edge_chamfer: float = 0.8
    foot_d: float = 10.5
    foot_depth: float = 0.8

    js_center_y: float = 42.0
    js_board_x: float = 32.0
    js_board_y: float = 24.0
    # Corner-hole pitch estimated from the 32 x 24 module outline you supplied.
    js_mount_pitch_x: float = 27.0
    js_mount_pitch_y: float = 19.0
    js_support_h: float = 6.5
    js_support_od: float = 8.5
    js_support_tap_d: float = 2.5
    # Room for the cap at full travel.
    js_opening_d: float = 27.0
    js_opening_chamfer: float = 1.4

    # Screen module, seen from the front: screen left, encoder right, the row of
    # nine pins at the top. Positions are from the centre of its four holes,
    # heights from the top of its board. Outline and holes are the sellers'
    # figures; the rest was measured on product photos, to about 0.4 mm.
    mod_center_y: float = 86.0
    mod_board_x: float = 65.2
    mod_board_y: float = 35.1
    mod_board_th: float = 1.6
    mod_hole_pitch_x: float = 59.5
    mod_hole_pitch_y: float = 29.5
    mod_depth: float = 7.0          # outer face of the lid to the board
    mod_boss_d: float = 5.8
    mod_boss_tap_d: float = 2.5
    mod_boss_skin: float = 1.4
    mod_window_cx: float = -10.7
    mod_window_cy: float = 1.7
    mod_window_x: float = 31.4      # lit area: 29.4 x 14.7
    mod_window_y: float = 16.6
    mod_window_r: float = 1.5
    mod_window_h: float = 2.6       # lower edge of the frame; the glass is at 1.9
    mod_window_rim: float = 1.3
    mod_window_side: float = 1.6    # how much the frame opens up to the sides
    mod_enc_x: float = 21.0
    mod_enc_body: float = 13.4
    mod_enc_body_h: float = 5.0
    mod_enc_body_gap: float = 0.6
    mod_knob_d: float = 14.6
    mod_knob_hole_d: float = 16.0
    mod_btn_x: float = 20.8
    mod_btn_y: float = 12.0
    mod_btn_h: float = 2.5          # top of the push switch
    cap_y: float = 12.7             # a little outside the switch, away from the knob
    cap_size_x: float = 9.0
    cap_size_y: float = 5.6
    cap_gap: float = 0.25
    cap_flange_x: float = 10.6
    cap_flange_y: float = 7.6
    cap_flange_h: float = 1.25
    cap_proud: float = 1.2

    label_depth: float = 0.5

    # Adafruit PID 3844 panel-mount keypad
    # Official product dimensions: 69.0 mm x 65.5 mm x 9.7 mm.
    kp_outer_x: float = 69.4
    kp_outer_y: float = 65.9
    kp_outer_r: float = 4.2
    kp_recess_depth: float = 1.0
    kp_body_cut_x: float = 60.8
    kp_body_cut_y: float = 57.5
    kp_body_cut_r: float = 3.2
    kp_mount_pitch_x: float = 60.5
    kp_mount_pitch_y: float = 57.0
    kp_mount_hole_d: float = 3.2

    usbc_w: float = 13.0
    usbc_h: float = 6.0
    usbc_center_z: float = 16.0

    carrier_x: float = 70.0
    carrier_y: float = 80.0
    carrier_hole_offset_x: float = 14.7
    carrier_hole_offset_y: float = 2.0
    carrier_standoff_h: float = 8.0
    carrier_standoff_od: float = 7.5
    carrier_standoff_hd: float = 2.5

    cable_slot_w: float = 42.0
    cable_slot_h: float = 20.0
    cable_slot_web: float = 4.0
    cable_slot_z_offset: float = 2.0

    vent_count: int = 5
    vent_w: float = 2.0
    vent_l: float = 40.0
    vent_spacing: float = 8.0

    @property
    def outer_x(self) -> float:
        return self.wall + self.left_w + self.div_wall + self.right_w + self.wall

    @property
    def div_x(self) -> float:
        return self.wall + self.left_w

    @property
    def left_front_h(self) -> float:
        return self.left_front_nom * self.height_scale

    @property
    def left_back_h(self) -> float:
        return self.left_back_nom * self.height_scale

    @property
    def right_front_h(self) -> float:
        return self.right_front_nom * self.height_scale

    @property
    def right_back_h(self) -> float:
        return self.right_back_nom * self.height_scale

    @property
    def left_lid_width(self) -> float:
        return self.wall + self.left_w + self.div_wall / 2.0

    @property
    def right_lid_x0(self) -> float:
        return self.wall + self.left_w + self.div_wall / 2.0

    @property
    def right_lid_width(self) -> float:
        return self.div_wall / 2.0 + self.right_w + self.wall

    @property
    def right_zone_x0(self) -> float:
        return self.div_x + self.div_wall

    @property
    def js_center_x(self) -> float:
        return self.wall + self.left_w / 2.0

    @property
    def kp_center_x(self) -> float:
        return self.div_x + self.div_wall + self.right_w / 2.0

    @property
    def kp_center_y(self) -> float:
        return self.outer_y / 2.0

    @property
    def carrier_origin_x(self) -> float:
        return self.div_x + self.div_wall + (self.right_w - self.carrier_x) / 2.0

    @property
    def carrier_origin_y(self) -> float:
        return (self.outer_y - self.carrier_y) / 2.0

    @property
    def carrier_hole_origin_x(self) -> float:
        return self.carrier_origin_x + self.carrier_hole_offset_x

    @property
    def carrier_hole_origin_y(self) -> float:
        return self.carrier_origin_y + self.carrier_hole_offset_y

    @property
    def carrier_hole_pitch_x(self) -> float:
        return self.carrier_x - 2.0 * self.carrier_hole_offset_x

    @property
    def carrier_hole_pitch_y(self) -> float:
        return self.carrier_y - 2.0 * self.carrier_hole_offset_y

    @property
    def cable_slot_z(self) -> float:
        return self.floor_th + self.cable_slot_z_offset

    @property
    def left_inner_screw_x(self) -> float:
        return self.div_x - self.left_inner_screw_inset

    @property
    def right_inner_screw_x(self) -> float:
        return self.right_zone_x0 + self.right_inner_screw_inset

    def left_top(self, y: float) -> float:
        return self.left_front_h + (self.left_back_h - self.left_front_h) * (y / self.outer_y)

    def right_top(self, y: float) -> float:
        return self.right_front_h + (self.right_back_h - self.right_front_h) * (y / self.outer_y)

    def left_under(self, y: float) -> float:
        return self.left_top(y) - self.lid_th

    def right_under(self, y: float) -> float:
        return self.right_top(y) - self.lid_th

    def left_screw_positions(self) -> list[tuple[float, float]]:
        return [
            (self.screw_inset, self.screw_inset),
            (self.screw_inset, self.outer_y - self.screw_inset),
            (self.left_inner_screw_x, self.screw_inset),
            (self.left_inner_screw_x, self.outer_y - self.screw_inset),
        ]

    def right_screw_positions(self) -> list[tuple[float, float]]:
        return [
            (self.right_inner_screw_x, self.screw_inset),
            (self.right_inner_screw_x, self.outer_y - self.screw_inset),
            (self.outer_x - self.screw_inset, self.screw_inset),
            (self.outer_x - self.screw_inset, self.outer_y - self.screw_inset),
        ]

    def all_screw_positions(self) -> list[tuple[float, float]]:
        return self.left_screw_positions() + self.right_screw_positions()


def fuse_all(shapes: list[cq.Workplane]) -> cq.Workplane:
    if not shapes:
        raise ValueError("fuse_all() requires at least one shape")
    result = shapes[0]
    for shape in shapes[1:]:
        result = result.union(shape)
    return result


def cut_all(base: cq.Workplane, cuts: list[cq.Workplane]) -> cq.Workplane:
    result = base
    for cutter in cuts:
        result = result.cut(cutter)
    return result


def wedge(x0: float, width: float, y0: float, depth: float, h_front: float, h_back: float, z0: float = 0.0) -> cq.Workplane:
    hf = max(h_front, 0.01)
    hb = max(h_back, 0.01)
    return (
        cq.Workplane("YZ", origin=(x0, y0, z0))
        .polyline([(0.0, 0.0), (depth, 0.0), (depth, hb), (0.0, hf)])
        .close()
        .extrude(width)
    )


def sloped_slab(x0: float, width: float, y0: float, depth: float, top_front: float, top_back: float, thickness: float) -> cq.Workplane:
    outer = wedge(x0, width, y0, depth, top_front, top_back, 0.0)
    inner = wedge(x0, width, y0, depth, top_front - thickness, top_back - thickness, 0.0)
    return outer.cut(inner)


def box_from_z(xc: float, yc: float, z0: float, sx: float, sy: float, sz: float) -> cq.Workplane:
    return cq.Workplane("XY", origin=(xc, yc, z0)).box(sx, sy, sz, centered=(True, True, False))


def cylinder_from_z(xc: float, yc: float, z0: float, height: float, diameter: float) -> cq.Workplane:
    return cq.Workplane("XY", origin=(xc, yc, z0)).circle(diameter / 2.0).extrude(height)


def rounded_rect_prism(xc: float, yc: float, z0: float, sx: float, sy: float, radius: float, height: float) -> cq.Workplane:
    r = max(0.0, min(radius, sx / 2.0, sy / 2.0))
    if r <= 0.0:
        return box_from_z(xc, yc, z0, sx, sy, height)

    pieces: list[cq.Workplane] = []
    if sx - 2.0 * r > 0.0:
        pieces.append(box_from_z(xc, yc, z0, sx - 2.0 * r, sy, height))
    if sy - 2.0 * r > 0.0:
        pieces.append(box_from_z(xc, yc, z0, sx, sy - 2.0 * r, height))

    corner_dx = sx / 2.0 - r
    corner_dy = sy / 2.0 - r
    for dx in (-corner_dx, corner_dx):
        for dy in (-corner_dy, corner_dy):
            pieces.append(cylinder_from_z(xc + dx, yc + dy, z0, height, 2.0 * r))

    return fuse_all(pieces)


def rounded_outside(part: cq.Workplane, p: EnclosureParams) -> cq.Workplane:
    return part.intersect(
        rounded_rect_prism(p.outer_x / 2.0, p.outer_y / 2.0, -1.0, p.outer_x, p.outer_y, p.corner_r, 200.0)
    )


def on_lid(tool: cq.Workplane, x: float, y: float, top_fn) -> cq.Workplane:
    """Put a tool drawn flat, with z = 0 on the outer face, on a sloped lid."""
    angle = degrees(atan(top_fn(1.0) - top_fn(0.0)))
    return tool.rotate((0, 0, 0), (1, 0, 0), angle).translate((x, y, top_fn(y)))


def pill(x: float, y: float, z0: float, sx: float, sy: float, height: float) -> cq.Workplane:
    return cq.Workplane("XY", origin=(x, y, z0)).slot2D(sx, sy).extrude(height)


def label(text: str, x: float, y: float, size: float, p: EnclosureParams) -> cq.Workplane:
    return cq.Workplane("XY", origin=(x, y, -p.label_depth)).text(
        text, size, p.label_depth + 1.0, fontPath=str(LABEL_FONT), combine=False
    )


def build_base(p: EnclosureParams) -> cq.Workplane:
    outer = fuse_all(
        [
            wedge(
                0.0,
                p.left_lid_width + p.seam,
                0.0,
                p.outer_y,
                p.left_front_h - p.lid_th,
                p.left_back_h - p.lid_th,
                0.0,
            ),
            wedge(
                p.right_lid_x0 - p.seam,
                p.right_lid_width + p.seam,
                0.0,
                p.outer_y,
                p.right_front_h - p.lid_th,
                p.right_back_h - p.lid_th,
                0.0,
            ),
        ]
    )

    left_inner = wedge(
        p.wall,
        p.left_w,
        p.wall,
        p.outer_y - 2.0 * p.wall,
        p.left_top(p.wall) - p.lid_th - p.floor_th + p.seam,
        p.left_top(p.outer_y - p.wall) - p.lid_th - p.floor_th + p.seam,
        p.floor_th,
    )
    right_inner = wedge(
        p.right_zone_x0,
        p.right_w,
        p.wall,
        p.outer_y - 2.0 * p.wall,
        p.right_top(p.wall) - p.lid_th - p.floor_th + p.seam,
        p.right_top(p.outer_y - p.wall) - p.lid_th - p.floor_th + p.seam,
        p.floor_th,
    )

    base = outer.cut(left_inner).cut(right_inner)

    posts: list[cq.Workplane] = []
    for x, y in p.all_screw_positions():
        zone_h = p.left_under(y) if x < p.div_x + p.div_wall / 2.0 else p.right_under(y)
        posts.append(cylinder_from_z(x, y, p.floor_th, zone_h - p.floor_th, p.screw_od))

    standoffs: list[cq.Workplane] = []
    for sx in (0, 1):
        for sy in (0, 1):
            x = p.carrier_hole_origin_x + sx * p.carrier_hole_pitch_x
            y = p.carrier_hole_origin_y + sy * p.carrier_hole_pitch_y
            outer_standoff = cylinder_from_z(x, y, p.floor_th, p.carrier_standoff_h, p.carrier_standoff_od)
            inner_hole = cylinder_from_z(x, y, p.floor_th - 0.2, p.carrier_standoff_h + 0.4, p.carrier_standoff_hd)
            standoffs.append(outer_standoff.cut(inner_hole))

    js_supports: list[cq.Workplane] = []
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            x = p.js_center_x + sx * p.js_mount_pitch_x / 2.0
            y = p.js_center_y + sy * p.js_mount_pitch_y / 2.0
            js_supports.append(cylinder_from_z(x, y, p.floor_th, p.js_support_h, p.js_support_od))

    base = fuse_all([base] + posts + standoffs + js_supports)

    cuts: list[cq.Workplane] = []
    cuts.append(
        box_from_z(
            p.div_x + p.div_wall + p.right_w / 2.0,
            p.outer_y - (p.wall + 2.0) / 2.0,
            p.usbc_center_z - p.usbc_h / 2.0,
            p.usbc_w,
            p.wall + 2.0,
            p.usbc_h,
        )
    )
    # Two openings with a web between them: one 42 mm bridge would sag.
    slot_w = (p.cable_slot_w - p.cable_slot_web) / 2.0
    for side in (-0.5, 0.5):
        cuts.append(
            box_from_z(
                p.div_x + p.div_wall / 2.0,
                p.outer_y / 2.0 + side * (slot_w + p.cable_slot_web),
                p.cable_slot_z,
                p.div_wall + 1.0,
                slot_w,
                p.cable_slot_h,
            )
        )

    vent_total = p.vent_w + (p.vent_count - 1) * p.vent_spacing
    vent_x0 = p.right_zone_x0 + (p.right_w - vent_total) / 2.0 + p.vent_w / 2.0
    vent_y0 = (p.outer_y - p.vent_l) / 2.0 + p.vent_l / 2.0
    for i in range(p.vent_count):
        cuts.append(
            box_from_z(
                vent_x0 + i * p.vent_spacing,
                vent_y0,
                -0.2,
                p.vent_w,
                p.vent_l,
                p.floor_th + 0.4,
            )
        )

    for x, y in p.all_screw_positions():
        cuts.append(cylinder_from_z(x, y, p.floor_th, 200.0, p.screw_tap_d))

    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            x = p.js_center_x + sx * p.js_mount_pitch_x / 2.0
            y = p.js_center_y + sy * p.js_mount_pitch_y / 2.0
            cuts.append(cylinder_from_z(x, y, p.floor_th - 0.2, p.js_support_h + 0.4, p.js_support_tap_d))

    for x in (20.0, p.outer_x - 20.0):
        for y in (14.0, p.outer_y - 14.0):
            cuts.append(cylinder_from_z(x, y, -1.0, 1.0 + p.foot_depth, p.foot_d))

    # The posts are drawn flat; trim them flush with the sloped lids.
    for x, width, under in (
        (p.wall, p.left_w, p.left_under),
        (p.right_zone_x0, p.right_w, p.right_under),
    ):
        cuts.append(sloped_slab(x, width, 0.0, p.outer_y, under(0.0) + 10.0, under(p.outer_y) + 10.0, 10.0))

    return cut_all(rounded_outside(base, p), cuts)


def lid_tongue(
    x0: float,
    width: float,
    top_fn,
    p: EnclosureParams,
) -> cq.Workplane:
    y0 = p.wall + p.lid_fit_gap
    depth = p.outer_y - 2.0 * (p.wall + p.lid_fit_gap)
    y1 = y0 + depth

    outer = sloped_slab(
        x0 + p.lid_fit_gap,
        width - 2.0 * p.lid_fit_gap,
        y0,
        depth,
        top_fn(y0),
        top_fn(y1),
        p.lid_tongue_depth,
    )
    inner = sloped_slab(
        x0 + p.lid_fit_gap + p.lid_tongue_wall,
        width - 2.0 * (p.lid_fit_gap + p.lid_tongue_wall),
        y0 + p.lid_tongue_wall,
        depth - 2.0 * p.lid_tongue_wall,
        top_fn(y0 + p.lid_tongue_wall),
        top_fn(y1 - p.lid_tongue_wall),
        p.lid_tongue_depth,
    )
    return outer.cut(inner)


def lid_blank(p: EnclosureParams, left: bool) -> cq.Workplane:
    top, under = (p.left_top, p.left_under) if left else (p.right_top, p.right_under)
    x0, width = (0.0, p.left_lid_width - p.seam) if left else (p.right_lid_x0, p.right_lid_width)
    zone_x0, zone_w = (p.wall, p.left_w) if left else (p.right_zone_x0, p.right_w)
    screws = p.left_screw_positions() if left else p.right_screw_positions()

    lid = rounded_outside(sloped_slab(x0, width, 0.0, p.outer_y, top(0.0), top(p.outer_y), p.lid_th), p)
    face = max(lid.val().Faces(), key=lambda f: f.normalAt().z)
    lid = cq.Workplane(lid.val().chamfer(p.edge_chamfer, None, face.outerWire().Edges()))
    tongue = lid_tongue(zone_x0, zone_w, under, p)
    for x, y in screws:
        tongue = tongue.cut(cylinder_from_z(x, y, -1.0, 100.0, p.screw_od + 1.0))
        lid = lid.cut(cylinder_from_z(x, y, -1.0, 100.0, p.screw_clear_d))
        lid = lid.cut(cylinder_from_z(x, y, top(y) - p.screw_head_depth, 20.0, p.screw_head_d))
    return lid.union(tongue)


def window_funnel(p: EnclosureParams, grow: float, z_top: float) -> cq.Workplane:
    """The opening over the screen. It widens towards the outer face: a little to
    the sides and at 45 degrees towards the player, who looks from there."""
    z0 = p.mod_window_h - p.mod_depth

    def outline(z: float) -> cq.Sketch:
        rise = z - z0
        side = p.mod_window_side * rise / -z0
        sx = p.mod_window_x + 2.0 * (side + grow)
        sy = p.mod_window_y + side + rise + 2.0 * grow
        y = p.mod_window_cy + (side - rise) / 2.0
        return (
            cq.Sketch().rect(sx, sy).vertices().fillet(p.mod_window_r + grow)
            .moved(cq.Location(cq.Vector(p.mod_window_cx, y, rise)))
        )

    return cq.Workplane("XY", origin=(0, 0, z0)).placeSketch(outline(z0), outline(z_top)).loft()


def module_features(p: EnclosureParams) -> tuple[cq.Workplane, cq.Workplane]:
    """What the lid gains and loses for the screen module, drawn flat."""
    inner = -p.lid_th
    add = [window_funnel(p, p.mod_window_rim, inner + 0.5)]
    cuts = [window_funnel(p, 0.0, 1.0)]
    for sx in (-0.5, 0.5):
        for sy in (-0.5, 0.5):
            x, y = sx * p.mod_hole_pitch_x, sy * p.mod_hole_pitch_y
            add.append(cylinder_from_z(x, y, -p.mod_depth, p.mod_depth + inner + 0.5, p.mod_boss_d))
            cuts.append(
                cylinder_from_z(x, y, -p.mod_depth - 1.0, p.mod_depth + 1.0 - p.mod_boss_skin, p.mod_boss_tap_d)
            )

    cuts.append(cylinder_from_z(p.mod_enc_x, 0.0, -20.0, 30.0, p.mod_knob_hole_d))
    body_top = p.mod_enc_body_h + p.mod_enc_body_gap - p.mod_depth
    cuts.append(box_from_z(p.mod_enc_x, 0.0, -20.0, p.mod_enc_body, p.mod_enc_body, 20.0 + body_top))
    for side, text in ((1.0, "BAK"), (-1.0, "CON")):
        cuts.append(
            pill(p.mod_btn_x, side * p.cap_y, -20.0, p.cap_size_x + 2 * p.cap_gap, p.cap_size_y + 2 * p.cap_gap, 30.0)
        )
        cuts.append(label(text, p.mod_btn_x, side * 19.4, 4.2, p))
    return fuse_all(add), fuse_all(cuts)


def build_controls(p: EnclosureParams) -> cq.Workplane:
    lid = lid_blank(p, left=True)
    x, top = p.js_center_x, p.left_top
    # Upright, like the stick on the floor below, and not square to the slope.
    lid = lid.cut(cylinder_from_z(x, p.js_center_y, -1.0, 100.0, p.js_opening_d))
    r, c = p.js_opening_d / 2.0, p.js_opening_chamfer
    slope = p.left_top(1.0) - p.left_top(0.0)
    ry = r * hypot(1.0, slope)
    thumb = (
        cq.Workplane("XY", origin=(0, -c * slope, -c)).ellipse(r, ry)
        .workplane(offset=c + 0.5).center(0, (c + 0.5) * slope).ellipse(r + c + 0.5, ry + c + 0.5)
        .loft()
    )
    lid = lid.cut(on_lid(thumb, x, p.js_center_y, top))
    add, cuts = module_features(p)
    return lid.union(on_lid(add, x, p.mod_center_y, top)).cut(on_lid(cuts, x, p.mod_center_y, top))


def build_keypad(p: EnclosureParams) -> cq.Workplane:
    opening = rounded_rect_prism(0, 0, -6.0, p.kp_body_cut_x, p.kp_body_cut_y, p.kp_body_cut_r, 10.0)
    holes = []
    for sx in (-0.5, 0.5):
        for sy in (-0.5, 0.5):
            x, y = sx * p.kp_mount_pitch_x, sy * p.kp_mount_pitch_y
            # Keep material around the four screws, also inside the corners.
            opening = opening.cut(cylinder_from_z(x, y, -10.0, 20.0, 7.6))
            holes.append(cylinder_from_z(x, y, -10.0, 20.0, p.kp_mount_hole_d))
    seat = rounded_rect_prism(0, 0, -p.kp_recess_depth, p.kp_outer_x, p.kp_outer_y, p.kp_outer_r, 4.0)
    tool = fuse_all([opening, seat, *holes])
    lid = lid_blank(p, left=False).cut(on_lid(tool, p.kp_center_x, p.kp_center_y, p.right_top))
    return lid.cut(on_lid(label("o3Chords", 0.0, 0.0, 9.5, p), p.kp_center_x, 105.0, p.right_top))


def build_button(p: EnclosureParams) -> cq.Workplane:
    """Cap for BAK and CON, standing on its flange as it is printed."""
    length = p.mod_depth - p.mod_btn_h + p.cap_proud
    cap = pill(0, 0, 0, p.cap_size_x, p.cap_size_y, length).faces(">Z").edges().fillet(0.7)
    flange = rounded_rect_prism(0, 0, 0, p.cap_flange_x, p.cap_flange_y, 2.0, p.cap_flange_h)
    return cap.union(flange)


def build_fit_test(p: EnclosureParams, controls: cq.Workplane) -> cq.Workplane:
    """The module's part of the left lid, laid flat with the outer face down."""
    x, y = p.js_center_x, p.mod_center_y
    angle = degrees(atan(p.left_top(1.0) - p.left_top(0.0)))
    flat = controls.translate((-x, -y, -p.left_top(y))).rotate((0, 0, 0), (1, 0, 0), -angle)
    piece = flat.intersect(box_from_z(0, 0, -20.0, 66.0, 44.0, 30.0))
    return piece.rotate((0, 0, 0), (1, 0, 0), 180)


def build_models(p: EnclosureParams | None = None) -> dict[str, cq.Workplane]:
    p = p or EnclosureParams()
    controls = build_controls(p)
    return {
        "base": build_base(p),
        "controls": controls,
        "keypad": build_keypad(p),
        "button": build_button(p),
        "fit_test": build_fit_test(p, controls),
    }


def export_models(models: dict[str, cq.Workplane], outdir: Path, fmt: str) -> None:
    for kind in ("stl", "step"):
        if fmt in {kind, "both"}:
            (outdir / kind).mkdir(parents=True, exist_ok=True)
            for name, model in models.items():
                path = str(outdir / kind / f"{name}.{kind}")
                if kind == "stl":
                    exporters.export(model, path, tolerance=0.02, angularTolerance=0.15)
                else:
                    exporters.export(model, path)


def show_models(models: dict[str, cq.Workplane], port: int | None = None) -> None:
    from ocp_vscode import show

    show(
        *models.values(),
        names=list(models.keys()),
        axes=True,
        grid=True,
        collapse=1,
        port=port,
    )


def print_model_bounds(models: dict[str, cq.Workplane]) -> None:
    for name, model in models.items():
        bb = model.val().BoundingBox()
        print(f"{name}: x={bb.xlen:.2f} y={bb.ylen:.2f} z={bb.zlen:.2f}")


def run_once(args: argparse.Namespace) -> int:
    models = build_models()
    if args.part != "all":
        models = {args.part: models[args.part]}

    if args.format != "none":
        export_models(models, Path(args.outdir), args.format)

    if args.viewer:
        show_models(models, port=args.viewer_port)

    print_model_bounds(models)
    return 0


def _snapshot_mtimes(paths: list[Path]) -> dict[Path, int | None]:
    mtimes: dict[Path, int | None] = {}
    for path in paths:
        try:
            mtimes[path] = path.stat().st_mtime_ns
        except FileNotFoundError:
            mtimes[path] = None
    return mtimes


def watch_loop(raw_argv: list[str], poll_interval: float) -> int:
    script_path = Path(__file__).resolve()
    watch_paths = [script_path]
    child_argv: list[str] = []

    skip_next = False
    for i, arg in enumerate(raw_argv):
        if skip_next:
            skip_next = False
            continue
        if arg == "--watch":
            continue
        if arg.startswith("--watch-poll="):
            continue
        if arg == "--watch-poll":
            skip_next = True
            continue
        child_argv.append(arg)

    snapshot = _snapshot_mtimes(watch_paths)
    print(f"watching {script_path} (poll={poll_interval:.2f}s)", flush=True)
    print("press Ctrl-C to stop", flush=True)

    while True:
        result = subprocess.run([sys.executable, str(script_path), *child_argv], check=False)
        try:
            while True:
                time.sleep(poll_interval)
                current = _snapshot_mtimes(watch_paths)
                if current != snapshot:
                    snapshot = current
                    print("\nchange detected, rerunning...\n", flush=True)
                    break
        except KeyboardInterrupt:
            return result.returncode


def main() -> None:
    parser = argparse.ArgumentParser(description="CadQuery enclosure model for o3Chords.")
    parser.add_argument("--part", choices=["base", "controls", "keypad", "button", "fit_test", "all"], default="all")
    parser.add_argument("--format", choices=["none", "step", "stl", "both"], default="both")
    parser.add_argument("--outdir", default=str(Path(__file__).resolve().parent))
    parser.add_argument("--viewer", action="store_true", help="Send the model to OCP CAD Viewer.")
    parser.add_argument("--viewer-port", type=int, default=None, help="Optional OCP CAD Viewer port.")
    parser.add_argument("--watch", action="store_true", help="Rerun the script when this file changes.")
    parser.add_argument("--watch-poll", type=float, default=0.75, help="Watch polling interval in seconds.")
    args = parser.parse_args()

    if args.watch:
        raise SystemExit(watch_loop(sys.argv[1:], args.watch_poll))

    raise SystemExit(run_once(args))


if __name__ == "__main__":
    main()
