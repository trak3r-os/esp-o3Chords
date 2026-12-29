#include "ui/widgets.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace ui {
namespace fb = drivers::fb;

void text_right(OledSsd13xx& oled, int right, int y, const char* text, Font font, Ink ink) {
  oled.text(right - text_width(text, font), y, text, font, ink);
}

void text_center(OledSsd13xx& oled, int center_x, int y, const char* text, Font font, Ink ink) {
  oled.text(center_x - text_width(text, font) / 2, y, text, font, ink);
}

int text_fit(OledSsd13xx& oled, int x, int y, int max_width, const char* text, Font font, Ink ink) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%s", text);
  size_t len = std::strlen(buf);
  while (len && text_width(buf, font) > max_width) buf[--len] = '\0';
  while (len && buf[len - 1] == ' ') buf[--len] = '\0';
  oled.text(x, y, buf, font, ink);
  return text_width(buf, font);
}

void pixel(OledSsd13xx& oled, int x, int y, Ink ink) { oled.rect(x, y, 1, 1, ink); }

void panel(OledSsd13xx& oled, int x, int y, int w, int h, Ink ink) {
  oled.rect(x + 1, y, w - 2, h, ink);
  oled.rect(x, y + 1, 1, h - 2, ink);
  oled.rect(x + w - 1, y + 1, 1, h - 2, ink);
}

void frame(OledSsd13xx& oled, int x, int y, int w, int h, Ink ink) {
  oled.rect(x + 1, y, w - 2, 1, ink);
  oled.rect(x + 1, y + h - 1, w - 2, 1, ink);
  oled.rect(x, y + 1, 1, h - 2, ink);
  oled.rect(x + w - 1, y + 1, 1, h - 2, ink);
}

void circle(OledSsd13xx& oled, int cx, int cy, int r, Ink ink) {
  int x = r, y = 0, error = 1 - r;
  while (x >= y) {
    for (const int sx : {-1, 1})
      for (const int sy : {-1, 1}) {
        pixel(oled, cx + sx * x, cy + sy * y, ink);
        pixel(oled, cx + sx * y, cy + sy * x, ink);
      }
    ++y;
    if (error < 0) error += 2 * y + 1;
    else error += 2 * (y - --x) + 1;
  }
}

void disc(OledSsd13xx& oled, int cx, int cy, int r, Ink ink) {
  for (int dy = -r; dy <= r; ++dy) {
    int dx = r;
    while (dx * dx + dy * dy > r * r + r / 2) --dx;
    oled.rect(cx - dx, cy + dy, 2 * dx + 1, 1, ink);
  }
}

void dotted_hline(OledSsd13xx& oled, int x0, int x1, int y, int step) {
  for (int x = x0; x <= x1; x += step) pixel(oled, x, y);
}

void dotted_vline(OledSsd13xx& oled, int x, int y0, int y1, int step) {
  for (int y = y0; y <= y1; y += step) pixel(oled, x, y);
}

void icon(OledSsd13xx& oled, int x, int y, const uint8_t* columns, int count, Ink ink) {
  for (int i = 0; i < count; ++i)
    for (int bit = 0; bit < 8; ++bit)
      if ((columns[i] >> bit) & 1) pixel(oled, x + i, y + bit, ink);
}

int chip_width(const char* text, Font font) { return text_width(text, font) + 4; }

void chip(OledSsd13xx& oled, int x, int y, const char* text, ChipStyle style, Font font) {
  const int h = fb::font_height(font) + 2;
  if (style == ChipStyle::kFilled) panel(oled, x, y, chip_width(text, font), h);
  else if (style == ChipStyle::kOutline) frame(oled, x, y, chip_width(text, font), h);
  oled.text(x + 2, y + 1, text, font, style == ChipStyle::kFilled ? Ink::kOff : Ink::kOn);
}

void header(OledSsd13xx& oled, const char* title, const char* caption) {
  oled.text(1, 0, title);
  if (caption && text_width(title) + text_width(caption, Font::kTiny) + 8 < kScreenWidth)
    text_right(oled, 127, 1, caption, Font::kTiny);
  oled.rect(0, 8, kScreenWidth, 1);
}

void value_bar(OledSsd13xx& oled, int y, const char* label, const char* value, bool selected, int width) {
  const Ink ink = selected ? Ink::kOff : Ink::kOn;
  if (selected) panel(oled, 0, y, width, kBarHeight);
  // The value comes first; a long label gives way to it.
  const int right = width - 3;
  const int value_width = std::min(text_width(value), right - 30);
  text_fit(oled, right - value_width, y + 1, value_width, value, Font::kBody, ink);
  text_fit(oled, 3, y + 1, right - value_width - 7, label, Font::kBody, ink);
}

