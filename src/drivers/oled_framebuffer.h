#pragma once

#include <cstddef>
#include <cstdint>

// Pure, hardware-free pixel math for the SSD13xx-family 128x(8k) paged
// framebuffer. Shared by the real driver (oled_ssd13xx.cpp) and the native
// test stub (test/stubs/drivers_stubs.cpp) so both ever write exactly the
// same bits — the native test build has no separate, drift-prone copy of
// this math, which is what makes it safe to assert against pixels in tests.
namespace drivers::fb {

// 5x7 font, ASCII 0x20..0x7E plus the symbols above the ASCII range (see
// kGlyphArrowNE etc. below). Each glyph is 5 columns, LSB = top pixel.
extern const uint8_t kFont5x7[];
constexpr int kFontFirstChar = 0x20;
constexpr int kFontLastChar = 0x8D;
constexpr int kGlyphWidth = 5;    // + 1px gap = 6px advance per character
constexpr int kCharAdvance = 6;

// PARAM-family axis-label glyphs for the two diagonal joystick axes (NE/SW
// and NW/SE). Cardinal up/down/left/right axis labels reuse the ASCII '^',
// 'v', '<', '>' glyphs, so only the 4 diagonals need their own glyphs. These
// are raw indices into kFont5x7 above the ASCII range, not Unicode code
// points — never pass these through anything that treats `char` as Unicode.
constexpr char kGlyphArrowNE = 0x7F;
constexpr char kGlyphArrowNW = static_cast<char>(0x80);
constexpr char kGlyphArrowSE = static_cast<char>(0x81);
constexpr char kGlyphArrowSW = static_cast<char>(0x82);

// Music and interface symbols, present in both fonts at the same codes.
constexpr char kGlyphFlat = static_cast<char>(0x83);
constexpr char kGlyphSharp = static_cast<char>(0x84);
constexpr char kGlyphDegree = static_cast<char>(0x85);
constexpr char kGlyphTriangle = static_cast<char>(0x86);
constexpr char kGlyphHalfDim = static_cast<char>(0x87);
constexpr char kGlyphTo = static_cast<char>(0x88);
constexpr char kGlyphRight = static_cast<char>(0x89);
constexpr char kGlyphLeft = static_cast<char>(0x8A);
constexpr char kGlyphUp = static_cast<char>(0x8B);
constexpr char kGlyphDown = static_cast<char>(0x8C);
// The tiny font has no lower case; this is its small 'm', for minor chords.
constexpr char kGlyphMinor = static_cast<char>(0x8D);

// Tiny font: capitals, digits and punctuation 0x20..0x5F, then the symbols
// kGlyphFlat..kGlyphMinor. Five rows tall, one to five columns wide. Lower
// case is drawn as capitals.
extern const uint8_t kFontTiny[];
constexpr int kTinyLastAscii = 0x5F;

void clear(uint8_t* buf, size_t size);

// `buf` is a paged framebuffer: `width` bytes per page, one bit per pixel
// row within the page (LSB = top row of the page).
void draw_text(uint8_t* buf, uint8_t width, uint8_t height, uint8_t x,
               uint8_t page, const char* text, bool invert);
void draw_text_2x(uint8_t* buf, uint8_t width, uint8_t height, uint8_t x,
                  uint8_t page, const char* text, bool invert);
void draw_hline(uint8_t* buf, uint8_t width, uint8_t height, uint8_t x0,
                uint8_t x1, uint8_t y);
void draw_vline(uint8_t* buf, uint8_t width, uint8_t height, uint8_t x,
                uint8_t y0, uint8_t y1);
void fill_rect(uint8_t* buf, uint8_t width, uint8_t height, uint8_t x,
              uint8_t y, uint8_t w, uint8_t h, bool on);
void fill_line(uint8_t* buf, uint8_t width, uint8_t height, uint8_t page,
              uint8_t value);

// --- Pixel-addressed drawing ------------------------------------------------
// What the production screens are built from: any x/y (negative or past the
// edge clips), proportional text, and an ink that can also invert.

enum class Font : uint8_t {
  kTiny,   // 5 px capitals: secondary labels
  kBody,   // 5x7
  kTitle,  // 5x7 doubled, diagonals smoothed: 14 px
  kHero,   // 5x7 tripled, diagonals smoothed: 21 px
};
enum class Ink : uint8_t { kOff, kOn, kInvert };

constexpr int font_height(Font font) {
  return font == Font::kTiny ? 5 : font == Font::kBody ? 7 : font == Font::kTitle ? 14 : 21;
}
// Width in pixels, without the gap that would follow the last character.
int text_width(const char* text, Font font = Font::kBody);
// Draws only the lit pixels of the glyphs, top-left at (x, y). Returns the x
// where a following character would start.
int text(uint8_t* buf, uint8_t width, uint8_t height, int x, int y,
         const char* text, Font font, Ink ink);
void rect(uint8_t* buf, uint8_t width, uint8_t height, int x, int y, int w,
          int h, Ink ink);
void line(uint8_t* buf, uint8_t width, uint8_t height, int x0, int y0, int x1,
          int y1, Ink ink);

}  // namespace drivers::fb
