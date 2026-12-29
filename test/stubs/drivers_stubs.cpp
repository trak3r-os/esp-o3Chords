// Stub implementations of hardware driver classes for native host builds.
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>
#include "joy_stub.h"
#include "drivers/joystick_analog.h"
#include "drivers/keypad_matrix.h"
#include "drivers/rotary_encoder.h"
#include "drivers/gpio_buttons.h"
#include "drivers/oled_ssd13xx.h"
#include "drivers/oled_framebuffer.h"
#include "drivers/i2c_bus.h"
#include "drivers/storage.h"

#include <cstring>
#include <vector>

// Joystick stub state — tests set via stub:: namespace (see joy_stub.h).
namespace stub {
  int16_t joy_x   = 0;
  int16_t joy_y   = 0;
  int8_t  joy_dir = -1;
  bool    joy_btn = false;
  bool oled_flushed = false;
  std::vector<std::string>* oled_trace = nullptr;
  const uint8_t* oled_active_buf = nullptr;
  uint8_t oled_active_width = 0;
  uint8_t oled_active_height = 0;

  namespace {
  // `needle` as pixels, one word per column, LSB at the top.
  struct Pattern { std::vector<uint32_t> columns; int height = 0; };

  bool on_screen(const Pattern& p) {
    const int w = static_cast<int>(p.columns.size()), h = p.height;
    if (!w || w > oled_active_width) return false;
    // The screen as columns too, so a row offset is a shift.
    std::vector<uint64_t> screen(oled_active_width, 0);
    for (int x = 0; x < oled_active_width; ++x)
      for (int page = 0; page < oled_active_height / 8; ++page)
        screen[x] |= static_cast<uint64_t>(oled_active_buf[page * oled_active_width + x]) << (page * 8);
    const uint32_t mask = (1u << h) - 1;
    for (const uint32_t inverted : {0u, mask})
      for (int y = 0; y + h <= oled_active_height; ++y)
        for (int x = 0; x + w <= oled_active_width; ++x) {
          int i = 0;
          while (i < w && (static_cast<uint32_t>(screen[x + i] >> y) & mask) == (p.columns[i] ^ inverted)) ++i;
          if (i == w) return true;
        }
    return false;
  }

  Pattern pattern_from(const std::vector<uint8_t>& buf, int width, int height) {
    Pattern p{std::vector<uint32_t>(width, 0), height};
    for (int x = 0; x < width; ++x)
      for (int y = 0; y < height; ++y)
        p.columns[x] |= static_cast<uint32_t>((buf[(y >> 3) * width + x] >> (y & 7)) & 1) << y;
    return p;
  }
  }  // namespace

  bool screen_contains(const char* needle) {
    if (!oled_active_buf || !needle || !*needle) return false;
    namespace fb = drivers::fb;
    for (const auto font : {fb::Font::kTiny, fb::Font::kBody, fb::Font::kTitle, fb::Font::kHero}) {
      const int w = fb::text_width(needle, font);
      if (w > oled_active_width) continue;
      std::vector<uint8_t> buf(static_cast<size_t>(w) * 3, 0);
      fb::text(buf.data(), static_cast<uint8_t>(w), 24, 0, 0, needle, font, fb::Ink::kOn);
      if (on_screen(pattern_from(buf, w, fb::font_height(font)))) return true;
    }
    // The page-addressed text calls: fixed 6 px cells, plain or doubled.
    const size_t chars = std::strlen(needle);
    for (const int scale : {1, 2}) {
      const size_t w = chars * 6 * static_cast<size_t>(scale);
      if (w > oled_active_width) continue;
      std::vector<uint8_t> buf(w * 2, 0);
      if (scale == 1) fb::draw_text(buf.data(), static_cast<uint8_t>(w), 8, 0, 0, needle, false);
      else fb::draw_text_2x(buf.data(), static_cast<uint8_t>(w), 16, 0, 0, needle, false);
      if (on_screen(pattern_from(buf, static_cast<int>(w), 8 * scale))) return true;
    }
    return false;
  }
}

