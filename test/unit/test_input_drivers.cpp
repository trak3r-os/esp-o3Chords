// The real keypad, encoder, button and joystick drivers against simulated
// contacts, polled at the main loop's rate.
#include "../framework.h"
#include "drivers/gpio_buttons.h"
#include "drivers/joystick_analog.h"
#include "drivers/keypad_matrix.h"
#include "drivers/rotary_encoder.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_timer.h"
#include "nvs.h"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace {

uint32_t now() { return static_cast<uint32_t>(g_test_time_us / 1000); }
void pass_ms(uint32_t ms) { g_test_time_us += ms * 1000ull; }

// ---- keypad: rows on pins 0..3, columns on 4..7, no diodes ----

uint16_t closed_contacts = 0;  // bit row*4+col

// A row reads low when any path of closed contacts leads to the driven column.
int matrix_level(int pin) {
  if (pin > 3) return 1;
  uint8_t low_cols = 0, low_rows = 0;
  for (int c = 0; c < 4; ++c) if (fake_gpio::driven[4 + c] == 0) low_cols |= 1u << c;
  for (int spread = 0; spread < 8; ++spread)
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 4; ++c)
        if (closed_contacts & (1u << (r * 4 + c))) {
          if (low_cols & (1u << c)) low_rows |= 1u << r;
          if (low_rows & (1u << r)) low_cols |= 1u << c;
        }
  return (low_rows >> pin) & 1 ? 0 : 1;
}

struct Pad {
  drivers::KeypadMatrix keypad;
  std::vector<drivers::KeypadEvent> events, log;
  Pad() {
    closed_contacts = 0;
    fake_gpio::read = matrix_level;
    g_test_time_us = 5000000;
    drivers::KeypadMatrixConfig cfg;
    for (int i = 0; i < 4; ++i) { cfg.rows[i] = i; cfg.cols[i] = 4 + i; }
    keypad.begin(cfg);
  }
  void step(uint32_t ms = 2) {
    pass_ms(ms);
    keypad.poll(events);
    log.insert(log.end(), events.begin(), events.end());
  }
  void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 2) step(); }
  int count(uint8_t index, bool pressed) const {
    int n = 0;
    for (const auto& e : log) if (e.index == index && e.pressed == pressed) ++n;
    return n;
  }
};

void press(int index) { closed_contacts |= static_cast<uint16_t>(1u << index); }
void release(int index) { closed_contacts &= static_cast<uint16_t>(~(1u << index)); }

}  // namespace

static void test_key_press_is_reported_within_ten_milliseconds() {
  Pad pad;
  press(5);
  uint32_t waited = 0;
  while (pad.count(5, true) == 0 && waited < 100) { pad.step(); waited += 2; }
  ASSERT_LE(waited, uint32_t(10));
}

static void test_contact_bounce_gives_one_press_and_one_release() {
  Pad pad;
  srand(1);
  for (int i = 0; i < 8; ++i) { if (rand() % 2) press(2); else release(2); pad.step(); }
  press(2);
  pad.run(100);
  ASSERT_EQ(pad.count(2, true), 1);
  ASSERT_EQ(pad.count(2, false), 0);
  for (int i = 0; i < 10; ++i) { if (rand() % 2) press(2); else release(2); pad.step(); }
  release(2);
  pad.run(100);
  ASSERT_EQ(pad.count(2, true), 1);
  ASSERT_EQ(pad.count(2, false), 1);
}

static void test_a_single_noisy_scan_is_not_a_key() {
  Pad pad;
  press(9); pad.step();
  release(9); pad.run(60);
  ASSERT_EQ(pad.log.size(), size_t(0));
}

static void test_three_keys_never_ghost_a_fourth() {
  // Every rectangle of the matrix, every corner left out.
  for (int r1 = 0; r1 < 4; ++r1) for (int r2 = r1 + 1; r2 < 4; ++r2)
    for (int c1 = 0; c1 < 4; ++c1) for (int c2 = c1 + 1; c2 < 4; ++c2) {
      const int corner[4] = {r1 * 4 + c1, r1 * 4 + c2, r2 * 4 + c1, r2 * 4 + c2};
      for (int ghost = 0; ghost < 4; ++ghost) {
        Pad pad;
        for (int k = 0; k < 4; ++k) if (k != ghost) { press(corner[k]); pad.run(40); }
        ASSERT_EQ(pad.count(corner[ghost], true), 0);
        for (int k = 0; k < 4; ++k) release(corner[k]);
        pad.run(60);
        ASSERT_EQ(pad.count(corner[ghost], true), 0);
        ASSERT_EQ(pad.keypad.stable_mask(), 0);
      }
    }
}

