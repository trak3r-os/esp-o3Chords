# Enclosure

A 3D-printable case for the parts of the [parts list](../README.md#hardware),
modelled in [CadQuery](https://cadquery.readthedocs.io). Outside it measures
169 × 120 × 56 mm.

> **Not printed yet.** The case has been checked in CAD against simple models of
> the parts. Print `fit_test` first and try your screen module on it.

| Part | Print | What it holds |
|------|:-----:|------|
| [`fit_test`](stl/fit_test.stl) | first | Only the part of the control panel that touches the screen module, about 8 g |
| [`base`](stl/base.stl) | 1 | Electronics, joystick, USB-C opening |
| [`controls`](stl/controls.stl) | 1 | Left panel: screen module and joystick opening |
| [`keypad`](stl/keypad.stl) | 1 | Right panel: 4×4 keypad (Adafruit PID 3844) |
| [`button`](stl/button.stl) | 2 | Caps for BAK and CON |

The same parts are in [`step/`](step/) for other CAD programs.

| Exploded view | Control panel |
|:---:|:---:|
| ![Case, exploded view](../docs/images/enclosure_exploded.png) | ![Control panel](../docs/images/enclosure_controls.png) |

## Print

- Base on its floor, both panels with the outer face down, caps on their wide end.
- Supports only in the shallow recess of the keypad panel.
- The base needs a 180 mm bed.

## Assemble

| Where | Screws |
|-------|--------|
| Screen module, from inside the panel | 4 × self-tapping for plastic, 3 × 6 mm. Longer ones come out at the front |
| Joystick and electronics carrier, on the base | 8 × the same |
| Panels | 8 × self-tapping for plastic, 3 × 10 mm, head up to 6 mm |
| Keypad | 4 × M3 × 8 mm with nuts |

1. Solder the pins of the screen module on its back.
2. Drop the two caps into the control panel from inside.
3. Lay the module over them, knob through its hole, and screw it down.

## The screen module

Seen from the front, with the row of pins at the top. Positions are from the
centre of the four holes, heights from the top of the board.

| Measure | Value | Where it comes from |
|---------|-------|---------------------|
| Board | 65.2 × 35.1 mm | [Seller](https://www.bitsandparts.nl/en/display-oled-128x160-1.3-inch-i2c-white-with-ec11-rotary-encoder-p1931809) |
| Holes | 3.2 mm at 59.5 × 29.5 mm | [Seller](https://www.hestore.eu/en/prod_10048023.html) |
| Centre of the lit area | 10.7 mm left, 1.7 mm up | Product photo |
| Encoder shaft | 21.0 mm right, on the centre line | Product photo |
| Push switches | 20.8 mm right, 12.0 mm up and down | Product photo |
| Encoder body | 5.0 mm high | Product photo |
| Push switches | 2.5 mm high | Product photo |

The photo figures are good to about 0.4 mm, and the openings allow for that. If
your module differs, change the `mod_…` values in [`enclosure.py`](enclosure.py).

The joystick (32 × 24 mm, holes at 27 × 19 mm) and the hole pattern of the
keypad (60.5 × 57 mm) also vary between sellers. Compare yours before printing
the base and the keypad panel.

## Change it

```bash
pip install cadquery
python3 enclosure/enclosure.py                     # writes stl/ and step/
python3 enclosure/enclosure.py --part fit_test
python3 enclosure/tools/check_fit.py               # overlaps and clearances
python3 enclosure/tools/render.py hero out.png 1440 1238 64   # pictures, needs bpy
```

## Previous cases

The case for separate parts (0.96" OLED, panel encoder, two buttons) is on the
[`design/studio`](https://github.com/trak3r-os/esp-o3Chords/tree/design/studio/enclosure)
branch.

## License

The enclosure design is part of o3Chords and is licensed under
[CC BY-NC-SA 4.0](https://creativecommons.org/licenses/by-nc-sa/4.0/), like
the rest of the project: free to print and modify for non-commercial use, with
credit, and modified designs shared under the same licence. The lettering is
Barlow Condensed, under the [SIL Open Font License](fonts/OFL.txt).
