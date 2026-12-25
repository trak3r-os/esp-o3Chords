#pragma once

// The whole instrument on the host: main.cpp's loop around the real app and
// engine, with a stick, keys and an encoder to play it with and a clock that
// only moves when told to. What the screens show here is what they show on the
// device in the same situation.
#include "app/autosave.h"
#include "app/config_codec.h"
#include "app/input_joystick.h"
#include "app/parameters.h"
#include "app/production_ui.h"
#include "app/progression_modes.h"
#include "app/settings_bridge.h"
#include "drivers/oled_panel_sync.h"
#include "engine/note_ledger.h"
#include "esp_timer.h"
#include "joy_stub.h"
#include "ui/production_render.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace screens {
using P = app::contract::ParamId;
using Nav = app::contract::NavigationMode;
using Filter = app::contract::ParameterFilter;
using app::PresetId;

struct Rig {
  static constexpr uint32_t kPassMs = 2, kJoystickMs = 10, kFrameMs = 55;  // main.cpp's
  static constexpr uint32_t kSettleMs = 2200;  // the settings are written and every pop-up is gone

  struct LedgerSink final : engine::NoteLedgerSink {
    midi::Router& router;
    explicit LedgerSink(midi::Router& r) : router(r) {}
    void note_on(uint8_t route, uint8_t ch, uint8_t n, uint8_t v) override {
      router.route_note_on(static_cast<uint8_t>(1u << route), ch, n, v);
    }
    void note_off(uint8_t route, uint8_t ch, uint8_t n) override {
      router.route_note_off(static_cast<uint8_t>(1u << route), ch, n, 0);
    }
  };

  app::AppState state; engine::Engine engine; midi::Router router;
  LedgerSink ledger_sink{router}; engine::NoteLedger ledger{&ledger_sink};
  midi::BleMidi ble{router}; midi::UsbDeviceMidi usb{router}; app::JoystickState js;
  app::UiNavState nav; std::vector<engine::ProgressionStep> steps;
  app::InputContext input{state, engine, router, ble, usb, js, nav, steps, 0, &ledger};
  app::prod::UiState ui; drivers::OledSsd13xx oled;
  app::Autosave autosave;
  drivers::JoystickAnalog joystick; drivers::JoystickAnalogConfig joystick_config;
  float x = 0, y = 0;     // the stick, in fractions of its travel, up and right positive
  bool engaged = false;

  explicit Rig(bool linked = true) {
    g_test_time_us = 1000000;
    input.t = 1000;
    std::srand(1);
    stub::joy_reset();
    stub::usb_linked = linked;
    stub::ble_linked = false;
    state.sanitize(); engine.begin(); engine.set_router(&router); engine.set_note_ledger(&ledger);
    app::apply_settings(state, engine, ble, usb);
    state.usb_role_state().apply_at_boot();
    usb.enable(true);
    app::prod::begin(ui, input);
    app::apply_progression_mode(engine, app::ProgressionMode::kMajor, state.settings());
    run(20);  // the links are noticed
  }
  ~Rig() { stub::joy_reset(); stub::usb_linked = stub::ble_linked = false; }

  // -- Time --------------------------------------------------------------------

  void run(uint32_t ms) {
    for (const uint32_t end = input.t + ms; input.t != end;) {
      ++input.t;
      g_test_time_us += 1000;
      esp_timer_fire_pending();
      if (input.t % kPassMs == 0) pass();
    }
  }
  void settle() { run(kSettleMs); }
  void pass() {
    app::prod::process_keypad_events(input, ui, {});
    if (input.t % kJoystickMs == 0) read_stick();
    if (state.settings().play_trigger == app::PlayTrigger::kRepeat && nav.holding && nav.active_degree >= 1 &&
        nav.repeat_next_ms && static_cast<int32_t>(input.t - nav.repeat_next_ms) >= 0) {
      engine.trigger_step(static_cast<size_t>(nav.active_degree - 1), engine::TriggerMode::kOneShot);
      nav.repeat_next_ms = input.t + state.settings().note_length_ms;
    }
    engine.set_route_mask(router.active_route_mask());
    engine.loop();
    app::service_joystick_ticks(input, engine.consume_clock_ticks());
    ble.loop();
    usb.loop();
    const bool sounding = nav.holding || engine.held_active() || ledger.active_voices() != 0;
    if (autosave.due(input.t, nav.settings_dirty, nav.last_settings_change, sounding)) nav.settings_dirty = false;
  }

  // -- Stick -------------------------------------------------------------------

