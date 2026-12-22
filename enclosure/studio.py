"""Studio variant. Coordinates in mm. Y points towards the rear USB port."""
from itertools import combinations
from math import atan, degrees
from pathlib import Path

from enclosure import (
    EnclosureParams, build_base, cq, cylinder_from_z, export_models,
    lid_tongue, rounded_rect_prism, sloped_slab,
)

p = EnclosureParams()
OLED = (22, 87)
ENCODER = (51, 87)
ENCODER_D = 7.3  # threaded M7 bushing
BUTTONS = [(13, 60), (57, 60)]
BUTTON_D = 6.3


def drill(x, y, d, z=-10, length=20):
    return cylinder_from_z(x, y, z, length, d)


def panel_cut(lid, center, top, tool):
    """Tool in local tangent plane, z=0 at the outer skin."""
    x, y = center
    angle = degrees(atan(top(1) - top(0)))
    return lid.cut(tool.rotate((0, 0, 0), (1, 0, 0), angle).translate((x, y, top(y))))


def blank(left):
    top = p.left_top if left else p.right_top
    under = p.left_under if left else p.right_under
    x = 0 if left else p.right_lid_x0
    w = p.left_lid_width - p.seam if left else p.right_lid_width
    lid = sloped_slab(x, w, 0, p.outer_y, top(0), top(p.outer_y), p.lid_th)
    rim = lid_tongue(p.wall if left else p.right_zone_x0,
                     p.left_w if left else p.right_w, under, p)
    for x, y in (p.left_screw_positions() if left else p.right_screw_positions()):
        rim = rim.cut(drill(x, y, p.screw_od + 1, -1, 100))
        lid = lid.cut(drill(x, y, p.screw_clear_d, -1, 100))
        lid = lid.cut(drill(x, y, 6.3, top(y) - 1.45))
    return lid.union(rim)


def controls():
    lid = blank(True)
    # Vertical shaft mounted on the floor, independent of the slope.
    lid = lid.cut(drill(p.js_center_x, p.js_center_y, 27, -1, 80))
    for center, diameter in [(ENCODER, ENCODER_D), *[(b, BUTTON_D) for b in BUTTONS]]:
        lid = panel_cut(lid, center, p.left_top, drill(0, 0, diameter))

    window = rounded_rect_prism(0, p.oled_window_offset_y, -6,
                                p.oled_window_x, p.oled_window_y, 1, 10)
    glass = rounded_rect_prism(0, 0, -6, p.oled_bezel_x + .4, p.oled_bezel_y + .4, 1, 4.65)
    lid = panel_cut(lid, OLED, p.left_top, window.union(glass))
    for sx in (-1, 1):
        for sy in (-1, 1):
            tool = drill(sx*p.oled_hole_pitch_x/2, sy*p.oled_hole_pitch_y/2, p.oled_screw_clear_d)
            lid = panel_cut(lid, OLED, p.left_top, tool)
    return lid


def keypad():
    # Keep material around all four fasteners, including the inside corners.
    opening = rounded_rect_prism(0, 0, -6, p.kp_body_cut_x, p.kp_body_cut_y, 3.2, 10)
    holes = []
    for sx in (-1, 1):
        for sy in (-1, 1):
            x, y = sx*p.kp_mount_pitch_x/2, sy*p.kp_mount_pitch_y/2
            opening = opening.cut(drill(x, y, 7.6))
            holes.append(drill(x, y, p.kp_mount_hole_d))
    seat = rounded_rect_prism(0, 0, -1, p.kp_outer_x, p.kp_outer_y, p.kp_outer_r, 4)
    tool = opening.union(seat)
    for hole in holes:
        tool = tool.union(hole)
    return panel_cut(blank(False), (p.kp_center_x, p.kp_center_y), p.right_top, tool)


def assembly():
    base = build_base(p)
    # Trim the flat tops of the original posts flush with each seating plane.
    for x, width, under in [(p.wall, p.left_w, p.left_under),
                            (p.right_zone_x0, p.right_w, p.right_under)]:
        base = base.cut(sloped_slab(x, width, 0, p.outer_y,
                                    under(0)+10, under(p.outer_y)+10, 10))
    return dict(base=base, controls=controls(), keypad=keypad())


if __name__ == '__main__':
    parts = assembly()
    for name, part in parts.items():
        assert len(part.solids().vals()) == 1 and part.val().isValid(), name
    for a, b in combinations(parts.values(), 2):
        assert a.intersect(b).val().Volume() < 1e-5
    export_models(parts, Path(__file__).resolve().parent / 'studio', 'both')
