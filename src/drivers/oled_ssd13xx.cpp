#include "drivers/oled_ssd13xx.h"
#include "drivers/oled_framebuffer.h"

#include <algorithm>
#include <cstring>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace drivers {

static const char* TAG = "OLED";

namespace {

// A slice is made of these: short enough to sit in the I2C peripheral's
// 32-byte FIFO together with its address and control bytes.
constexpr size_t kMaxData = 16;
constexpr size_t kMaxCommands = 3;
// What the bus carries besides the payload: the device address and the
// control byte of a transaction, and the transaction that moves the pointer.
constexpr size_t kDataOverhead = 2;
constexpr size_t kAddressCost = 2 + kMaxCommands;
// A healthy transaction takes under 2 ms. A stuck bus must not hold up the
// main loop for much longer than that.
constexpr uint32_t kTransferTimeoutMs = 20;
// One page is rewritten this often even if nothing changed: a glitch on the
// wires can corrupt the panel without failing any transfer.
constexpr uint32_t kScrubIntervalMs = 2000;

uint32_t now_ms() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool should_log_i2c_warning() {
  static uint32_t next_log_ms = 0;
  const uint32_t now = now_ms();
  if (static_cast<int32_t>(now - next_log_ms) < 0) return false;
  next_log_ms = now + 5000;
  return true;
}

}  // namespace

bool OledSsd13xx::begin(const OledConfig& cfg) {
  if (!cfg.width || cfg.width > 128 || !cfg.height ||
      cfg.height > 64 || cfg.height % 8 != 0) return false;
  cfg_ = cfg;
  if (initialized_) return true;

  // Basic SSD1306-compatible init sequence; works with many SSD1315 modules
  // and, for the commands it has, the SH1106. One command per transaction.
  const uint8_t init[][2] = {
      {0xAE, 0},                                     // display off
      {0xD5, 0x80},                                  // clock
      {0xA8, static_cast<uint8_t>(cfg_.height - 1)}, // multiplex
      {0xD3, 0x00},                                  // display offset
      {0x40, 0},                                     // start line
      {0x8D, 0x14},                                  // charge pump
      {0x20, 0x02},                                  // page addressing, as service() expects
      {static_cast<uint8_t>(cfg_.flip_x ? 0xA0 : 0xA1), 0},  // segment remap
      {static_cast<uint8_t>(cfg_.flip_y ? 0xC0 : 0xC8), 0},  // com scan direction
      {0xDA, 0x12},                                  // com pins
      {0x81, 0xCF},                                  // contrast
      {0xD9, 0xF1},                                  // precharge
      {0xDB, 0x40},                                  // vcom detect
      {0xA4, 0},                                     // display follows RAM
      {0xA6, 0},                                     // normal (not inverted)
      {0xAF, 0},                                     // display on
  };
  for (const auto& command : init) {
    const bool has_argument = command[0] == 0xD5 || command[0] == 0xA8 || command[0] == 0xD3 ||
                              command[0] == 0x8D || command[0] == 0x20 || command[0] == 0xDA ||
                              command[0] == 0x81 || command[0] == 0xD9 || command[0] == 0xDB;
    // Give up at the first refusal: with a dead bus each attempt costs a timeout.
    if (!write_cmds(command, has_argument ? 2 : 1)) return false;
  }

  clear();
  sync_.begin(cfg_.width, static_cast<uint8_t>(cfg_.height / 8));
  origin_due_ = true;
  last_scrub_ms_ = now_ms();
  initialized_ = true;
  ESP_LOGI(TAG, "OLED init OK (addr=0x%02X %ux%u)", cfg_.addr, cfg_.width, cfg_.height);
  return flush();
}

bool OledSsd13xx::transfer(const uint8_t* bytes, size_t count) {
  const esp_err_t err = i2c_master_write_to_device(cfg_.port, cfg_.addr, bytes, count,
                                                   pdMS_TO_TICKS(kTransferTimeoutMs));
  if (err == ESP_OK) return true;
  if (should_log_i2c_warning())
    ESP_LOGW(TAG, "I2C write to 0x%02X failed: %s", cfg_.addr, esp_err_to_name(err));
  return false;
}

bool OledSsd13xx::write_cmds(const uint8_t* cmds, size_t count) {
  if (count > kMaxCommands) return false;
  uint8_t out[1 + kMaxCommands] = {0x00};  // control byte: commands follow
  std::memcpy(out + 1, cmds, count);
  return transfer(out, 1 + count);
}

