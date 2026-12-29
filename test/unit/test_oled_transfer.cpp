// The real OLED driver against a model of the SH1106 controller: whatever is
// drawn has to end up on the glass, in bounded slices, and survive bus errors.
#include "../framework.h"
#include "drivers/oled_panel_sync.h"
#include "drivers/oled_ssd13xx.h"
#include "esp_timer.h"

#include <cstring>

namespace {

// Page-addressed RAM of 132 columns, of which the glass shows 2..129. The
// column pointer advances with every data byte; the page never does.
struct Sh1106 {
  uint8_t ram[8][132];
  uint8_t page = 0, column = 0;
  uint8_t start_line = 0, offset = 0;
  bool on = false, protocol_error = false;
  size_t wire_bytes = 0, transactions = 0, data_bytes = 0;
  int fail_after = -1;     // transactions until one is refused
  bool absent = false;

  Sh1106() { power_up(); }
  void power_up() { std::memset(ram, 0xA5, sizeof(ram)); page = column = 0; on = false; }  // RAM is noise at power-up

  esp_err_t write(const uint8_t* bytes, size_t size) {
    ++transactions;
    if (absent || (fail_after >= 0 && fail_after-- == 0)) return ESP_FAIL;
    wire_bytes += size + 1;
    if (size < 2) { protocol_error = true; return ESP_OK; }
    if (bytes[0] == 0x40) {
      for (size_t i = 1; i < size; ++i, ++data_bytes) {
        if (column >= 132) { protocol_error = true; break; }
        ram[page][column++] = bytes[i];
      }
      return ESP_OK;
    }
    if (bytes[0] != 0x00) { protocol_error = true; return ESP_OK; }
    for (size_t i = 1; i < size; ++i) {
      const uint8_t c = bytes[i];
      if (c <= 0x0F) column = static_cast<uint8_t>((column & 0xF0) | c);
      else if (c <= 0x1F) column = static_cast<uint8_t>((column & 0x0F) | (c & 0x0F) << 4);
      else if (c == 0xAE || c == 0xAF) on = c == 0xAF;
      else if (c >= 0x40 && c <= 0x7F) start_line = c & 0x3F;
      else if (c >= 0xB0 && c <= 0xB7) page = c & 0x07;
      else if (c == 0xD3) offset = bytes[++i];
      else if (c == 0x81 || c == 0xA8 || c == 0xD5 || c == 0xD9 || c == 0xDA || c == 0xDB || c == 0xAD) ++i;
      // 0x20 and 0x8D do not exist here: their arguments land as 0x02 and
      // 0x14, two pointer commands, exactly as on the real part.
    }
    return ESP_OK;
  }

  bool shows(const uint8_t* frame) const {
    for (int p = 0; p < 8; ++p)
      if (std::memcmp(&ram[p][2], frame + p * 128, 128) != 0) return false;
    return on && start_line == 0 && offset == 0 && !protocol_error;
  }
};

Sh1106 panel;

esp_err_t to_panel(uint8_t addr, const uint8_t* data, size_t size) {
  return addr == 0x3C ? panel.write(data, size) : ESP_FAIL;
}

drivers::OledConfig config() {
  drivers::OledConfig cfg;
  cfg.col_offset = 2;
  return cfg;
}

void start(drivers::OledSsd13xx& oled) {
  g_test_time_us = 1000000;
  panel = Sh1106{};
  fake_i2c::write = to_panel;
  oled.begin(config());
  oled.finish();
  panel.wire_bytes = panel.transactions = panel.data_bytes = 0;
}

void noise(drivers::OledSsd13xx& oled, int rects) {
  for (int i = 0; i < rects; ++i)
    oled.fill_rect(static_cast<uint8_t>(rand() % 128), static_cast<uint8_t>(rand() % 64),
                   static_cast<uint8_t>(1 + rand() % 20), static_cast<uint8_t>(1 + rand() % 20), rand() % 2);
}

}  // namespace

static void test_boot_replaces_power_up_noise_with_the_picture() {
  drivers::OledSsd13xx oled;
  start(oled);
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
  oled.draw_text_2x(16, 4, "o3CHORDS");
  ASSERT_TRUE(oled.flush());
  ASSERT_TRUE(oled.finish());
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
}

static void test_random_pictures_always_arrive_exactly() {
  drivers::OledSsd13xx oled;
  start(oled);
  srand(7);
  for (int frame = 0; frame < 400; ++frame) {
    if (rand() % 8 == 0) oled.clear();
    noise(oled, 1 + rand() % 4);
    ASSERT_TRUE(oled.flush());
    ASSERT_TRUE(oled.finish());
    ASSERT_TRUE(panel.shows(oled.framebuffer()));
  }
}

static void test_no_slice_exceeds_its_share_of_the_bus() {
  drivers::OledSsd13xx oled;
  start(oled);
  srand(3);
  for (int frame = 0; frame < 100; ++frame) {
    noise(oled, 6);
    oled.flush();
    while (oled.busy()) {
      const size_t before = panel.wire_bytes;
      ASSERT_TRUE(oled.service());
      ASSERT_LE(panel.wire_bytes - before, drivers::OledSsd13xx::kSliceBytes);
    }
  }
}

static void test_a_whole_screen_takes_a_bounded_number_of_slices() {
  drivers::OledSsd13xx oled;
  start(oled);
  for (uint8_t p = 0; p < 8; ++p) oled.fill_line(p, 0x5A);
  oled.flush();
  int slices = 0;
  while (oled.busy()) { ASSERT_TRUE(oled.service()); ++slices; }
  ASSERT_LE(slices, 36);
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
}

