#pragma once

#include <cstdint>
#include <cstddef>

#include "driver/i2c.h"
#include "drivers/oled_framebuffer.h"
#include "drivers/oled_panel_sync.h"

namespace drivers {

struct OledConfig {
  i2c_port_t port = I2C_NUM_0;
  uint8_t addr = 0x3C;
  uint8_t width = 128;
  uint8_t height = 64;
  bool flip_x = false;
  bool flip_y = false;
  uint8_t col_offset = 0;  // SH1106 (1.3") = 2; SSD1306/SSD1315 (0.96") = 0
};

class OledSsd13xx {
 public:
  bool begin(const OledConfig& cfg);

  void clear();
  void draw_text(uint8_t x, uint8_t page, const char* text, bool invert = false);
  void draw_text_2x(uint8_t x, uint8_t page, const char* text, bool invert = false);
  void draw_text_line(uint8_t line, const char* text, bool invert = false);
  void draw_hline(uint8_t x0, uint8_t x1, uint8_t y);
  void draw_vline(uint8_t x, uint8_t y0, uint8_t y1);
  void fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool on = true);
  void fill_line(uint8_t page, uint8_t value = 0xFF);
  // Pixel-addressed drawing (see oled_framebuffer.h).
  int text(int x, int y, const char* text, fb::Font font = fb::Font::kBody, fb::Ink ink = fb::Ink::kOn);
  void rect(int x, int y, int w, int h, fb::Ink ink = fb::Ink::kOn);
  void line(int x0, int y0, int x1, int y1, fb::Ink ink = fb::Ink::kOn);
  void reset();

  // A drawn picture reaches the panel in three steps, because a full one takes
  // over 100 ms of a 100 kHz bus and the main loop has notes to play:
  // flush() hands the framebuffer over and returns at once, service() moves at
  // most `wire_bytes` bytes (90 us each) and is called once per loop pass, and
  // busy() says whether the picture is still on its way - draw the next one
  // only when it is not. Only what differs from the panel is sent.
  // service() returns false on a bus error; the next picture is then sent whole.
  static constexpr size_t kSliceBytes = 40;
  bool flush();
  bool service(size_t wire_bytes = kSliceBytes);
  bool busy() const { return sync_.busy(); }
  // Blocks until the picture is complete, for the screens shown outside the loop.
  bool finish();

  // Read-only access to the paged pixel buffer, for tests (golden framebuffer
  // snapshots, pixel-level text assertions). Never used by production code.
  const uint8_t* framebuffer() const { return buf_; }
  uint8_t framebuffer_width() const { return cfg_.width; }
  uint8_t framebuffer_height() const { return cfg_.height; }

 private:
  bool write_cmds(const uint8_t* cmds, size_t count);
  bool write_data(const uint8_t* data, size_t len);
  bool transfer(const uint8_t* bytes, size_t count);

  OledConfig cfg_{};
  bool initialized_ = false;
  static constexpr size_t kBufSize = 128 * 64 / 8;
  uint8_t buf_[kBufSize] = {};
  PanelSync sync_;
  bool origin_due_ = true;     // the panel's addressing registers need restating
  uint32_t last_scrub_ms_ = 0;
};

}  // namespace drivers