static void test_a_blocked_key_sounds_as_soon_as_the_ambiguity_ends() {
  Pad pad;  // 1 and 2 held, then 5: electrically 4 closes too
  press(0); pad.run(40);
  press(1); pad.run(40);
  press(5); pad.run(40);
  ASSERT_EQ(pad.count(4, true), 0);
  ASSERT_EQ(pad.count(0, false), 0);  // the held keys stay held meanwhile
  ASSERT_EQ(pad.count(1, false), 0);
  release(0); pad.run(40);
  ASSERT_EQ(pad.count(5, true), 1);
  ASSERT_EQ(pad.count(0, false), 1);
  ASSERT_EQ(pad.count(4, true), 0);
}

static void test_keys_that_cannot_ghost_all_count() {
  Pad pad;  // a whole row, then a key of another column pair
  for (int k : {0, 1, 2, 3}) { press(k); pad.run(20); }
  ASSERT_EQ(pad.keypad.stable_mask(), 0x000F);
  Pad diagonal;
  for (int k : {0, 5, 10, 15}) { press(k); diagonal.run(20); }
  ASSERT_EQ(diagonal.keypad.stable_mask(), 0x8421);
}

// ---- encoder: A on pin 4, B on pin 5, switch on pin 6 ----

namespace {

int enc_a = 1, enc_b = 1, enc_sw = 1;
int encoder_level(int pin) { return pin == 4 ? enc_a : pin == 5 ? enc_b : pin == 6 ? enc_sw : 1; }

struct Knob {
  drivers::RotaryEncoder encoder;
  std::vector<drivers::RotaryEvent> events;
  int position = 0, clicks = 0, longs = 0;
  int phase = 0;  // quarter steps since the detent
  // Most knobs rest with both contacts open; `rest_closed` is the other kind.
  explicit Knob(bool rest_closed = false) {
    enc_a = enc_b = rest_closed ? 0 : 1;
    phase = rest_closed ? 2 : 0;
    enc_sw = 1;
    fake_gpio::read = encoder_level;
    g_test_time_us = 5000000;
    drivers::RotaryEncoderConfig cfg;
    cfg.pin_a = 4; cfg.pin_b = 5; cfg.pin_sw = 6;
    encoder.begin(cfg);
  }
  // `missed`: the interrupt for this edge never ran (flash write in progress).
  void quarter(int dir, bool missed = false) {
    static constexpr int kA[4] = {1, 0, 0, 1}, kB[4] = {1, 1, 0, 0};
    const int before_a = enc_a;
    phase = (phase + (dir > 0 ? 1 : 3)) % 4;
    enc_a = kA[phase]; enc_b = kB[phase];
    if (!missed) fake_gpio::edge(enc_a != before_a ? 4 : 5);
  }
  void poll(uint32_t ms = 2) {
    pass_ms(ms);
    encoder.poll(events, now());
    for (const auto& e : events) {
      if (e.type == drivers::RotaryEventType::kTurn) position += e.delta;
      else if (e.type == drivers::RotaryEventType::kClick) ++clicks;
      else ++longs;
    }
  }
  int detent(int dir, uint32_t quarter_ms, int missed_quarter = -1) {
    const int before = position;
    for (int q = 0; q < 4; ++q) {
      quarter(dir, q == missed_quarter);
      for (uint32_t t = 0; t < quarter_ms; t += 2) poll();
    }
    return position - before;
  }
};

}  // namespace

static void test_every_detent_is_one_step_at_any_speed() {
  for (uint32_t quarter_ms : {1u, 5u, 60u, 230u, 900u}) {
    Knob knob;
    const int dir = knob.detent(1, 2) > 0 ? 1 : -1;
    knob.position = 0;
    for (int i = 0; i < 10; ++i) ASSERT_EQ(knob.detent(1, quarter_ms), dir);
    for (int i = 0; i < 10; ++i) ASSERT_EQ(knob.detent(-1, quarter_ms), -dir);
  }
}

static void test_turning_all_at_once_between_polls_counts_every_detent() {
  Knob knob;
  for (int i = 0; i < 4 * 7; ++i) knob.quarter(1);
  knob.poll();
  ASSERT_EQ(std::abs(knob.position), 7);
}

