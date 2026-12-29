"""Check the case against simple models of the parts that go inside it.

    python3 enclosure/tools/check_fit.py

Every printed part has to be one valid solid, no two things may overlap, and
the pairs listed in GAPS need at least that much air between them.
"""

import sys
from concurrent.futures import ThreadPoolExecutor
from itertools import combinations
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from enclosure import (  # noqa: E402
    EnclosureParams, box_from_z, build_models, cylinder_from_z, fuse_all, on_lid, rounded_rect_prism,
)


def hardware(p: EnclosureParams) -> dict:
    top = -p.mod_depth  # upper face of the module's board
    board = box_from_z(0, 0, top - p.mod_board_th, p.mod_board_x, p.mod_board_y, p.mod_board_th)
    for sx in (-0.5, 0.5):
        for sy in (-0.5, 0.5):
            board = board.cut(cylinder_from_z(sx * p.mod_hole_pitch_x, sy * p.mod_hole_pitch_y, -20, 40, 3.2))
    module = {
        "board": board,
        "glass": box_from_z(-10.6, -0.2, top, 34.5, 23.4, 1.9),
        "flex": box_from_z(-10.6, -12.3, top, 15.0, 8.6, 2.4),
        "encoder": box_from_z(p.mod_enc_x, 0, top, 12.0, 12.0, p.mod_enc_body_h),
        "knob": cylinder_from_z(p.mod_enc_x, 0, top + p.mod_enc_body_h + 0.5, 17.0, p.mod_knob_d),
        "switches": fuse_all([
            box_from_z(p.mod_btn_x, s * p.mod_btn_y, top, 6.0, 3.6, p.mod_btn_h) for s in (-1, 1)
        ]),
        # 9 pins soldered from below, with a jumper housing on them
        "header": box_from_z(-11.0, 15.77, top - p.mod_board_th - 17.0, 23.0, 2.6, 17.0),
    }
    placed = {k: on_lid(v, p.js_center_x, p.mod_center_y, p.left_top) for k, v in module.items()}

    jx, jy = p.js_center_x, p.js_center_y
    z = p.floor_th + p.js_support_h
    placed["joystick"] = fuse_all([
        box_from_z(jx, jy, z, p.js_board_x, p.js_board_y, 1.6),
        box_from_z(jx, jy, z + 1.6, 18.0, 18.0, 11.0),
        cylinder_from_z(jx, jy, z + 12.6, 16.0, 24.0),
    ])
    placed["keypad unit"] = on_lid(
        fuse_all([box_from_z(0, 0, -7.2, 60.0, 47.0, 8.0), rounded_rect_prism(0, 0, -1.0, 69.0, 65.5, 4.0, 3.0)]),
        p.kp_center_x, p.kp_center_y, p.right_top,
    )
    placed["carrier"] = box_from_z(
        p.carrier_origin_x + p.carrier_x / 2, p.outer_y / 2,
        p.floor_th + p.carrier_standoff_h, p.carrier_x, p.carrier_y, 18.0,
    )
    return placed


# least air, in mm
GAPS = {
    ("controls", "glass"): 0.5,
    ("controls", "encoder"): 0.4,
    ("controls", "knob"): 0.5,
    ("controls", "switches"): 0.5,
    ("base", "board"): 1.0,
    ("base", "header"): 2.0,
    ("BAK", "knob"): 1.0,
    ("CON", "knob"): 1.0,
    ("BAK", "encoder"): 1.0,
    ("joystick", "header"): 2.0,
    ("joystick", "board"): 2.0,
    ("controls", "joystick"): 0.5,
}
TOUCHING = {("controls", "board"), ("base", "joystick"), ("base", "carrier"), ("keypad", "keypad unit")}


def main() -> int:
    p = EnclosureParams()
    models = build_models(p)
    bad = []
    for name, model in models.items():
        if len(model.solids().vals()) != 1 or not model.val().isValid():
            bad.append(f"{name} is not one valid solid")

    rest = p.mod_btn_h - p.mod_depth
    things = {k: models[k] for k in ("base", "controls", "keypad")}
    for name, side in (("BAK", 1), ("CON", -1)):
        cap = models["button"].translate((p.mod_btn_x, side * p.cap_y, rest))
        things[name] = on_lid(cap, p.js_center_x, p.mod_center_y, p.left_top)
    things |= hardware(p)

    def measure(pair):
        a, b = (things[n].val() for n in pair)
        gap = a.distance(b)
        overlap = 0.0 if gap > 1e-4 else things[pair[0]].intersect(things[pair[1]]).val().Volume()
        return pair, gap, overlap

    inside = {"board", "glass", "flex", "encoder", "knob", "switches", "header"}
    pairs = [q for q in combinations(things, 2) if not set(q) <= inside]
    with ThreadPoolExecutor(8) as pool:
        results = list(pool.map(measure, pairs))
    for pair, gap, overlap in results:
        need = GAPS.get(pair, GAPS.get(pair[::-1]))
        if overlap > 0.01:
            bad.append(f"{pair[0]} and {pair[1]} overlap by {overlap:.2f} mm3")
        elif need is not None:
            print(f"{pair[0]:>9} - {pair[1]:<11} {gap:5.2f} mm (at least {need})")
            if gap < need:
                bad.append(f"{pair[0]} and {pair[1]}: {gap:.2f} mm, needs {need}")
    for line in bad:
        print("FAIL", line)
    print("ok" if not bad else f"{len(bad)} problems")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