  void read_stick() {
    // The driver's thresholds: the direction engages further out than it lets go.
    constexpr float kEngage = 1200.0f / 1850.0f, kLetGo = kEngage * 0.8f;
    engaged = std::hypot(x, y) > (engaged ? kLetGo : kEngage);
    const int sector = static_cast<int>(std::lround(std::atan2(y, x) / (3.14159265f / 4.0f)));
    stub::joy_dir = engaged ? static_cast<int8_t>((sector + 8) % 8) : -1;
    stub::joy_x = static_cast<int16_t>(std::lround(x * 1850));
    stub::joy_y = static_cast<int16_t>(std::lround(-y * 1850));
    if (ui.calibration_open) joystick.get_xy(js.raw_x, js.raw_y);
    else app::process_joystick(input, joystick, joystick_config);
  }
  // Moves the stick there in a straight line.
  void to(float tx, float ty, uint32_t ms) {
    const float fx = x, fy = y;
    const int steps_there = std::max<int>(1, static_cast<int>(ms / kJoystickMs));
    for (int i = 1; i <= steps_there; ++i) {
      x = fx + (tx - fx) * i / steps_there;
      y = fy + (ty - fy) * i / steps_there;
      run(kJoystickMs);
    }
  }
  void push(int dir, uint32_t ms = 60) {
    const float a = dir * 3.14159265f / 4.0f;
    to(std::cos(a), std::sin(a), ms);
  }
  void let_go() { to(0, 0, 40); }

  // -- Keys and encoder ----------------------------------------------------------

  void key(uint8_t index, bool down = true) { app::prod::process_keypad_events(input, ui, {{index, down}}); }
  void tap(uint8_t index) { key(index, true); run(40); key(index, false); }
  void chord(int degree, bool down = true) { key(static_cast<uint8_t>((degree - 1) / 3 * 4 + (degree - 1) % 3), down); run(20); }
  void turn(int8_t d) { app::prod::encoder_turn(input, ui, d); }
  void click() { app::prod::encoder_click(input, ui); }
  // The menu the open screen leads to, and the System one.
  void menu() { tap(14); }
  void system() { key(14); run(700); key(14, false); }

  void set(P id, int32_t delta) {
    const auto mode = ui.navigation_mode; const auto sel = ui.selected_parameter;
    ui.navigation_mode = Nav::Edit; ui.selected_parameter = id; turn(static_cast<int8_t>(delta));
    ui.navigation_mode = mode; ui.selected_parameter = sel;
  }
  // Until its value reads `value`, from its first one on.
  void choose(P id, const char* value) {
    char label[24], now[24];
    const auto* row = app::parameters::find(id);
    for (int i = row->min; i < row->max; ++i) set(id, -1);
    for (int i = row->min; i <= row->max; ++i) {
      app::parameters::format(state.config(), id, label, sizeof(label), now, sizeof(now));
      if (!std::strcmp(now, value)) return;
      set(id, 1);
    }
    std::fprintf(stderr, "%s has no value \"%s\"\n", label, value);
    std::abort();
  }
  // Down the open menu to a row, and into it.
  void menu_to(P id) { for (int i = 0; i < 40 && ui.selected_parameter != id; ++i) turn(1); }
  void menu_to(app::contract::ConfirmationAction action) {
    for (int i = 0; i < 40 && ui.selected_action != action; ++i) turn(1);
  }
  // Opens a parameter's own screen, whichever menu it is in.
  void edit(P id, Filter filter = Filter::Chord) {
    ui.navigation_mode = Nav::Edit; ui.parameter_filter = filter; ui.selected_parameter = id;
  }
  // Picks a preset from the map under 0.
  void preset(PresetId id) {
    key(13); run(60); tap(static_cast<uint8_t>(id)); run(60); key(13, false);
  }

  app::contract::UiModel model() const { return app::prod::model_snapshot(input, ui); }
  void draw() { ui::render_production_screen(oled, {input, ui}); }
};

// What a picture costs on its way to the panel: the same slices the driver
// sends, one per main-loop pass, on a 100 kHz bus.
class Panel {
 public:
  Panel() { sync_.begin(128, 8); }
  // Sends the picture. Returns how long that keeps the bus and the loop, in ms.
  double show(const uint8_t* frame) {
    wire_bytes = changed_bytes = 0;
    double ms = 0;
    sync_.submit();
    while (sync_.busy()) ms += slice(frame);
    return ms;
  }
  size_t wire_bytes = 0;     // everything on the bus for the last picture
  size_t changed_bytes = 0;  // of those, picture

 private:
  double slice(const uint8_t* frame) {
    constexpr size_t kSliceBytes = 40, kMaxData = 16, kDataOverhead = 2, kAddressCost = 5;  // oled_ssd13xx.cpp's
    constexpr double kByteMs = 0.09, kTransactionMs = 0.07, kLoopMs = 0.3;
    size_t budget = kSliceBytes;
    double ms = kLoopMs;
    drivers::PanelSync::Span span;
    while (sync_.next(frame, kMaxData, span)) {
      const size_t overhead = kDataOverhead + (span.address ? kAddressCost : 0);
      if (budget < overhead + std::min<size_t>(span.count, 4)) break;
      span.count = static_cast<uint8_t>(std::min<size_t>(span.count, budget - overhead));
      sync_.sent(frame, span);
      budget -= overhead + span.count;
      wire_bytes += overhead + span.count;
      changed_bytes += span.count;
      ms += (overhead + span.count) * kByteMs + (span.address ? 2 : 1) * kTransactionMs;
    }
    return std::ceil(ms);  // the loop sleeps until the next tick
  }
  drivers::PanelSync sync_;
};

}  // namespace screens