static void test_a_missed_edge_neither_loses_nor_shifts_a_step() {
  for (int missed = 0; missed < 4; ++missed) {
    Knob knob;
    const int dir = knob.detent(1, 3);
    ASSERT_EQ(knob.detent(1, 3, missed), dir);
    for (int i = 0; i < 5; ++i) ASSERT_EQ(knob.detent(1, 3), dir);
    for (int i = 0; i < 5; ++i) ASSERT_EQ(knob.detent(-1, 3), -dir);
  }
}

static void test_contact_bounce_and_a_half_turn_back_do_not_step() {
  Knob knob;
  for (int i = 0; i < 9; ++i) { knob.quarter(1); knob.quarter(-1); knob.poll(1); }
  ASSERT_EQ(knob.position, 0);
  knob.quarter(1); knob.poll(300); knob.quarter(1); knob.poll(300);
  knob.quarter(-1); knob.poll(300); knob.quarter(-1); knob.poll(300);
  ASSERT_EQ(knob.position, 0);
}

static void test_a_knob_that_rests_with_closed_contacts_steps_the_same() {
  for (uint32_t quarter_ms : {1u, 5u, 60u, 230u}) {
    Knob knob(true);
    knob.poll();
    const int dir = knob.detent(1, quarter_ms);
    ASSERT_EQ(std::abs(dir), 1);
    for (int i = 0; i < 5; ++i) ASSERT_EQ(knob.detent(1, quarter_ms), dir);
    for (int i = 0; i < 5; ++i) ASSERT_EQ(knob.detent(-1, quarter_ms), -dir);
    for (int i = 0; i < 5; ++i) ASSERT_EQ(knob.detent(i % 2 ? -1 : 1, quarter_ms), i % 2 ? -dir : dir);
  }
}

static void test_lines_still_charging_at_power_up_are_not_a_turn() {
  Knob knob(true);  // the pull-ups have not raised the lines yet
  enc_a = 1; fake_gpio::edge(4);
  enc_b = 1; fake_gpio::edge(5);
  knob.phase = 0;
  for (int i = 0; i < 50; ++i) knob.poll();
  ASSERT_EQ(knob.position, 0);
  const int dir = knob.detent(1, 5);
  ASSERT_EQ(std::abs(dir), 1);
  ASSERT_EQ(knob.detent(-1, 5), -dir);
}

static void test_encoder_push_short_and_long() {
  Knob knob;
  enc_sw = 0; for (int i = 0; i < 40; ++i) knob.poll();
  ASSERT_EQ(knob.clicks, 0);
  enc_sw = 1; for (int i = 0; i < 40; ++i) knob.poll();
  ASSERT_EQ(knob.clicks, 1);
  enc_sw = 0; for (int i = 0; i < 400; ++i) knob.poll();
  ASSERT_EQ(knob.longs, 1);
  enc_sw = 1; for (int i = 0; i < 40; ++i) knob.poll();
  ASSERT_EQ(knob.clicks, 1);  // the release that ends a long press is not a click
}

// ---- CON / BAK ----

static void test_buttons_debounce_and_tell_short_from_long() {
  Knob unused;  // installs the pin map: pin 6 is the button under test
  drivers::GpioButtons buttons;
  drivers::GpioButtonsConfig cfg;
  cfg.button1 = 6; cfg.button2 = 7;
  enc_sw = 0;
  buttons.begin(cfg);  // already down at power-up
  std::vector<drivers::GpioButtonEvent> events;
  int clicks = 0, longs = 0;
  const auto run = [&](int ms) {
    for (int i = 0; i < ms; i += 2) {
      pass_ms(2);
      buttons.poll(events, now());
      for (const auto& e : events) (e.type == drivers::GpioButtonEventType::kClick ? clicks : longs)++;
    }
  };
  run(2000);
  enc_sw = 1; run(100);
  ASSERT_EQ(clicks + longs, 0);
  enc_sw = 0; run(4); enc_sw = 1; run(4); enc_sw = 0; run(640);
  ASSERT_EQ(clicks + longs, 0);
  enc_sw = 1; run(100);
  ASSERT_EQ(clicks, 1); ASSERT_EQ(longs, 0);
  enc_sw = 0; run(1500);
  ASSERT_EQ(clicks, 1); ASSERT_EQ(longs, 1);
  enc_sw = 1; run(100);
  ASSERT_EQ(clicks, 1); ASSERT_EQ(longs, 1);
}