namespace drivers {

// --- JoystickAnalog ---
bool JoystickAnalog::begin(const JoystickAnalogConfig&) { return true; }
int8_t JoystickAnalog::read_direction() { return stub::joy_dir; }
bool JoystickAnalog::read_button() { return stub::joy_btn; }
void JoystickAnalog::get_xy(int16_t& x, int16_t& y) { x = stub::joy_x; y = stub::joy_y; }

// --- KeypadMatrix ---
bool KeypadMatrix::begin(const KeypadMatrixConfig&) { return true; }
void KeypadMatrix::poll(std::vector<KeypadEvent>&) {}
uint16_t KeypadMatrix::raw_mask() const { return 0; }
uint16_t KeypadMatrix::stable_mask() const { return 0; }
uint8_t KeypadMatrix::col_rows_mask(uint8_t) const { return 0; }

// --- RotaryEncoder ---
bool RotaryEncoder::begin(const RotaryEncoderConfig&) { return true; }
void RotaryEncoder::poll(std::vector<RotaryEvent>&, uint32_t) {}
bool RotaryEncoder::read_button_pressed() const { return false; }

// --- GpioButtons ---
bool GpioButtons::begin(const GpioButtonsConfig&) { return true; }
void GpioButtons::poll(std::vector<GpioButtonEvent>&, uint32_t) {}
void GpioButtons::poll_one(State&, std::vector<GpioButtonEvent>&, uint32_t) {}
bool GpioButtons::read_pressed(gpio_num_t) { return false; }

// --- OledSsd13xx ---
// Only the hardware I2C transport is stubbed. Every drawing method below
// delegates to drivers::fb — the exact pixel math the real driver uses — so
// tests observe genuine pixels, not a fabrication of what drawing "should"
// have produced. See stub::screen_contains() for how tests read them back.
bool OledSsd13xx::begin(const OledConfig&) { return true; }
void OledSsd13xx::reset() {}
void OledSsd13xx::clear() { drivers::fb::clear(buf_, sizeof(buf_)); }
bool OledSsd13xx::flush() {
  stub::oled_flushed = true;
  stub::oled_active_buf = buf_;
  stub::oled_active_width = cfg_.width;
  stub::oled_active_height = cfg_.height;
  return true;
}
namespace {
void trace(const char* fmt, ...) {
  if (!stub::oled_trace) return;
  char line[96];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(line, sizeof(line), fmt, args);
  va_end(args);
  stub::oled_trace->push_back(line);
}
}  // namespace
void OledSsd13xx::draw_text(uint8_t x, uint8_t page, const char* text, bool invert) {
  trace("p%u x%-3u %s \"%s\"", page, x, invert ? "inv" : "txt", text);
  drivers::fb::draw_text(buf_, cfg_.width, cfg_.height, x, page, text, invert);
}
void OledSsd13xx::draw_text_2x(uint8_t x, uint8_t page, const char* text, bool invert) {
  trace("p%u x%-3u %s \"%s\"", page, x, invert ? "INV2x" : "2x ", text);
  drivers::fb::draw_text_2x(buf_, cfg_.width, cfg_.height, x, page, text, invert);
}
void OledSsd13xx::draw_text_line(uint8_t line, const char* text, bool invert) {
  draw_text(0, line, text, invert);
}
void OledSsd13xx::draw_hline(uint8_t x0, uint8_t x1, uint8_t y) {
  trace("hline x%u..%u y%u", x0, x1, y);
  drivers::fb::draw_hline(buf_, cfg_.width, cfg_.height, x0, x1, y);
}
void OledSsd13xx::draw_vline(uint8_t x, uint8_t y0, uint8_t y1) {
  trace("vline x%u y%u..%u", x, y0, y1);
  drivers::fb::draw_vline(buf_, cfg_.width, cfg_.height, x, y0, y1);
}
void OledSsd13xx::fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool on) {
  trace("rect x%u y%u %ux%u %s", x, y, w, h, on ? "on" : "off");
  drivers::fb::fill_rect(buf_, cfg_.width, cfg_.height, x, y, w, h, on);
}
void OledSsd13xx::fill_line(uint8_t page, uint8_t value) {
  trace("p%u fill 0x%02X", page, value);
  drivers::fb::fill_line(buf_, cfg_.width, cfg_.height, page, value);
}
bool OledSsd13xx::service(size_t) { return true; }
bool OledSsd13xx::finish() { return true; }
bool OledSsd13xx::write_cmds(const uint8_t*, size_t) { return true; }
int OledSsd13xx::text(int x, int y, const char* text, fb::Font font, fb::Ink ink) {
  static constexpr const char* kFonts[] = {"tiny", "body", "title", "hero"};
  static constexpr const char* kInks[] = {"off", "on", "xor"};
  trace("x%-3d y%-2d %s/%s \"%s\"", x, y, kFonts[static_cast<int>(font)], kInks[static_cast<int>(ink)], text);
  return fb::text(buf_, cfg_.width, cfg_.height, x, y, text, font, ink);
}
void OledSsd13xx::rect(int x, int y, int w, int h, fb::Ink ink) {
  static constexpr const char* kInks[] = {"off", "on", "xor"};
  trace("rect x%d y%d %dx%d %s", x, y, w, h, kInks[static_cast<int>(ink)]);
  fb::rect(buf_, cfg_.width, cfg_.height, x, y, w, h, ink);
}
void OledSsd13xx::line(int x0, int y0, int x1, int y1, fb::Ink ink) {
  trace("line %d,%d..%d,%d", x0, y0, x1, y1);
  fb::line(buf_, cfg_.width, cfg_.height, x0, y0, x1, y1, ink);
}
bool OledSsd13xx::write_data(const uint8_t*, size_t) { return true; }
bool OledSsd13xx::transfer(const uint8_t*, size_t) { return true; }

// --- I2cBus ---
bool I2cBus::begin(const I2cBusConfig&) { return true; }
void I2cBus::reset() {}

// --- Storage ---
bool Storage::begin() { return true; }
bool Storage::mount() { return true; }
bool Storage::save_settings(const void*, size_t) { return true; }
bool Storage::load_settings(void*, size_t) { return false; }
bool Storage::save_preset(const char*, const void*, size_t) { return true; }
bool Storage::load_preset(const char*, void*, size_t, size_t&) { return false; }
bool Storage::delete_preset(const char*) { return true; }
bool Storage::list_presets(char**, size_t, size_t& out_count) { out_count = 0; return true; }
bool Storage::factory_reset() { return true; }

}  // namespace drivers