void scrollbar(OledSsd13xx& oled, int y, int h, int first, int visible, int total) {
  if (total <= visible) return;
  dotted_vline(oled, 126, y, y + h - 1);
  const int thumb = std::max(5, h * visible / total);
  const int at = y + (h - thumb) * first / (total - visible);
  oled.rect(125, at, 3, thumb);
}

void level_bar(OledSsd13xx& oled, int x, int y, int w, int h, int value, int min, int max) {
  frame(oled, x, y, w, h);
  if (max <= min) return;
  const int inner = w - 4;
  const auto at = [&](int v) { return (std::clamp(v, min, max) - min) * inner / (max - min); };
  if (min < 0 && max > 0) {
    const int zero = at(0), now = at(value);
    oled.rect(x + 2 + std::min(zero, now), y + 2, std::max(1, now > zero ? now - zero : zero - now), h - 4);
    oled.rect(x + 2 + zero, y - 2, 1, 2);
  } else {
    oled.rect(x + 2, y + 2, at(value), h - 4);
  }
}

// -- Chord symbols ------------------------------------------------------------

// Chord qualities and voicings as they are written after a root.
const char* quality_label(const char* value) {
  static constexpr struct { const char* name; const char* label; } kLabels[] = {
      {"half-dim7", "m7b5"}, {"min-maj7", "mMaj7"}, {"min", "m"}, {"min6", "m6"}, {"min7", "m7"}, {"min9", "m9"},
      {"min11", "m11"}, {"maj6", "6"}, {"dom7", "7"}, {"dom9", "9"}, {"dom13", "13"}};
  for (const auto& entry : kLabels)
    if (!std::strcmp(value, entry.name)) return entry.label;
  return std::strcmp(value, "--") ? value : "";
}

void quality_text(const char* value, Font font, char* out, size_t out_size) {
  const char* const label = quality_label(value);
  size_t n = 0;
  for (const char* c = label; *c && n + 1 < out_size; ++c)
    out[n++] = *c == 'b' && std::isdigit(static_cast<unsigned char>(c[1])) ? fb::kGlyphFlat
             : *c == '#' ? fb::kGlyphSharp
             : font == Font::kTiny && c == label && *c == 'm' && c[1] != 'a' ? fb::kGlyphMinor : *c;
  out[n] = '\0';
}

namespace {

struct ChordParts {
  char root[2] = {};
  char accidental[2] = {};
  char quality[14] = {};
};

ChordParts split_chord(const char* symbol, bool tiny) {
  ChordParts p;
  if (*symbol < 'A' || *symbol > 'G') {
    std::snprintf(p.quality, sizeof(p.quality), "%s", symbol);
    return p;
  }
  p.root[0] = *symbol++;
  if (*symbol == '#' || (*symbol == 'b' && !std::isdigit(static_cast<unsigned char>(symbol[1])))) {
    p.accidental[0] = *symbol++ == '#' ? fb::kGlyphSharp : fb::kGlyphFlat;
  }
  quality_text(symbol, tiny ? Font::kTiny : Font::kBody, p.quality, sizeof(p.quality));
  if (p.quality[0] == 'o') p.quality[0] = fb::kGlyphDegree;
  return p;
}

// Lays the symbol out, drawing it when `oled` is set. Returns its width.
int layout_chord(OledSsd13xx* oled, int x, int y, const char* symbol, Font size, Ink ink) {
  const ChordParts p = split_chord(symbol, size == Font::kTiny);
  const Font small = size == Font::kHero ? Font::kTitle : size == Font::kTitle ? Font::kBody : size;
  const int gap = size == Font::kHero ? 3 : size == Font::kTitle ? 2 : 1;
  int at = x;
  const auto part = [&](const char* text, Font font, int top) {
    if (!text[0]) return;
    if (at > x) at += gap;
    if (oled) oled->text(at, top, text, font, ink);
    at += text_width(text, font);
  };
  part(p.root, size, y);
  part(p.accidental, small, y);
  part(p.quality, p.root[0] ? small : size, p.root[0] ? y + fb::font_height(size) - fb::font_height(small) : y);
  return at - x;
}

}  // namespace

int chord_width(const char* symbol, Font size) { return layout_chord(nullptr, 0, 0, symbol, size, Ink::kOn); }

int chord(OledSsd13xx& oled, int x, int y, const char* symbol, Font size, Ink ink) {
  return layout_chord(&oled, x, y, symbol, size, ink);
}

int chord_fit(OledSsd13xx& oled, int x, int baseline, int max_width, const char* symbol, Font largest) {
  Font size = largest;
  while (size > Font::kBody && chord_width(symbol, size) > max_width)
    size = static_cast<Font>(static_cast<uint8_t>(size) - 1);
  return chord(oled, x, baseline - fb::font_height(size), symbol, size);
}