// ---- joystick ----

namespace {

float stick_x = 0, stick_y = 0;  // -1..1, right and down positive as wired
int centre_x = 2048, centre_y = 2048, adc_noise = 0;
int spike_in = -1;               // reads until a wild sample

int adc_level(int channel) {
  if (spike_in >= 0 && spike_in-- == 0) return 4095;
  const float v = channel == 0 ? stick_x : stick_y;
  const int centre = channel == 0 ? centre_x : centre_y;
  const int n = adc_noise ? rand() % (2 * adc_noise + 1) - adc_noise : 0;
  const int raw = centre + static_cast<int>(v * 2000) + n;
  return raw < 0 ? 0 : raw > 4095 ? 4095 : raw;
}

void aim(float degrees, float distance = 1.0f) {
  stick_x = std::cos(degrees * 3.14159265f / 180.0f) * distance;
  stick_y = -std::sin(degrees * 3.14159265f / 180.0f) * distance;
}

struct Stick {
  drivers::JoystickAnalog joystick;
  Stick() {
    stick_x = stick_y = 0; centre_x = centre_y = 2048; adc_noise = 0; spike_in = -1;
    fake_adc::read = adc_level;
    fake_gpio::read = encoder_level;
    g_test_time_us = 5000000;
    nvs_stub::clear();
    srand(2);
    joystick.begin({});
    run(100);
  }
  int8_t step() { pass_ms(10); return joystick.read_direction(); }
  int8_t run(int ms) { int8_t d = -1; for (int t = 0; t < ms; t += 10) d = step(); return d; }
  int ms_until(int8_t wanted) {
    for (int t = 10; t <= 500; t += 10) if (step() == wanted) return t;
    return 9999;
  }
};

}  // namespace

static void test_eight_directions() {
  for (int d = 0; d < 8; ++d) {
    Stick s;
    aim(static_cast<float>(d) * 45.0f);
    ASSERT_EQ(static_cast<int>(s.run(300)), d);
    stick_x = stick_y = 0;
    ASSERT_EQ(static_cast<int>(s.run(300)), -1);
  }
}

static void test_a_flick_registers_quickly_even_right_after_the_last_one() {
  Stick s;
  for (int i = 0; i < 6; ++i) {  // eighth notes at 200 BPM: 75 ms out, 75 ms back
    aim(i % 2 ? 90.0f : 0.0f);
    ASSERT_LE(s.ms_until(i % 2 ? 2 : 0), 30);
    s.run(40);
    stick_x = stick_y = 0;
    ASSERT_LE(s.ms_until(-1), 40);
    s.run(30);
  }
}

static void test_sweeping_around_follows_every_sector() {
  Stick s;
  aim(0); s.run(100);
  for (int d = 1; d < 8; ++d) {
    aim(static_cast<float>(d) * 45.0f);
    ASSERT_LE(s.ms_until(static_cast<int8_t>(d)), 60);
  }
}

static void test_creeping_across_a_sector_edge_changes_direction_once() {
  for (int edge = 0; edge < 8; ++edge) {
    Stick s;
    adc_noise = 60;
    aim(edge * 45.0f + 10.0f);
    int8_t last = s.run(300);
    ASSERT_EQ(static_cast<int>(last), edge);
    int changes = 0;
    for (float turned = 10.0f; turned < 36.0f; turned += 0.02f) {
      aim(edge * 45.0f + turned);
      const int8_t d = s.step();
      if (d != last) ++changes;
      last = d;
    }
    ASSERT_EQ(changes, 1);
    ASSERT_EQ(static_cast<int>(last), (edge + 1) % 8);
  }
}

static void test_rolling_across_a_sector_does_not_play_it() {
  Stick s;
  aim(90); s.run(300);
  for (float a = 90; a >= 0; a -= 18.0f) { aim(a); const int8_t d = s.step(); ASSERT_NE(static_cast<int>(d), 1); }
  ASSERT_LE(s.ms_until(0), 40);
}

static void test_resting_at_the_threshold_distance_does_not_flutter() {
  Stick s;
  adc_noise = 60;
  aim(0, 0.63f);  // about where a direction engages
  int8_t last = s.run(300);
  int changes = 0;
  for (int i = 0; i < 500; ++i) { const int8_t d = s.step(); if (d != last) ++changes; last = d; }
  ASSERT_LE(changes, 1);
}

