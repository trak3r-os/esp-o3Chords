---
name: oled-mockup
description: Build a pixel-exact mockup sheet for this project's 128x64 monochrome OLED and publish it as an Artifact. The page draws each screen through a JavaScript port of the firmware's own framebuffer, primitives and kFont5x7 glyph table, so what it shows is what the panel would light up. Use when asked to see, mock up, review, compare or spec any OLED screen or UI layout - "show me how the screen would look", "mock up the joystick screens", "give me the 128x64 mockups", "what would this look like on the display" - or when proposing a UI change whose value depends on how it reads at 21 characters per row.
---

# OLED mockups

Produces a page of panel simulations with zoom and page/cell/pixel grid
overlays, plus a caption per screen listing the draw calls that make it. Not
sketches: the font bytes, the framebuffer layout and the primitives come from
the firmware, so a label that would overflow or a glyph the font lacks shows up
here rather than on hardware.

To look at a screen that already exists, `test/build/screen_dump <name>` and
`test/tools/contact_sheet.py` draw it with the firmware's own code; use this
skill for screens that do not exist yet.

## Workflow

**1. Read the real renderer before drawing anything.** Open
`src/ui/production_render.cpp`, `src/ui/joystick_screens.cpp` and
`src/ui/widgets.h`, and copy the geometry you find: which row each element sits
on, the width it has, which helper right-flushes a value. A mockup that invents its layout is worse than
no mockup, because it will be believed. Where you deliberately change the
layout, say so in that screen's `desc`.

**2. Write a screens file.** One object per screen, in a `const screens = [...]`
array. See `assets/example-screens.js`.

```js
const screens = [
  {
    id: 'play',                    // unique slug
    title: 'PLAY',                 // heading beside the panel
    badge: 'home',                 // small qualifier chip
    tag: 'new',                    // 'new' | 'kept' | 'updated' - colours the chip
    desc: "One or two sentences. HTML allowed. Say what changed and why, and
           name the code it comes from.",
    calls: [                       // [primitive, what it draws]
      ['valueBar(55, selected)', 'what the encoder edits'],
    ],
    draw(o) { /* issue the same calls the firmware would */ },
  },
];
```

**3. Build.** From the skill directory, or with absolute paths:

```bash
python3 .claude/skills/oled-mockup/scripts/build.py \
  --screens <screens.js> \
  --out <output.html> \
  --title "<Artifact name>" \
  --font-source src/drivers/oled_framebuffer.cpp \
  --meta "SSD1315 128&times;64 mono &middot; 8 pages of 8&nbsp;px" \
  --intro <optional-fragment.html> --footer <optional-fragment.html>
```

The glyph table **and its character bounds** are read out of the source, so if
the firmware gains or loses glyphs the mockups follow. The build fails loudly
if the table does not parse cleanly or the bounds disagree with its size —
that failure is a real finding about the font, not a script bug to work
around. `--font-symbol` and `--glyph-bytes` cover a different table.

Write the output and the screens file to the scratchpad directory unless asked
otherwise; they are build inputs, not project files.

**4. Publish with the Artifact tool**, passing the built HTML as `file_path`.
Redeploy to the same path to keep the URL. Give the artifact a favicon on its
first publish and a short `description`.

## Primitives

Faithful ports, same names and argument order as the C++ where they exist.
`o` is the `Oled` instance handed to `draw`.

| Call | Draws |
|---|---|
| `o.text(x, y, text, font, ink)` | proportional text at any pixel; returns the next x. Fonts `TINY` (5 px capitals), `BODY` (5x7), `TITLE` (14 px), `HERO` (21 px), the last two smoothed; inks `ON`, `OFF`, `INVERT` |
| `textWidth(text, font)` / `fontHeight(font)` | measure before placing |
| `o.rect(x, y, w, h, ink)` / `o.line(x0, y0, x1, y1, ink)` / `o.plot(x, y, ink)` | blocks, lines, one pixel; all clip at the edges |
| `o.drawText(x, page, text, invert)`, `o.drawText2x`, `o.hline`, `o.vline`, `o.fillRect`, `o.fillLine` | the older page-addressed calls: 6 px cells on 8 px pages |

Symbols are strings to concatenate: `FLAT`, `SHARP`, `DEGREE`, `TRIANGLE`,
`HALF_DIM`, `MINOR`, `TO`, `LEFT`, `RIGHT`, `UP`, `DOWN`.

Helpers ported from `widgets.cpp` and `production_render.cpp`, which you should
prefer over raw calls so the mockup inherits the firmware's own spacing rules:

| Helper | Use |
|---|---|
| `header(o, title, caption)` | title, small caption on the right, rule underneath |
| `valueBar(o, y, label, value, selected, width)` | one 9 px row, value reserved first, label yields |
| `chip(o, x, y, text, style)` | `'plain'`, `'outline'` (armed, latched), `'filled'` (in force) |
| `textRight` / `textCenter` / `textFit` | aligned or shortened text |
| `chord(o, x, y, symbol, size)` / `chordFit(o, x, baseline, maxWidth, symbol, largest)` | chord symbols with a large root and real accidentals |
| `piano(o, y, notes)` | mini keyboard with a marker over each MIDI note |
| `stick(o, cx, cy, direction)` / `dial(o, cx, labels, {active, outlined, thumb})` | the stick and its eight outcomes; directions `0=E,1=NE,2=N,3=NW,4=W,5=SW,6=S,7=SE` |
| `panel` / `frame` / `circle` / `disc` / `dottedH` / `dottedV` / `levelBar` / `scrollbar` | shapes and gauges |
| `menuScreen(o, title, section, rows, selected)` | a menu: six rows, selection third from the top |
| `numberScreen(o, title, section, value, unit, min, max)` / `choiceScreen(o, title, section, before, value, after, index, count)` | the two edit screens |

## Rules that keep it honest

- **Text is proportional; measure it.** Check `x + textWidth(text, font) <= 128`
  with the longest real value. Around 21 characters of `BODY` fill a row.
- **One filled bar or chip per idea.** Filled means the encoder holds it or it
  is in force, outlined means armed or latched, everything else stays plain.
- **Header text sits at y 0, the body starts at y 10, footer text at y 56.**
- **Only glyphs in the table exist.** Anything else renders `?`. Check the
  bounds the build reports before using a symbol. `TINY` has capitals only.
- **Show the panel at rest.** A screen whose information only appears while a
  control is held is the failure mode these mockups exist to catch.
- Where a value is unknown, use a plausible real one and never `lorem`
  placeholders; the point is judging legibility at real widths.

## Verifying before publishing

For a screen with tight geometry, port the same draw calls into a throwaway
Python script that dumps the framebuffer as ASCII (`#`/`.` per pixel) and read
it. It catches collisions and overflows that eyeballing the code does not, and
it costs one command.