static void test_an_unchanged_picture_costs_nothing_and_a_small_change_little() {
  drivers::OledSsd13xx oled;
  start(oled);
  oled.draw_text(0, 3, "Cmaj7");
  oled.flush(); oled.finish();
  panel.wire_bytes = panel.transactions = 0;
  oled.clear();
  oled.draw_text(0, 3, "Cmaj7");
  oled.flush(); oled.finish();
  ASSERT_EQ(panel.transactions, size_t(0));

  oled.fill_rect(60, 40, 3, 3);  // a joystick dot: two pages of three columns at most
  oled.flush(); oled.finish();
  ASSERT_GT(panel.wire_bytes, size_t(0));
  ASSERT_LE(panel.wire_bytes, size_t(20));
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
}

static void test_only_changed_runs_travel_not_what_lies_between_them() {
  drivers::OledSsd13xx oled;
  start(oled);
  oled.draw_vline(0, 0, 7);
  oled.draw_vline(127, 0, 7);
  oled.flush(); oled.finish();
  ASSERT_EQ(panel.data_bytes, size_t(2));
  // Runs a few columns apart are cheaper as one than addressed twice.
  panel.data_bytes = panel.transactions = 0;
  oled.draw_vline(40, 0, 7);
  oled.draw_vline(45, 0, 7);
  oled.flush(); oled.finish();
  ASSERT_EQ(panel.transactions, size_t(2));
  ASSERT_EQ(panel.data_bytes, size_t(6));
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
}

static void test_a_refused_transfer_is_reported_and_the_next_picture_repairs_the_panel() {
  drivers::OledSsd13xx oled;
  start(oled);
  srand(11);
  for (int at = 0; at < 60; ++at) {
    noise(oled, 8);
    oled.flush();
    panel.fail_after = at % 20;
    bool reported = false;
    while (oled.busy() && !reported) reported = !oled.service();
    if (panel.fail_after < 0) ASSERT_TRUE(reported);
    if (reported) {
      std::memset(panel.ram, at, sizeof(panel.ram));  // the fault left garbage and moved the origin
      panel.start_line = 9; panel.offset = 5; panel.page = 6; panel.column = 77;
    }
    panel.fail_after = -1;
    oled.flush();
    ASSERT_TRUE(oled.finish());
    ASSERT_TRUE(panel.shows(oled.framebuffer()));
  }
}

static void test_a_picture_drawn_during_a_transfer_still_arrives_whole() {
  drivers::OledSsd13xx oled;
  start(oled);
  srand(5);
  for (int i = 0; i < 200; ++i) {
    noise(oled, 5);
    oled.flush();
    for (int s = rand() % 12; s > 0; --s) ASSERT_TRUE(oled.service());
    oled.clear();
    noise(oled, 3);
    oled.flush();
    ASSERT_TRUE(oled.finish());
    ASSERT_TRUE(panel.shows(oled.framebuffer()));
  }
}

static void test_silent_corruption_is_scrubbed_away_within_seconds() {
  drivers::OledSsd13xx oled;
  start(oled);
  oled.draw_text(10, 5, "PULSE");
  oled.flush(); oled.finish();
  for (auto& page : panel.ram) page[50] ^= 0xFF;
  ASSERT_FALSE(panel.shows(oled.framebuffer()));
  size_t worst = 0;
  for (int second = 0; second < 18; ++second) {
    g_test_time_us += 1000000;
    const size_t before = panel.wire_bytes;
    oled.flush(); oled.finish();
    if (panel.wire_bytes - before > worst) worst = panel.wire_bytes - before;
  }
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
  ASSERT_LE(worst, size_t(160));  // one page at a time, never a visible full refresh
}

static void test_an_absent_display_is_given_up_after_one_attempt() {
  g_test_time_us = 1000000;
  panel = Sh1106{};
  panel.absent = true;
  fake_i2c::write = to_panel;
  drivers::OledSsd13xx oled;
  ASSERT_FALSE(oled.begin(config()));
  ASSERT_EQ(panel.transactions, size_t(1));
  ASSERT_FALSE(oled.flush());
  ASSERT_FALSE(oled.finish());
}

static void test_a_reconnected_display_gets_the_whole_picture() {
  drivers::OledSsd13xx oled;
  start(oled);
  oled.draw_text(0, 0, "PLAY");
  oled.flush(); oled.finish();
  panel.power_up();
  oled.reset();
  ASSERT_TRUE(oled.begin(config()));
  oled.draw_text(0, 0, "PLAY");
  oled.flush();
  ASSERT_TRUE(oled.finish());
  ASSERT_TRUE(panel.shows(oled.framebuffer()));
}

int main() {
  TEST_SUITE("OLED transfer");
  RUN_TEST(test_boot_replaces_power_up_noise_with_the_picture);
  RUN_TEST(test_random_pictures_always_arrive_exactly);
  RUN_TEST(test_no_slice_exceeds_its_share_of_the_bus);
  RUN_TEST(test_a_whole_screen_takes_a_bounded_number_of_slices);
  RUN_TEST(test_an_unchanged_picture_costs_nothing_and_a_small_change_little);
  RUN_TEST(test_only_changed_runs_travel_not_what_lies_between_them);
  RUN_TEST(test_a_refused_transfer_is_reported_and_the_next_picture_repairs_the_panel);
  RUN_TEST(test_a_picture_drawn_during_a_transfer_still_arrives_whole);
  RUN_TEST(test_silent_corruption_is_scrubbed_away_within_seconds);
  RUN_TEST(test_an_absent_display_is_given_up_after_one_attempt);
  RUN_TEST(test_a_reconnected_display_gets_the_whole_picture);
  test_print_result();
  return g_fail ? 1 : 0;
}