static void test_noise_at_rest_reads_as_centre_and_a_wild_sample_is_ignored() {
  Stick s;
  adc_noise = 40;
  int16_t x = 0, y = 0;
  for (int i = 0; i < 300; ++i) {
    if (i % 20 == 0) spike_in = rand() % 8;
    pass_ms(10);
    s.joystick.get_xy(x, y);
    ASSERT_EQ(x, 0);
    ASSERT_EQ(y, 0);
  }
}

static void test_full_deflection_reaches_the_position_quickly() {
  Stick s;
  aim(0);
  int16_t x = 0, y = 0;
  for (int i = 0; i < 5; ++i) { pass_ms(10); s.joystick.get_xy(x, y); }
  ASSERT_GE(x, 1800);
}

static void test_calibration_centres_an_offset_stick_and_survives_a_restart() {
  Stick s;
  centre_x = 2300; centre_y = 1850; adc_noise = 20;
  uint8_t progress = 0;
  s.joystick.start_calibration();
  auto result = drivers::CalibrationResult::Sampling;
  for (int i = 0; i < 300 && result == drivers::CalibrationResult::Sampling; ++i) {
    pass_ms(10);
    result = s.joystick.poll_calibration(progress);
  }
  ASSERT_TRUE(result == drivers::CalibrationResult::Saved);
  ASSERT_NEAR(s.joystick.center_x(), 2300, 8);
  ASSERT_NEAR(s.joystick.center_y(), 1850, 8);
  drivers::JoystickAnalog restarted;
  restarted.begin({});
  ASSERT_EQ(restarted.center_x(), s.joystick.center_x());
  int16_t x = 1, y = 1;
  for (int i = 0; i < 20; ++i) { pass_ms(10); restarted.get_xy(x, y); }
  ASSERT_EQ(x, 0);
  ASSERT_EQ(y, 0);
}

static void test_a_stored_centre_that_would_kill_a_direction_is_not_used() {
  Stick s;
  nvs_stub::clear();
  const uint16_t stored[4] = {1, 3500, 2048, 48};
  nvs_set_blob(1, "center_v1", stored, sizeof(stored));
  drivers::JoystickAnalog joystick;
  joystick.begin({});
  ASSERT_EQ(joystick.center_x(), 2048);
}

int main() {
  TEST_SUITE("Input drivers");
  RUN_TEST(test_key_press_is_reported_within_ten_milliseconds);
  RUN_TEST(test_contact_bounce_gives_one_press_and_one_release);
  RUN_TEST(test_a_single_noisy_scan_is_not_a_key);
  RUN_TEST(test_three_keys_never_ghost_a_fourth);
  RUN_TEST(test_a_blocked_key_sounds_as_soon_as_the_ambiguity_ends);
  RUN_TEST(test_keys_that_cannot_ghost_all_count);
  RUN_TEST(test_every_detent_is_one_step_at_any_speed);
  RUN_TEST(test_turning_all_at_once_between_polls_counts_every_detent);
  RUN_TEST(test_a_missed_edge_neither_loses_nor_shifts_a_step);
  RUN_TEST(test_contact_bounce_and_a_half_turn_back_do_not_step);
  RUN_TEST(test_a_knob_that_rests_with_closed_contacts_steps_the_same);
  RUN_TEST(test_lines_still_charging_at_power_up_are_not_a_turn);
  RUN_TEST(test_encoder_push_short_and_long);
  RUN_TEST(test_buttons_debounce_and_tell_short_from_long);
  RUN_TEST(test_eight_directions);
  RUN_TEST(test_a_flick_registers_quickly_even_right_after_the_last_one);
  RUN_TEST(test_sweeping_around_follows_every_sector);
  RUN_TEST(test_creeping_across_a_sector_edge_changes_direction_once);
  RUN_TEST(test_rolling_across_a_sector_does_not_play_it);
  RUN_TEST(test_resting_at_the_threshold_distance_does_not_flutter);
  RUN_TEST(test_noise_at_rest_reads_as_centre_and_a_wild_sample_is_ignored);
  RUN_TEST(test_full_deflection_reaches_the_position_quickly);
  RUN_TEST(test_calibration_centres_an_offset_stick_and_survives_a_restart);
  RUN_TEST(test_a_stored_centre_that_would_kill_a_direction_is_not_used);
  test_print_result();
  return g_fail ? 1 : 0;
}
