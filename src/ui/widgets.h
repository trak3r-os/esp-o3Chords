#pragma once

#include "drivers/oled_ssd13xx.h"

#include <cstdint>

// The parts every screen is assembled from. One rule holds across the whole
// interface: a filled bar or chip is what the encoder is holding, or the
// choice in force; everything else is plain light on dark.
namespace ui {

using drivers::OledSsd13xx;
using drivers::fb::Font;
using drivers::fb::Ink;

constexpr int kScreenWidth = 128;
constexpr int kScreenHeight = 64;
constexpr int kBarHeight = 9;    // a filled row: 7 px of text and its margins
constexpr int kBodyTop = 10;     // first row below the header
constexpr int kFooterY = 56;     // text row at the bottom of a screen

using drivers::fb::text_width;
// `right` is the first column after the text, so 128 is flush to the edge.
void text_right(OledSsd13xx& oled, int right, int y, const char* text,
                Font font = Font::kBody, Ink ink = Ink::kOn);
void text_center(OledSsd13xx& oled, int center_x, int y, const char* text,
                 Font font = Font::kBody, Ink ink = Ink::kOn);
// Drops characters from the end until the text fits. Returns the width used.
int text_fit(OledSsd13xx& oled, int x, int y, int max_width, const char* text,
             Font font = Font::kBody, Ink ink = Ink::kOn);

void pixel(OledSsd13xx& oled, int x, int y, Ink ink = Ink::kOn);
// Filled and outlined boxes with the corner pixels left out.
void panel(OledSsd13xx& oled, int x, int y, int w, int h, Ink ink = Ink::kOn);
void frame(OledSsd13xx& oled, int x, int y, int w, int h, Ink ink = Ink::kOn);
void circle(OledSsd13xx& oled, int cx, int cy, int r, Ink ink = Ink::kOn);
void disc(OledSsd13xx& oled, int cx, int cy, int r, Ink ink = Ink::kOn);
void dotted_hline(OledSsd13xx& oled, int x0, int x1, int y, int step = 2);
void dotted_vline(OledSsd13xx& oled, int x, int y0, int y1, int step = 2);
// `columns` holds one byte per column, least significant bit at the top.
void icon(OledSsd13xx& oled, int x, int y, const uint8_t* columns, int count,
          Ink ink = Ink::kOn);

// A word that may be the one in force: plain, outlined or filled.
enum class ChipStyle : uint8_t { kPlain, kOutline, kFilled };
int chip_width(const char* text, Font font = Font::kBody);
void chip(OledSsd13xx& oled, int x, int y, const char* text, ChipStyle style,
          Font font = Font::kBody);

// Title on the left, a small caption on the right if it fits, a rule underneath.
void header(OledSsd13xx& oled, const char* title, const char* caption = nullptr);
// The selection bar: label left, value right, filled across the screen.
void value_bar(OledSsd13xx& oled, int y, const char* label, const char* value,
               bool selected, int width = kScreenWidth);
void scrollbar(OledSsd13xx& oled, int y, int h, int first, int visible, int total);
// Bar from x to x+w that fills from the left, or from its middle for a range
// that has a negative side.
void level_bar(OledSsd13xx& oled, int x, int y, int w, int h, int value,
               int min, int max);

// Chord symbols: large root, raised accidental, smaller quality, with real
// flat, sharp and degree signs. `size` is the root's font.
int chord_width(const char* symbol, Font size);
int chord(OledSsd13xx& oled, int x, int y, const char* symbol, Font size,
          Ink ink = Ink::kOn);
// Largest of the fonts from `largest` down that fits `max_width`; the symbol
// stands on `baseline` (the first row under it). Returns the width used.
int chord_fit(OledSsd13xx& oled, int x, int baseline, int max_width,
              const char* symbol, Font largest);
// An engine quality name as it is written after a root: "dom7" is "7".
const char* quality_label(const char* value);
// The same with real flat signs, and a small 'm' in the font that only has
// capitals: there "M7" would be another chord.
void quality_text(const char* value, Font font, char* out, size_t out_size);
// "viio7" with a degree sign, "b" and "#" as accidentals.
void degree_text(const char* degree, char* out, size_t out_size);

// 32 white keys across the screen, with a marker over every sounding note.
void piano(OledSsd13xx& oled, int y, const uint8_t* notes, uint8_t count);
constexpr int kPianoHeight = 15;

// The stick and its eight outcomes, laid out as they are pushed: labels
// indexed 0 = E counter-clockwise to 7 = SE, empty ones skipped.
struct DialState {
  int8_t active = -1;     // filled
  uint8_t outlined = 0;   // bit per direction: armed or latched
  int8_t thumb = -1;      // where the stick is
  bool keys = false;      // keys 1-9 stand in for it: draw them instead
};
// The direction of keys 1-9 while they are the stick, a compass round 5.
constexpr int8_t kKeyCompass[9] = {3, 2, 1, 4, -1, 0, 5, 6, 7};
constexpr int kDialRadius = 9;
void dial(OledSsd13xx& oled, int cx, const char* const labels[8], const DialState& state);
// Just the ring and the thumb.
void stick(OledSsd13xx& oled, int cx, int cy, int8_t direction);
// Keys 1-9 in the same place, the one that is pushed filled.
void key_compass(OledSsd13xx& oled, int cx, int cy, int8_t direction);

}  // namespace ui
