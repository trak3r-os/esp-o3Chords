#!/usr/bin/env python3
"""Lay every OLED screen out on one PNG, labelled, for a visual review.

Usage: python3 test/tools/contact_sheet.py out.png [name...] [--scale N] [--cols N]
Runs test/build/screen_dump --raw (build it first) and draws what it prints;
names pick screens, as they do for screen_dump. With --film N, N successive
frames of one screen that moves. Needs Pillow.
"""
import argparse
import pathlib
import subprocess

from PIL import Image, ImageDraw

LIT, DARK = (214, 238, 255), (8, 10, 14)
PAGE, LABEL = (38, 41, 48), (150, 160, 175)
MARGIN, LABEL_HEIGHT = 14, 16


def frames(text):
    """(name, rows) for each '== name' block of `screen_dump --raw`."""
    name, rows = None, []
    for line in text.splitlines():
        if line.startswith("== "):
            if name:
                yield name, rows
            name, rows = line[3:], []
        elif line:
            rows.append(line)
    if name:
        yield name, rows


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("out")
    parser.add_argument("names", nargs="*", default=[])
    parser.add_argument("--scale", type=int, default=2, help="output pixels per OLED pixel")
    parser.add_argument("--cols", type=int, default=5)
    parser.add_argument("--film", type=int, metavar="N", help="N frames of the one screen named")
    parser.add_argument("--dump", help="path to the screen_dump binary")
    args = parser.parse_args()

    root = pathlib.Path(__file__).resolve().parents[2]
    dump = args.dump or root / "test" / "build" / "screen_dump"
    what = ["--film", args.names[0], str(args.film)] if args.film else ["--raw", *(args.names or ["all"])]
    raw = subprocess.run([str(dump), *what],
                         capture_output=True, text=True, check=True).stdout
    screens = list(frames(raw))
    if not screens:
        raise SystemExit("no such screen; run screen_dump without arguments for the list")

    w, h = len(screens[0][1][0]) * args.scale, len(screens[0][1]) * args.scale
    cols = min(args.cols, len(screens))
    lines = (len(screens) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * (w + MARGIN) + MARGIN,
                              lines * (h + LABEL_HEIGHT + MARGIN) + MARGIN), PAGE)
    draw = ImageDraw.Draw(sheet)
    for i, (name, rows) in enumerate(screens):
        x = MARGIN + (i % cols) * (w + MARGIN)
        y = MARGIN + (i // cols) * (h + LABEL_HEIGHT + MARGIN)
        draw.text((x, y), name, fill=LABEL)
        panel = Image.new("RGB", (len(rows[0]), len(rows)), DARK)
        panel.putdata([LIT if ch == "#" else DARK for row in rows for ch in row])
        sheet.paste(panel.resize((w, h), Image.NEAREST), (x, y + LABEL_HEIGHT))
    sheet.save(args.out, optimize=True)
    print(f"{args.out}: {len(screens)} screens")


if __name__ == "__main__":
    main()