void degree_text(const char* degree, char* out, size_t out_size) {
  size_t n = 0;
  for (; *degree && *degree != ' ' && n + 1 < out_size; ++degree)
    out[n++] = *degree == 'o' ? fb::kGlyphDegree : *degree == 'b' ? fb::kGlyphFlat
             : *degree == '#' ? fb::kGlyphSharp : *degree;
  out[n] = '\0';
}

// -- Keyboard -----------------------------------------------------------------

void piano(OledSsd13xx& oled, int y, const uint8_t* notes, uint8_t count) {
  constexpr int kKeys = 32, kPitch = 4, kTop = 5, kHeight = kPianoHeight - kTop, kBlackHeight = 5;
  constexpr int kSpan = 54;  // C to the F above the fourth octave
  static constexpr uint8_t kWhiteBelow[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
  static constexpr uint16_t kBlackKeys = 0b010101001010;
  // Four and a half octaves from C2; the window moves by octaves when the
  // lowest or the highest note falls outside.
  int base = 36;
  if (count) {
    while (notes[0] < base && base >= 12) base -= 12;
    while (notes[count - 1] >= base + kSpan && notes[0] >= base + 12) base += 12;
  }
  for (int key = 0; key < kKeys; ++key) oled.rect(key * kPitch, y + kTop, kPitch - 1, kHeight);
  const auto column = [&](int note) {
    const int from = note - base, white = from / 12 * 7 + kWhiteBelow[from % 12];
    return white * kPitch + ((kBlackKeys >> (from % 12)) & 1 ? kPitch - 2 : 0);
  };
  for (int note = base; note < base + kSpan; ++note)
    if ((kBlackKeys >> ((note - base) % 12)) & 1) oled.rect(column(note), y + kTop, 3, kBlackHeight, Ink::kOff);
  for (uint8_t i = 0; i < count; ++i) {
    if (notes[i] < base || notes[i] >= base + kSpan) continue;
    oled.rect(column(notes[i]), y, 3, 4);
  }
}

// -- Stick --------------------------------------------------------------------

namespace {
constexpr int8_t kDirX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
constexpr int8_t kDirY[8] = {0, -1, -1, -1, 0, 1, 1, 1};
}  // namespace

void stick(OledSsd13xx& oled, int cx, int cy, int8_t direction) {
  circle(oled, cx, cy, kDialRadius);
  if (direction < 0 || direction > 7) {
    disc(oled, cx, cy, 2);
    pixel(oled, cx, cy, Ink::kOff);
    return;
  }
  const bool diagonal = direction & 1;
  const int reach = diagonal ? 4 : 5;
  const int x = cx + kDirX[direction] * reach, y = cy + kDirY[direction] * reach;
  oled.line(cx, cy, x, y);
  disc(oled, x, y, 3);
}

void key_compass(OledSsd13xx& oled, int cx, int cy, int8_t direction) {
  for (int i = 0; i < 9; ++i) {
    const char digit[2] = {static_cast<char>('1' + i), '\0'};
    const int x = cx - 7 + (i % 3) * 6, y = cy - 9 + (i / 3) * 7;
    const bool pushed = direction >= 0 && kKeyCompass[i] == direction;
    if (pushed) oled.rect(x - 1, y - 1, 5, 7);
    oled.text(x, y, digit, Font::kTiny, pushed ? Ink::kOff : Ink::kOn);
  }
}

void dial(OledSsd13xx& oled, int cx, const char* const labels[8], const DialState& state) {
  // Five rows, 9 px apart, so a filled label never touches its neighbour.
  static constexpr uint8_t kRow[8] = {29, 20, 11, 20, 29, 38, 47, 38};
  static constexpr uint8_t kReach[8] = {13, 11, 0, 11, 13, 11, 0, 11};
  constexpr int kCenterY = 32;
  if (state.keys) key_compass(oled, cx, kCenterY, state.thumb);
  else stick(oled, cx, kCenterY, state.thumb);
  for (uint8_t d = 0; d < 8; ++d) {
    if (!labels[d] || !labels[d][0]) continue;
    const int w = chip_width(labels[d]);
    const int x = kDirX[d] > 0 ? cx + kReach[d] - 1 : kDirX[d] < 0 ? cx - kReach[d] - w + 2 : cx - w / 2;
    const ChipStyle style = d == state.active ? ChipStyle::kFilled
                          : (state.outlined >> d) & 1 ? ChipStyle::kOutline : ChipStyle::kPlain;
    chip(oled, x, kRow[d] - 1, labels[d], style);
  }
}

}  // namespace ui