bool OledSsd13xx::write_data(const uint8_t* data, size_t len) {
  if (len > kMaxData) return false;
  uint8_t out[1 + kMaxData] = {0x40};  // control byte: display data follows
  std::memcpy(out + 1, data, len);
  return transfer(out, 1 + len);
}

void OledSsd13xx::clear() { fb::clear(buf_, sizeof(buf_)); }

void OledSsd13xx::draw_text(uint8_t x, uint8_t page, const char* text, bool invert) {
  fb::draw_text(buf_, cfg_.width, cfg_.height, x, page, text, invert);
}

void OledSsd13xx::draw_text_2x(uint8_t x, uint8_t page, const char* text, bool invert) {
  fb::draw_text_2x(buf_, cfg_.width, cfg_.height, x, page, text, invert);
}

void OledSsd13xx::draw_text_line(uint8_t line, const char* text, bool invert) {
  draw_text(0, line, text, invert);
}

void OledSsd13xx::draw_hline(uint8_t x0, uint8_t x1, uint8_t y) {
  fb::draw_hline(buf_, cfg_.width, cfg_.height, x0, x1, y);
}

void OledSsd13xx::draw_vline(uint8_t x, uint8_t y0, uint8_t y1) {
  fb::draw_vline(buf_, cfg_.width, cfg_.height, x, y0, y1);
}

void OledSsd13xx::fill_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool on) {
  fb::fill_rect(buf_, cfg_.width, cfg_.height, x, y, w, h, on);
}

void OledSsd13xx::fill_line(uint8_t page, uint8_t value) {
  fb::fill_line(buf_, cfg_.width, cfg_.height, page, value);
}

int OledSsd13xx::text(int x, int y, const char* text, fb::Font font, fb::Ink ink) {
  return fb::text(buf_, cfg_.width, cfg_.height, x, y, text, font, ink);
}

void OledSsd13xx::rect(int x, int y, int w, int h, fb::Ink ink) {
  fb::rect(buf_, cfg_.width, cfg_.height, x, y, w, h, ink);
}

void OledSsd13xx::line(int x0, int y0, int x1, int y1, fb::Ink ink) {
  fb::line(buf_, cfg_.width, cfg_.height, x0, y0, x1, y1, ink);
}

void OledSsd13xx::reset() {
  sync_.invalidate();
  initialized_ = false;
}

bool OledSsd13xx::flush() {
  if (!initialized_) return false;
  const uint32_t now = now_ms();
  const bool scrub = !sync_.busy() && now - last_scrub_ms_ >= kScrubIntervalMs;
  if (scrub) last_scrub_ms_ = now;
  sync_.submit(scrub);
  return true;
}

bool OledSsd13xx::service(size_t wire_bytes) {
  if (!initialized_) return false;
  // A bus fault can disturb the controller's origin and address registers, not
  // just the bytes being written: afterwards nothing on the panel is trusted.
  const auto failed = [this] {
    sync_.invalidate();
    origin_due_ = true;
    return false;
  };
  if (!sync_.busy()) return true;
  if (origin_due_) {
    const uint8_t mode[] = {0x20, 0x02};         // page addressing
    const uint8_t origin[] = {0x40, 0xD3, 0x00}; // start line 0, display offset 0
    if (!write_cmds(mode, 2) || !write_cmds(origin, 3)) return failed();
    origin_due_ = false;
    return true;  // the picture starts with the next slice
  }
  size_t budget = std::max<size_t>(wire_bytes, 16);
  PanelSync::Span span;
  while (sync_.next(buf_, kMaxData, span)) {
    const size_t overhead = kDataOverhead + (span.address ? kAddressCost : 0);
    // Not worth a transaction for a byte or two: the rest goes next time.
    if (budget < overhead + std::min<size_t>(span.count, 4)) return true;
    span.count = static_cast<uint8_t>(std::min<size_t>(span.count, budget - overhead));
    if (span.address) {
      const uint8_t column = static_cast<uint8_t>(cfg_.col_offset + span.first);
      const uint8_t pointer[] = {static_cast<uint8_t>(0xB0 | span.page),
                                 static_cast<uint8_t>(column & 0x0F),
                                 static_cast<uint8_t>(0x10 | (column >> 4))};
      if (!write_cmds(pointer, sizeof(pointer))) return failed();
    }
    if (!write_data(&buf_[span.page * cfg_.width + span.first], span.count)) return failed();
    sync_.sent(buf_, span);
    budget -= overhead + span.count;
  }
  return true;
}

bool OledSsd13xx::finish() {
  while (busy())
    if (!service()) return false;
  return initialized_;
}

}  // namespace drivers
