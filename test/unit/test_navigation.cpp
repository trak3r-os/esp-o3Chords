#include "../framework.h"
#include "joy_player.h"
#include "app/production_ui.h"
#include "app/config_codec.h"
#include "app/parameters.h"
#include "app/progression_modes.h"
#include "app/settings_bridge.h"
#include "app/state.h"
#include "app/joystick_state.h"
#include "engine/engine.h"
#include "midi/router.h"
#include "midi/ble_midi.h"
#include "midi/usb_device_midi.h"
#include "esp_timer.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

struct NavContext {
  app::AppState state; engine::Engine engine; midi::Router router;
  midi::BleMidi ble{router}; midi::UsbDeviceMidi usb{router}; app::JoystickState js;
  app::UiNavState nav; std::vector<engine::ProgressionStep> steps;
  app::InputContext input{state, engine, router, ble, usb, js, nav, steps, 0};
  app::prod::UiState ui;
  NavContext() { state.sanitize(); engine.begin(); engine.set_router(&router);
    app::apply_settings(state, engine, ble, usb); app::prod::begin(ui, input); }
  app::contract::ParamId current() { return app::prod::model_snapshot(input, ui).navigation.parameter; }
  // CON-taps the PLAY cursor round to `id`.
  bool focus(app::contract::ParamId id) {
    for (int i = 0; i < 12 && current() != id; ++i) app::prod::encoder_click(input, ui);
    return current() == id;
  }
  // Edits one parameter through the encoder's own path, from any screen.
  void edit(app::contract::ParamId id, int8_t delta) {
    const auto mode = ui.navigation_mode; const auto selected = ui.selected_parameter;
    ui.navigation_mode = app::contract::NavigationMode::Edit; ui.selected_parameter = id;
    app::prod::encoder_turn(input, ui, delta);
    ui.navigation_mode = mode; ui.selected_parameter = selected;
  }
  void key(uint8_t index, bool down) { app::prod::process_keypad_events(input, ui, {{index, down}}); }
  void flush() { g_test_time_us += 50000; esp_timer_fire_pending(); }
  void tap(uint8_t index) { key(index, true); key(index, false); }
  // One idle main-loop pass, `ms` later.
  void pass(uint32_t ms = 10) { input.t += ms; app::prod::process_keypad_events(input, ui, {}); }
  void hold_keys_major() { app::apply_progression_mode(engine, app::ProgressionMode::kMajor, state.settings()); }
  // "KEY|D Major" while a toast shows, "" otherwise.
  std::string toast() {
    const auto m = app::prod::model_snapshot(input, ui);
    return m.toast.active ? std::string(m.toast.title) + "|" + m.toast.value : std::string();
  }
};

// Keypad indexes of the keys the tests press by name.
constexpr uint8_t k1 = 0, k2 = 1, k3 = 2, kA = 3, k4 = 4, k5 = 5, kB = 7, k7 = 8, k8 = 9, k9 = 10, kC = 11,
                  kStar = 12, k0 = 13, kHash = 14, kD = 15;

// Captures note-ons with their velocity, plus the panic controllers.
struct CaptureOns final : midi::TransportSink {
  struct On { uint8_t channel, note, velocity; };
  std::vector<On> ons;
  int offs = 0, all_notes_off = 0;
  void send_note_on(uint8_t ch, uint8_t note, uint8_t velocity) override { ons.push_back({ch, note, velocity}); }
  void send_note_off(uint8_t, uint8_t, uint8_t) override { ++offs; }
  void send_pitch_bend(uint8_t, int16_t) override {}
  void send_control_change(uint8_t, uint8_t cc, uint8_t) override { if (cc == 123) ++all_notes_off; }
};

// Captures every note-off, channel included - the channel-flush regression below
// only needs to know which channel got released.
struct CaptureOffs final : midi::TransportSink {
  std::vector<std::pair<uint8_t, uint8_t>> offs;  // (channel, note)
  void send_note_on(uint8_t, uint8_t, uint8_t) override {}
  void send_note_off(uint8_t ch, uint8_t note, uint8_t) override { offs.emplace_back(ch, note); }
  void send_pitch_bend(uint8_t, int16_t) override {}
  void send_control_change(uint8_t, uint8_t, uint8_t) override {}
};

// Turns the SELECT cursor to a row wherever the menu order puts it.
static void select_row(NavContext& c, app::contract::ParamId id) {
  app::prod::encoder_turn(c.input, c.ui, -100);
  for (int i = 0; i < 40 && c.ui.selected_parameter != id; ++i) app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.ui.selected_parameter, id);
}

static void test_play_quick_adjusts_velocity() {
  NavContext c; const auto before = c.state.settings().velocity;
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  ASSERT_EQ(c.state.settings().velocity, before + 1);
}

static void test_select_edit_live_back() {
  NavContext c; app::prod::button_menu(c.input, c.ui);  // Play -> Select (`#`; encoder push now steps the PLAY cursor instead).
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  select_row(c, app::contract::ParamId::Velocity);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Edit);
  const auto before = c.state.settings().velocity;
  c.nav.dirty = false;
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.settings().velocity, before + 1);
  ASSERT_TRUE(c.nav.dirty);  // and the screen follows
  app::prod::button_back(c.input, c.ui);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  app::prod::button_back(c.input, c.ui);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
}

static void test_filter_selection_and_menu_returns_to_play() {
  NavContext c;
  app::prod::button_menu(c.input, c.ui);  // Play -> Select (`#`); joystick_mode starts off -> Chord.
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::Chord);
  app::prod::button_back(c.input, c.ui);    // Select -> Play.
  // `0` toggles joystick_mode; the next Select entry picks it up as the filter.
  app::prod::process_keypad_events(c.input, c.ui, {{13, true}, {13, false}});
  app::prod::button_menu(c.input, c.ui);
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::Joystick);
  app::prod::button_system(c.input, c.ui);  // Jumps straight to System, regardless of prior filter.
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::System);
  // Outside Play, `#` (button_menu) backs all the way out to Play.
  app::prod::button_menu(c.input, c.ui);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
}

static void test_edit_does_not_rollback() {
  NavContext c;
  app::prod::button_menu(c.input, c.ui);   // Play -> Select (`#`).
  select_row(c, app::contract::ParamId::Velocity);
  app::prod::encoder_click(c.input, c.ui); // Select -> Edit.
  app::prod::encoder_turn(c.input, c.ui, 2); const auto value = c.state.settings().velocity;
  app::prod::button_back(c.input, c.ui); app::prod::button_back(c.input, c.ui);
  ASSERT_EQ(c.state.settings().velocity, value);
}

// PLAY's quick-adjust does not track whatever SELECT/EDIT last touched; it
// follows an explicit, independent PLAY cursor (UiState::play_cursor). This
// is the regression for that decoupling: editing BPM and exploring Key through
// the `#` menu must not change what PLAY's own encoder turn controls
// afterward - it stays on whatever play_cursor points to (Velocity, its
// default slot), same as if the menu had never been opened.
static void test_play_quick_adjust_is_independent_of_select_exploration() {
  NavContext c;
  app::prod::button_menu(c.input, c.ui);
  select_row(c, app::contract::ParamId::Bpm);
  app::prod::encoder_click(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().bpm, 121.0f);
  app::prod::button_back(c.input, c.ui);
  // Explore Key in SELECT, but do not edit it.
  select_row(c, app::contract::ParamId::Key);
  app::prod::button_back(c.input, c.ui);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  const auto velocity_before = c.state.settings().velocity;
  app::prod::encoder_turn(c.input, c.ui, 1);
  // BPM and Key are untouched by the PLAY turn; velocity (play_cursor's
  // default slot) is what actually moved.
  ASSERT_EQ(c.state.config().bpm, 121.0f);
  ASSERT_EQ(c.state.config().key, 0u);
  ASSERT_EQ(c.state.settings().velocity, velocity_before + 1);
}

// -- PLAY/joystick cursor ----------------------------------------------------

// CON tap (encoder_click) steps the PLAY cursor forward through the ordered
// list play_cursor_ids() builds - Voicing, VoiceLeading, Roll, Velocity
// (the default slot), PlayTrigger, Duration, ChordChannel, Articulation,
// Scale, Key - and wraps from the last token back to the first, never
// leaving PLAY. Values without effect are passed over: with Trigger on Hold
// the key decides how long a chord lasts, so Duration is not a stop.
static void test_play_cursor_con_tap_steps_forward_and_wraps() {
  NavContext c;
  using P = app::contract::ParamId;
  ASSERT_EQ(c.ui.play_cursor, 3);
  ASSERT_EQ(c.current(), P::Velocity);
  const P held[] = {P::PlayTrigger, P::ChordChannel, P::Articulation, P::Scale, P::Key,
                    P::Voicing, P::VoiceLeading, P::Roll, P::Velocity};
  for (const P expected : held) {
    app::prod::encoder_click(c.input, c.ui);
    ASSERT_EQ(c.current(), expected);
    ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  }
  c.edit(P::PlayTrigger, -1);  // Hold -> Shot: Duration matters now
  const P shot[] = {P::PlayTrigger, P::Duration, P::ChordChannel, P::Articulation, P::Scale, P::Key,
                    P::Voicing, P::VoiceLeading, P::Roll, P::Velocity};
  for (const P expected : shot) {
    app::prod::encoder_click(c.input, c.ui);
    ASSERT_EQ(c.current(), expected);
  }
  // CON hold and the rotary's long push step the same way.
  app::prod::encoder_long_click(c.input, c.ui);
  ASSERT_EQ(c.current(), P::PlayTrigger);
}

// BAK (the physical button, button_bak()) steps the PLAY cursor backward and
// wraps the other way (first -> last). The keypad `*` tap shares
// button_back()'s Edit/Select unwind but must stay a true no-op in PLAY -
// nothing new is assigned to it.
static void test_bak_steps_backward_and_star_stays_a_noop() {
  NavContext c;
  auto current = [&] { return c.current(); };
  app::prod::button_bak(c.input, c.ui);  // Velocity -> Roll
  ASSERT_EQ(current(), app::contract::ParamId::Roll);
  app::prod::button_bak(c.input, c.ui);  // -> VoiceLeading
  ASSERT_EQ(current(), app::contract::ParamId::VoiceLeading);
  app::prod::button_bak(c.input, c.ui);  // -> Voicing (first token)
  ASSERT_EQ(current(), app::contract::ParamId::Voicing);
  app::prod::button_bak(c.input, c.ui);  // wraps: first -> last
  ASSERT_EQ(current(), app::contract::ParamId::Key);
  app::prod::button_bak(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::Scale);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);

  const auto before = current();
  app::prod::process_keypad_events(c.input, c.ui, {{12, true}, {12, false}});  // `*` short tap.
  ASSERT_EQ(current(), before);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
}

// Rotating edits whatever token the cursor is actually focused on, not just
// the default (Velocity) - the general case behind test_play_quick_adjusts_velocity.
static void test_play_cursor_rotate_edits_the_focused_token() {
  NavContext c;
  ASSERT_TRUE(c.focus(app::contract::ParamId::ChordChannel));
  const auto before = c.state.config().chord_channel;
  const auto velocity = c.state.config().velocity;
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().chord_channel, static_cast<uint8_t>(before + 1));
  ASSERT_EQ(c.state.settings().midi_channel, static_cast<uint8_t>(before + 1));
  ASSERT_EQ(c.state.config().velocity, velocity);

  c.edit(app::contract::ParamId::PlayTrigger, -1);  // Shot, so Duration applies
  ASSERT_TRUE(c.focus(app::contract::ParamId::Duration));
  app::prod::encoder_turn(c.input, c.ui, -2);  // 240 ms, in 10 ms steps
  ASSERT_EQ(c.state.config().duration_ms, 220);
  ASSERT_EQ(c.state.settings().note_length_ms, 220);

  ASSERT_TRUE(c.focus(app::contract::ParamId::Key));
  app::prod::encoder_turn(c.input, c.ui, 2);
  ASSERT_EQ(c.state.config().key, 2u);
  ASSERT_STREQ(c.state.config().key_name, "D");
  ASSERT_STREQ(c.state.settings().key, "D");
}

// Joystick screens start on Recipe; CON tap reaches the active preset's one
// push-reachable parameter (if it has one) and a second tap returns to
// Recipe - "push again to come back." A preset with no one-param (CONT's
// Macro) leaves the cursor pinned on Recipe.
static void test_joystick_cursor_toggles_recipe_and_one_param() {
  NavContext c;
  c.ui.joystick_mode = true;
  auto current = [&] { return app::prod::model_snapshot(c.input, c.ui).navigation.parameter; };
  auto set_preset = [&](app::PresetId id) {
    c.ui.navigation_mode = app::contract::NavigationMode::Edit;
    c.ui.selected_parameter = app::contract::ParamId::JoystickRecipe;
    while (c.state.config().active_preset != id) app::prod::encoder_turn(c.input, c.ui, 1);
    c.ui.navigation_mode = app::contract::NavigationMode::Play;
  };

  set_preset(app::PresetId::kBass);  // NOTES, one-param = NotesSource.
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kBass);
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::NotesSource);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);

  // The one-param slot does not survive a preset change: back on Recipe.
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::NotesSource);
  set_preset(app::PresetId::kColors);  // CHORD, one-param = ChordPalette.
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kColors);
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::ChordPalette);
  app::prod::encoder_turn(c.input, c.ui, 1);  // rotating edits it live
  ASSERT_EQ(c.state.config().joy_families.chord.palette, 1);
  app::prod::button_bak(c.input, c.ui);       // BAK steps back to Recipe
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);

  set_preset(app::PresetId::kVoicings);  // CHORD, but nothing of its own to push.
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kVoicings);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);

  set_preset(app::PresetId::kMacro);  // CONT, no one-param.
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kMacro);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);

  // Rotating on Recipe wraps Macro -> Lead: twelve presets, no Flip.
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kLead);
  app::prod::encoder_turn(c.input, c.ui, -1);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kMacro);
}

// `0` (the CHORD<->JOY lane swap) never disturbs either cursor - each
// screen's cursor is independent and sticky.
static void test_zero_toggle_does_not_disturb_either_cursor() {
  NavContext c;
  auto current = [&] { return app::prod::model_snapshot(c.input, c.ui).navigation.parameter; };
  ASSERT_TRUE(c.focus(app::contract::ParamId::ChordChannel));  // PLAY cursor: off its default slot
  ASSERT_EQ(current(), app::contract::ParamId::ChordChannel);

  app::prod::process_keypad_events(c.input, c.ui, {{13, true}, {13, false}});  // `0`: CHORD -> JOY
  ASSERT_TRUE(c.ui.joystick_mode);
  ASSERT_EQ(current(), app::contract::ParamId::JoystickRecipe);  // joystick_cursor untouched (still 0)

  app::prod::process_keypad_events(c.input, c.ui, {{13, true}, {13, false}});  // JOY -> CHORD
  ASSERT_FALSE(c.ui.joystick_mode);
  ASSERT_EQ(current(), app::contract::ParamId::ChordChannel);  // play_cursor survived the round trip
}

// Ch: stays live-editable on the play screen, and changing it must release
// whatever is sounding on the old channel before the new channel takes over
// (otherwise those notes hang). Drives the mutate() -> apply_settings() ->
// engine.set_channel() path (MidiScheduler::set_channel() flushes on a real
// channel change) through the PLAY cursor, proving that entry point
// reaches it too.
static void test_play_cursor_channel_edit_flushes_old_channel() {
  NavContext c;
  CaptureOffs capture;
  c.router.register_sink(&capture);
  // trigger_step() plays the chord channel/source; play_notes() is the
  // NOTES-family lead path (kLeadSource, lead_channel_) and would not
  // exercise this hazard at all.
  engine::ProgressionStep step{};
  step.scale_degree = 1;
  step.chord_quality = "maj";
  step.velocity = 100;
  c.steps.push_back(step);
  c.engine.progression().set_steps(c.steps);

  const uint8_t old_channel = c.state.config().chord_channel;
  c.engine.trigger_step(0, engine::TriggerMode::kHeld);
  g_test_time_us += 50000;
  esp_timer_fire_pending();
  ASSERT_TRUE(capture.offs.empty());  // still sounding - nothing released yet

  ASSERT_TRUE(c.focus(app::contract::ParamId::ChordChannel));
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_NE(c.state.config().chord_channel, old_channel);
  bool saw_old_channel_off = false;
  for (const auto& off : capture.offs) if (off.first == old_channel) saw_old_channel_off = true;
  ASSERT_TRUE(saw_old_channel_off);
}

// `#` (index 14): a tap opens the menu for the current lane, a hold opens
// System - while it is still held, not on release.
static void test_hash_tap_opens_menu_and_long_hash_opens_system() {
  NavContext c;
  c.key(14, true);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);  // nothing on the press edge
  c.input.t += 100; c.key(14, false);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::Chord);
  c.key(14, true); c.input.t += 100; c.key(14, false);  // tap again: back to PLAY
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);

  c.key(14, true);
  c.input.t += 649; app::prod::process_keypad_events(c.input, c.ui, {});
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  c.input.t += 1; app::prod::process_keypad_events(c.input, c.ui, {});  // 650 ms: fires while held
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::System);
  c.input.t += 200; c.key(14, false);  // the release does not then toggle the menu shut
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::System);
}

// `*` (index 12): a hold is panic - everything off, back to PLAY.
static void test_star_long_press_is_panic() {
  NavContext c;
  CaptureOns capture;
  c.router.register_sink(&capture);
  app::apply_progression_mode(c.engine, app::ProgressionMode::kMajor, c.state.settings());
  c.key(0, true); c.flush();
  ASSERT_TRUE(c.engine.held_active());
  ASSERT_EQ(c.nav.active_degree, 1);
  app::prod::button_system(c.input, c.ui);  // panic also leaves any menu

  c.key(12, true);
  c.input.t += 649; app::prod::process_keypad_events(c.input, c.ui, {});
  ASSERT_TRUE(c.engine.held_active());
  ASSERT_EQ(capture.all_notes_off, 0);
  c.input.t += 1; app::prod::process_keypad_events(c.input, c.ui, {});
  ASSERT_FALSE(c.engine.held_active());
  ASSERT_FALSE(c.nav.holding);
  ASSERT_EQ(c.nav.active_degree, -1);
  ASSERT_GE(capture.all_notes_off, 1);
  ASSERT_GE(capture.offs, 3);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  const int sent = capture.all_notes_off;
  c.input.t += 100; c.key(12, false);  // the release is not a second panic
  ASSERT_EQ(capture.all_notes_off, sent);
}

// Panic also forgets the previous chord, so voice leading starts afresh: the
// next chord is in root position instead of being pulled toward a chord that
// was silenced.
static void test_panic_restarts_voice_leading() {
  NavContext c;
  app::apply_progression_mode(c.engine, app::ProgressionMode::kMajor, c.state.settings());
  ASSERT_TRUE(c.engine.modifier().voice_leads());
  c.key(0, true); c.flush(); c.key(0, false); c.flush();  // I: root position
  ASSERT_EQ(c.engine.sounding_inversion(), 0u);
  c.key(4, true); c.flush(); c.key(4, false); c.flush();  // IV, led from I: C F A
  ASSERT_EQ(c.engine.sounding_inversion(), 2u);

  app::prod::panic(c.input);
  c.key(4, true); c.flush();                              // IV again, nothing to lead from
  ASSERT_EQ(c.engine.sounding_inversion(), 0u);
  ASSERT_STREQ(app::prod::model_snapshot(c.input, c.ui).inversion_code, "AR");
}

// Chord velocity lives on each progression step; an edited Velocity must be
// what the very next chord key sends, without waiting for the progression
// to be rebuilt.
static void test_velocity_edit_reaches_the_next_chords_note_on() {
  NavContext c;
  CaptureOns capture;
  c.router.register_sink(&capture);
  app::apply_progression_mode(c.engine, app::ProgressionMode::kMajor, c.state.settings());
  c.edit(app::contract::ParamId::Humanize, -40);
  ASSERT_EQ(c.state.config().velocity, 90);
  c.key(0, true); c.flush(); c.key(0, false); c.flush();
  ASSERT_EQ(capture.ons.size(), 3u);
  for (const auto& on : capture.ons) ASSERT_EQ(on.velocity, 90);

  capture.ons.clear();
  app::prod::encoder_turn(c.input, c.ui, -17);  // PLAY cursor rests on Velocity
  ASSERT_EQ(c.state.config().velocity, 73);
  ASSERT_EQ(c.state.settings().velocity, 73);
  for (const auto& step : c.engine.progression().steps()) ASSERT_EQ(step.velocity, 73);
  c.key(1, true); c.flush(); c.key(1, false); c.flush();
  ASSERT_EQ(capture.ons.size(), 3u);
  for (const auto& on : capture.ons) ASSERT_EQ(on.velocity, 73);

  // And it survives a progression rebuild in either order.
  capture.ons.clear();
  c.edit(app::contract::ParamId::Scale, 1);
  c.edit(app::contract::ParamId::Velocity, 7);
  c.key(2, true); c.flush(); c.key(2, false); c.flush();
  ASSERT_FALSE(capture.ons.empty());
  for (const auto& on : capture.ons) ASSERT_EQ(on.velocity, 80);
}

static void confirm_reset(NavContext& c) {
  app::prod::button_system(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, 100);
  while (c.ui.selected_action != app::contract::ConfirmationAction::Reset && c.ui.select_cursor > 0)
    app::prod::encoder_turn(c.input, c.ui, -1);
  app::prod::encoder_click(c.input, c.ui);    // arm the confirmation
  app::prod::encoder_turn(c.input, c.ui, 1);  // select Confirm
  app::prod::encoder_click(c.input, c.ui);    // execute
}

// System > Reset restores factory_defaults() (Settings' defaults projected
// into Config, Solo recalled) through commit_config(), so everything
// downstream follows: Settings, the engine, the progression and the chord
// modifier. A bare Config{} would have left USB off and velocity at 100.
static void test_reset_restores_factory_defaults() {
  NavContext c;
  app::apply_progression_mode(c.engine, app::ProgressionMode::kMajor, c.state.settings());
  c.edit(app::contract::ParamId::Scale, 11);        // Jazz: a different progression
  c.edit(app::contract::ParamId::Key, 5);
  c.edit(app::contract::ParamId::Velocity, -60);
  c.edit(app::contract::ParamId::Duration, 30);
  c.edit(app::contract::ParamId::UsbRole, -1);      // Device -> Off
  c.edit(app::contract::ParamId::ClockSource, 1);   // Auto -> External
  c.edit(app::contract::ParamId::Voicing, 3);
  c.edit(app::contract::ParamId::JoystickRecipe, static_cast<int8_t>(app::PresetId::kColors));
  c.edit(app::contract::ParamId::ChordPalette, 4);
  c.engine.modifier().adjust_octave(2);
  c.engine.modifier().set_manual_inversion(2);
  c.engine.modifier().set_quality("dom7");
  ASSERT_STREQ(c.state.config().scale_name, "Jazz");
  ASSERT_STREQ(c.engine.progression().steps()[0].chord_quality.c_str(), "min7");
  ASSERT_EQ(c.state.config().usb_role, app::contract::UsbRole::Off);
  app::prod::encoder_click(c.input, c.ui);  // PLAY cursor off its default slot
  c.ui.joystick_cursor = 1;

  confirm_reset(c);

  const auto want = app::config::factory_defaults();
  const auto& got = c.state.config();
  ASSERT_EQ(got.velocity, 90); ASSERT_EQ(got.duration_ms, 240);
  ASSERT_EQ(got.usb_role, app::contract::UsbRole::Device);
  ASSERT_EQ(got.clock_source, app::contract::ClockSource::Auto);
  ASSERT_EQ(got.key, 0u); ASSERT_EQ(got.scale, 0u);
  ASSERT_STREQ(got.key_name, "C"); ASSERT_STREQ(got.scale_name, "Major");
  ASSERT_EQ(got.voicing_spread, want.voicing_spread);
  ASSERT_EQ(got.play_trigger, want.play_trigger);
  ASSERT_EQ(got.humanize, want.humanize);
  ASSERT_EQ(got.strum_feel, want.strum_feel);
  ASSERT_TRUE(got.active_preset == app::PresetId::kSolo);
  ASSERT_TRUE(got.joy_families.solo.style == want.joy_families.solo.style);
  ASSERT_TRUE(got.joy_families.solo.speed == want.joy_families.solo.speed);
  ASSERT_EQ(got.joy_families.chord.palette, want.joy_families.chord.palette);

  // Settings and the engine follow the restored Config.
  const auto& s = c.state.settings();
  ASSERT_EQ(s.velocity, 90); ASSERT_EQ(s.note_length_ms, 240);
  ASSERT_STREQ(s.key, "C"); ASSERT_STREQ(s.scale, "Major");
  ASSERT_TRUE(s.usb_device_midi_enabled); ASSERT_FALSE(s.usb_host_midi_enabled);
  ASSERT_EQ(s.clock_mode, 1);
  ASSERT_TRUE(c.nav.prog_mode == app::ProgressionMode::kMajor);
  const auto& steps = c.engine.progression().steps();
  ASSERT_EQ(steps.size(), 7u);
  const char* major[] = {"maj", "min", "min", "maj", "maj", "min", "dim"};
  for (size_t i = 0; i < 7; ++i) {
    ASSERT_STREQ(steps[i].chord_quality.c_str(), major[i]);
    ASSERT_EQ(steps[i].velocity, 90);
  }
  // Performance state the Config does not carry is cleared too.
  ASSERT_EQ(c.engine.modifier().octave_shift(), 0);
  ASSERT_FALSE(c.engine.modifier().manual_inversion());
  ASSERT_STREQ(c.engine.modifier().quality_name(), "");
  ASSERT_TRUE(c.engine.modifier().voicing_spread() == engine::VoicingSpread::kDefault);
  ASSERT_EQ(c.ui.play_cursor, 3);
  ASSERT_EQ(c.ui.joystick_cursor, 0);
  ASSERT_TRUE(c.nav.settings_dirty);
}

// Cancel (the default choice) leaves everything as it was.
// The first minute with a new device: whatever the first push of the stick
// is, and with no chord played yet, it is a phrase in the key and not one note.
static void test_first_push_on_a_new_device_is_music() {
  joytest::Player p(app::PresetId::kLead);
  ASSERT_TRUE(app::commit_config(p.ctx, app::config::factory_defaults()));
  p.wait(300);
  for (const int dir : {0, 2, 5}) {
    p.out.clear();
    p.push(dir); p.wait(3000);
    const auto notes = p.out.notes();
    ASSERT_GE(notes.size(), 4u);
    for (const int note : notes) ASSERT_TRUE((0xAB5 >> (note % 12)) & 1);  // C major
    p.let_go(); p.wait(700);
    p.out.clear(); p.wait(1000);
    ASSERT_TRUE(p.out.notes().empty());  // and it ends with the push
  }
}

static void test_reset_cancel_changes_nothing() {
  NavContext c;
  c.edit(app::contract::ParamId::Velocity, -60);
  app::prod::button_system(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, 100);
  while (c.ui.selected_action != app::contract::ConfirmationAction::Reset && c.ui.select_cursor > 0)
    app::prod::encoder_turn(c.input, c.ui, -1);
  ASSERT_EQ(c.ui.selected_action, app::contract::ConfirmationAction::Reset);
  app::prod::encoder_click(c.input, c.ui);
  app::prod::encoder_click(c.input, c.ui);  // Cancel is preselected
  ASSERT_EQ(c.state.config().velocity, 30);
  ASSERT_EQ(c.ui.confirmation_action, app::contract::ConfirmationAction::None);
}

// A genre mode keeps its own name for display (Config.scale_name) while the
// engine runs on Major (Settings::scale) - and stays that way when something
// unrelated is edited afterwards.
static void test_genre_scale_keeps_its_display_name_across_unrelated_edits() {
  NavContext c;
  c.edit(app::contract::ParamId::Scale, static_cast<int8_t>(app::ProgressionMode::kBossaNova));
  ASSERT_EQ(c.state.config().scale, static_cast<uint8_t>(app::ProgressionMode::kBossaNova));
  ASSERT_STREQ(c.state.config().scale_name, "Bossa Nova");
  ASSERT_STREQ(c.state.settings().scale, "Major");
  ASSERT_TRUE(c.nav.prog_mode == app::ProgressionMode::kBossaNova);
  const std::string first_quality = c.engine.progression().steps()[0].chord_quality;

  c.edit(app::contract::ParamId::Velocity, -5);
  c.edit(app::contract::ParamId::Bpm, 12);
  c.key(3, true); c.key(3, false);  // A: key up a semitone
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().scale, static_cast<uint8_t>(app::ProgressionMode::kBossaNova));
  ASSERT_STREQ(c.state.config().scale_name, "Bossa Nova");
  ASSERT_STREQ(c.state.settings().scale, "Major");
  ASSERT_STREQ(c.state.config().key_name, "C#");
  ASSERT_STREQ(c.state.settings().key, "C#");
  ASSERT_STREQ(c.engine.progression().steps()[0].chord_quality.c_str(), first_quality.c_str());
  ASSERT_STREQ(app::prod::model_snapshot(c.input, c.ui).config.scale_name, "Bossa Nova");

  // A real minor mode does reach the engine under its own name.
  c.edit(app::contract::ParamId::Scale, -100);
  c.edit(app::contract::ParamId::Scale, static_cast<int8_t>(app::ProgressionMode::kDorian));
  ASSERT_STREQ(c.state.config().scale_name, "Dorian");
  ASSERT_STREQ(c.state.settings().scale, "Dorian");
}

// commit_config() is the one path that makes an edited Config live: it
// derives the names from the indexes, bumps the revision, marks the change
// for autosave, and refuses - changing nothing - what does not validate.
static void test_commit_config_is_the_single_live_path() {
  NavContext c;
  const auto before = c.state.config();
  const uint32_t revision = c.nav.settings_revision;
  c.nav.settings_dirty = false; c.nav.dirty = false;

  auto bad = before; bad.velocity = 0;
  ASSERT_FALSE(app::commit_config(c.input, bad));
  bad = before; bad.active_preset = app::PresetId::kFlip;  // disabled preset
  ASSERT_FALSE(app::commit_config(c.input, bad));
  ASSERT_EQ(c.state.config().velocity, before.velocity);
  ASSERT_TRUE(c.state.config().active_preset == before.active_preset);
  ASSERT_EQ(c.nav.settings_revision, revision);
  ASSERT_FALSE(c.nav.settings_dirty);

  auto next = before;
  next.key = 7; next.scale = static_cast<uint8_t>(app::ProgressionMode::kMixolydian);
  std::snprintf(next.key_name, sizeof(next.key_name), "C");       // stale on purpose
  std::snprintf(next.scale_name, sizeof(next.scale_name), "Major");
  next.lead_channel = 4; next.roll_ms = 20; next.joystick.keypad_as_joy = true;
  c.input.t = 1234;
  ASSERT_TRUE(app::commit_config(c.input, next));
  ASSERT_STREQ(c.state.config().key_name, "G");
  ASSERT_STREQ(c.state.config().scale_name, "Mixolydian");
  ASSERT_STREQ(c.state.settings().key, "G");
  ASSERT_STREQ(c.state.settings().scale, "Mixolydian");
  ASSERT_EQ(c.state.settings().midi_channel_joy, 4);
  ASSERT_EQ(c.engine.lead_channel(), 4u);
  ASSERT_EQ(c.engine.performer().roll_ms(), 20);
  ASSERT_TRUE(c.js.keypad_as_joy);
  ASSERT_TRUE(c.nav.prog_mode == app::ProgressionMode::kMixolydian);
  ASSERT_EQ(c.state.config().revision, revision + 1);
  ASSERT_EQ(c.nav.settings_revision, revision + 1);
  ASSERT_TRUE(c.nav.settings_dirty);
  ASSERT_TRUE(c.nav.dirty);
  ASSERT_EQ(c.nav.last_settings_change, 1234u);
}

// -- The 0-layer -------------------------------------------------------------

// Holding 0 opens the preset map at once; every key of the top three rows
// picks its preset, and letting go stays on the joystick side.
static void test_zero_layer_picks_presets() {
  NavContext c;
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).preset_layer);
  c.key(k0, true);
  ASSERT_TRUE(app::prod::model_snapshot(c.input, c.ui).preset_layer);
  for (int i = 11; i >= 0; --i) {
    c.pass(100);
    c.tap(static_cast<uint8_t>(i));
    const auto want = static_cast<app::PresetId>(i);
    ASSERT_TRUE(c.state.config().active_preset == want);
    ASSERT_TRUE(c.ui.joystick_mode);
    ASSERT_STREQ(c.toast().c_str(), (std::string("PRESET|") + app::kPresets[i].name).c_str());
    ASSERT_TRUE(app::prod::model_snapshot(c.input, c.ui).preset_layer);  // open while 0 is down
  }
  ASSERT_TRUE(c.nav.settings_dirty);  // went through commit_config: it will be saved
  c.key(k0, false);
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).preset_layer);
  ASSERT_TRUE(c.ui.joystick_mode);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  ASSERT_EQ(c.current(), app::contract::ParamId::JoystickRecipe);

  // From the joystick side it stays there too, and so does the player's own
  // tuning of the preset that is already active.
  c.edit(app::contract::ParamId::NotesOctave, 2);
  c.key(k0, true); c.tap(k1); c.key(k0, false);
  ASSERT_TRUE(c.ui.joystick_mode);
  ASSERT_EQ(c.state.config().joy_families.notes.octave, 2);
}

// Solo is the only preset of its family, so nobody else needs its rows: the
// style chosen before a song is still there when the solo comes round again.
static void test_solo_keeps_its_settings_through_other_presets() {
  NavContext c;
  c.key(k0, true); c.tap(k2); c.key(k0, false);
  c.edit(app::contract::ParamId::SoloStyle, 2);
  c.edit(app::contract::ParamId::SoloOctave, -1);
  const auto mine = c.state.config().joy_families.solo;
  ASSERT_TRUE(mine.style == app::SoloStyle::kBebop);
  c.key(k0, true); c.tap(k5); c.key(k0, false);
  c.key(k0, true); c.tap(k2); c.key(k0, false);
  ASSERT_TRUE(c.state.config().active_preset == app::PresetId::kSolo);
  ASSERT_TRUE(c.state.config().joy_families.solo.style == mine.style);
  ASSERT_EQ(c.state.config().joy_families.solo.octave, mine.octave);
}

// A tap switches sides as ever; a long look at the map, or any use of it,
// does not.
static void test_zero_tap_switches_side_only_when_unused() {
  NavContext c;
  c.key(k0, true); c.input.t += 200; c.key(k0, false);
  ASSERT_TRUE(c.ui.joystick_mode);
  c.tap(k0);
  ASSERT_FALSE(c.ui.joystick_mode);
  c.key(k0, true); c.pass(1500); c.key(k0, false);
  ASSERT_FALSE(c.ui.joystick_mode);
  c.key(k0, true); app::prod::encoder_turn(c.input, c.ui, 1); c.key(k0, false);
  ASSERT_FALSE(c.ui.joystick_mode);
  // CON, BAK and # have nothing to do in the map; they do not act behind it.
  const auto focused = c.current();
  c.key(k0, true);
  app::prod::encoder_click(c.input, c.ui); app::prod::encoder_click(c.input, c.ui);
  app::prod::button_bak(c.input, c.ui); c.tap(kHash);
  c.key(k0, false);
  ASSERT_EQ(c.current(), focused);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Play);
  ASSERT_FALSE(c.ui.joystick_mode);
  // The map belongs to PLAY.
  c.tap(kHash); c.key(k0, true);
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).preset_layer);
  c.key(k0, false);
}

// Keys inside the layer play nothing, whichever is let go first, and a chord
// held since before sounds on until its own key goes up.
static void test_zero_layer_is_silent_and_keeps_the_held_chord() {
  NavContext c; CaptureOns capture; c.router.register_sink(&capture); c.hold_keys_major();
  c.key(k1, true); c.flush();
  ASSERT_EQ(capture.ons.size(), 3u);
  c.key(k0, true);
  c.tap(k3); c.flush();
  c.tap(kA); c.flush();
  c.key(k4, true); c.flush();
  c.key(k0, false); c.key(k4, false); c.flush();
  c.key(k0, true); c.tap(kD); c.tap(k8); c.key(k0, false); c.flush();
  ASSERT_TRUE(c.state.config().active_preset == app::PresetId::kDrone);
  ASSERT_EQ(capture.ons.size(), 3u);
  ASSERT_EQ(capture.offs, 0);
  ASSERT_TRUE(c.engine.held_active());
  ASSERT_EQ(c.nav.active_degree, 1);
  ASSERT_EQ(c.engine.modifier().octave_shift(), 0);     // D tapped, not octave down
  ASSERT_FALSE(c.engine.modifier().manual_inversion());  // 8 picked Drone, not an inversion

  // Released inside the layer, the chord ends there.
  c.key(k0, true); c.key(k1, false); c.flush();
  ASSERT_FALSE(c.engine.held_active());
  ASSERT_EQ(capture.offs, 3);
  c.key(k0, false);
  ASSERT_FALSE(c.nav.holding);
}

// A matrix without diodes reads chord key 2 + 0 + preset key 1 as `*` too.
// That phantom must not become a panic; a real `*` on its own still does.
static void test_phantom_star_in_the_layer_is_not_a_panic() {
  NavContext c; CaptureOns capture; c.router.register_sink(&capture); c.hold_keys_major();
  c.key(k2, true); c.flush();
  c.key(k0, true);
  app::prod::process_keypad_events(c.input, c.ui, {{k1, true}, {kStar, true}});
  c.pass(2000);
  ASSERT_TRUE(c.engine.held_active());
  ASSERT_EQ(capture.all_notes_off, 0);
  app::prod::process_keypad_events(c.input, c.ui, {{k1, false}, {kStar, false}});
  c.key(kStar, true); c.pass(650);
  ASSERT_FALSE(c.engine.held_active());
  ASSERT_FALSE(c.ui.preset_layer);
  c.key(kStar, false);
  ASSERT_TRUE(c.ui.joystick_mode);  // key 1 had picked Lead
  c.key(k0, false);  // nor does the 0 still down switch sides afterwards
  ASSERT_TRUE(c.ui.joystick_mode);
}

// D taps the tempo: the mean of the last taps, a fresh start after 2 s of
// silence, inside the BPM range.
static void test_tap_tempo() {
  NavContext c; c.input.t = 5000;
  auto tap_after = [&](uint32_t ms) { c.input.t += ms; c.tap(kD); };
  c.key(k0, true);
  c.tap(kD);
  ASSERT_EQ(c.state.config().bpm, 120.0f);  // one tap is not a tempo
  ASSERT_STREQ(c.toast().c_str(), "TEMPO|Tap again");
  tap_after(600);
  ASSERT_EQ(c.state.config().bpm, 100.0f);
  ASSERT_EQ(c.state.settings().bpm, 100.0f);
  ASSERT_STREQ(c.toast().c_str(), "TEMPO|100 BPM");
  // Uneven taps average out: 580, 620, 590, 610 ms.
  for (uint32_t ms : {580u, 620u, 590u, 610u}) tap_after(ms);
  ASSERT_EQ(c.state.config().bpm, 100.0f);
  // Only the last taps count, so a new tempo takes over.
  for (int i = 0; i < 4; ++i) tap_after(400);
  ASSERT_EQ(c.state.config().bpm, 150.0f);
  // After a pause the next tap starts over instead of averaging the pause in.
  tap_after(2500);
  ASSERT_EQ(c.state.config().bpm, 150.0f);
  tap_after(500);
  ASSERT_EQ(c.state.config().bpm, 120.0f);
  // Letting 0 go between taps does not lose the count.
  c.key(k0, false); c.input.t += 500; c.key(k0, true); c.tap(kD);
  ASSERT_EQ(c.state.config().bpm, 120.0f);
  tap_after(2500);
  for (int i = 0; i < 5; ++i) tap_after(20);
  ASSERT_EQ(c.state.config().bpm, 300.0f);
  c.key(k0, false);
  ASSERT_FALSE(c.ui.joystick_mode);
  ASSERT_EQ(c.engine.modifier().octave_shift(), 0);
}

static void test_layer_encoder_turns_the_tempo() {
  NavContext c;
  const auto velocity = c.state.config().velocity;
  c.key(k0, true);
  app::prod::encoder_turn(c.input, c.ui, 1); c.input.t += 200;
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().bpm, 122.0f);
  ASSERT_STREQ(c.toast().c_str(), "TEMPO|122 BPM");
  c.key(k0, false);
  c.input.t += 200;
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().bpm, 122.0f);
  ASSERT_EQ(c.state.config().velocity, velocity + 1);  // the knob is back on its cursor
}

// With the clock coming from outside there is no tempo to set.
static void test_tempo_is_left_alone_under_an_external_clock() {
  NavContext c;
  c.edit(app::contract::ParamId::ClockSource, 1);  // Auto -> External
  c.key(k0, true);
  for (int i = 0; i < 3; ++i) { c.input.t += 300; c.tap(kD); }
  ASSERT_EQ(c.state.config().bpm, 120.0f);
  ASSERT_STREQ(c.toast().c_str(), "TEMPO|Ext clock");
  app::prod::encoder_turn(c.input, c.ui, 3);
  ASSERT_EQ(c.state.config().bpm, 120.0f);
  c.key(k0, false);
  ASSERT_FALSE(c.ui.joystick_mode);

  // Auto is external too, for as long as a clock is running.
  NavContext a;
  auto& clock = a.engine.midi_clock();
  for (int i = 0; i < 10; ++i) {
    g_test_time_us += 20833; clock.feed_byte(0xF8, engine::ClockSource::kUsb); clock.update(g_test_time_us);
  }
  ASSERT_TRUE(clock.is_synced());
  a.key(k0, true); a.tap(kD); a.input.t += 400; a.tap(kD);
  ASSERT_EQ(a.state.config().bpm, 120.0f);
  ASSERT_STREQ(a.toast().c_str(), "TEMPO|Ext clock");
}

// -- Toasts ------------------------------------------------------------------

static void test_toasts_confirm_performance_keys() {
  NavContext c; c.hold_keys_major();
  ASSERT_STREQ(c.toast().c_str(), "");
  c.tap(kA); ASSERT_STREQ(c.toast().c_str(), "KEY|C# Major");
  c.tap(kB); ASSERT_STREQ(c.toast().c_str(), "KEY|C Major");
  c.tap(kC); ASSERT_STREQ(c.toast().c_str(), "OCTAVE|+1");
  c.tap(kD); ASSERT_STREQ(c.toast().c_str(), "OCTAVE|0");
  for (int i = 0; i < 4; ++i) c.tap(kD);
  ASSERT_STREQ(c.toast().c_str(), "OCTAVE|-3 (limit)");
  c.tap(k9); ASSERT_STREQ(c.toast().c_str(), "INVERSION|Root");
  c.tap(k9); ASSERT_STREQ(c.toast().c_str(), "INVERSION|1st");
  c.tap(k8); c.tap(k8); ASSERT_STREQ(c.toast().c_str(), "INVERSION|Auto");
  // The longest key and scale still fit the card.
  c.edit(app::contract::ParamId::Scale, 2);
  c.tap(kA); ASSERT_STREQ(c.toast().c_str(), "KEY|C# Harmonic Minor");
  c.key(kStar, true); c.pass(650);
  ASSERT_STREQ(c.toast().c_str(), "PANIC|All notes off");
}

// About 900 ms, then the screen below is redrawn; input is never held up.
static void test_toast_expires_and_does_not_block() {
  NavContext c; c.hold_keys_major();
  c.tap(kC);
  c.key(k1, true);
  ASSERT_EQ(c.nav.active_degree, 1);
  c.pass(899); ASSERT_STREQ(c.toast().c_str(), "OCTAVE|+1");
  c.nav.dirty = false;
  c.pass(1); ASSERT_STREQ(c.toast().c_str(), "");
  ASSERT_TRUE(c.nav.dirty);
  // Still gone after the millisecond counter has run for a month.
  c.input.t = 0x90000000u; ASSERT_STREQ(c.toast().c_str(), "");
}

// The knob announces what changes the whole instrument, on PLAY only: EDIT
// already shows its value large.
static void test_toasts_for_knob_edits() {
  using P = app::contract::ParamId;
  NavContext c;
  ASSERT_TRUE(c.focus(P::VoiceLeading));
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_STREQ(c.toast().c_str(), "VOICE LEADING|Common");
  c.pass(1000);
  ASSERT_TRUE(c.focus(P::Velocity));
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_STREQ(c.toast().c_str(), "");
  c.edit(P::VoiceLeading, 1);
  ASSERT_STREQ(c.toast().c_str(), "");
  c.key(k0, true); c.tap(k4); c.key(k0, false);  // Morph, whose second value is the latch
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(c.current(), P::ChordLatch);
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_STREQ(c.toast().c_str(), "LATCH|On");
  app::prod::encoder_click(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_STREQ(c.toast().c_str(), "PRESET|Pulse");
}

// A latch keeps sounding with the stick at rest. The joystick screen shows
// it; on the chord side it is named when it starts, when it ends and when the
// player arrives there - but not over the change that ended it.
static void test_toast_for_a_running_latch() {
  NavContext c;
  c.key(k0, true); c.tap(k5); c.key(k0, false); c.pass(1000);
  ASSERT_TRUE(c.ui.joystick_mode);
  c.js.latch_active = true; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "");
  c.tap(k0); ASSERT_FALSE(c.ui.joystick_mode);
  ASSERT_STREQ(c.toast().c_str(), "Pulse latched|Hold * to stop");
  c.js.latch_active = false; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "Pulse|Latch released");
  c.js.latch_active = true; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "Pulse latched|Hold * to stop");
  c.key(k0, true); c.tap(k7); c.key(k0, false); c.pass();
  ASSERT_FALSE(c.js.latch_active);
  ASSERT_STREQ(c.toast().c_str(), "PRESET|Voicings");
  // Nothing latched: switching sides needs no comment.
  c.pass(1000); c.tap(k0); c.pass();
  ASSERT_STREQ(c.toast().c_str(), "");
}

// Whatever plays in time is silent without a beat. That is said once each
// time something starts, and only when a clock is really missing.
static void test_toast_when_a_rhythm_waits_for_a_clock() {
  using P = app::contract::ParamId;
  joytest::Player p(app::PresetId::kPulse);
  const auto pass = [&](uint32_t ms) {
    for (uint32_t t = 0; t < ms; t += 10) { app::prod::process_keypad_events(p.ctx, p.ui, {}); p.pass(); }
  };
  const auto toast = [&] {
    const auto m = app::prod::model_snapshot(p.ctx, p.ui);
    return m.toast.active ? std::string(m.toast.title) + "|" + m.toast.value : std::string();
  };
  const auto set = [&](P id, int32_t value) {
    p.edit([&](app::contract::Config& c) { app::parameters::mutate(c, id, value - app::parameters::read(c, id).value); });
  };
  const char* const kMissing = "NO CLOCK|Waiting for sync";

  // Auto falls back on the device's own tempo: everything plays.
  p.push(2); pass(700);  // the pulse waits for the beat
  ASSERT_STREQ(toast().c_str(), "");
  ASSERT_TRUE(p.out.count('n') > 0);
  p.let_go(); pass(300);

  set(P::ClockSource, static_cast<int32_t>(app::contract::ClockSource::External));
  pass(1000);
  ASSERT_STREQ(toast().c_str(), "");  // nothing asked for a beat yet
  p.hold_degree(1); pass(100);
  ASSERT_STREQ(toast().c_str(), "");  // a plain chord needs none
  p.release_degree(1); pass(100);

  p.push(2); pass(30);
  ASSERT_STREQ(toast().c_str(), kMissing);
  pass(1000);
  ASSERT_STREQ(toast().c_str(), "");  // once, however long it is held
  p.let_go(); pass(100);
  p.push(4); pass(30);
  ASSERT_STREQ(toast().c_str(), kMissing);
  p.let_go(); pass(1000);

  p.select(app::PresetId::kSolo); pass(1000);
  p.push(0); pass(30);
  ASSERT_STREQ(toast().c_str(), kMissing);
  p.let_go(); pass(1000);

  set(P::Articulation, static_cast<int32_t>(app::contract::Articulation::Arp));
  p.out.clear();
  p.hold_degree(1); pass(30);
  ASSERT_STREQ(toast().c_str(), kMissing);
  ASSERT_EQ(p.out.count('n'), 1);  // the key is answered, the rest waits
  p.release_degree(1); pass(1000);

  set(P::Articulation, static_cast<int32_t>(app::contract::Articulation::Strum));
  p.hold_degree(1); pass(30);
  ASSERT_STREQ(toast().c_str(), "");  // a single strum plays by itself
  p.release_degree(1); pass(1000);
  set(P::StrumRhythm, 1);
  p.hold_degree(1); pass(30);
  ASSERT_STREQ(toast().c_str(), kMissing);
  p.release_degree(1); pass(1000);

  // A master that sends its tempo but is stopped: another cause, another word.
  auto& clock = p.engine.midi_clock();
  const auto tick = [&](int n) {
    for (int i = 0; i < n; ++i) { clock.feed_byte(0xF8, engine::ClockSource::kUsb); pass(20); }
  };
  tick(48);
  ASSERT_TRUE(clock.is_synced());
  p.key(joytest::Player::key_index(1), true); tick(2);
  ASSERT_STREQ(toast().c_str(), "CLOCK STOPPED|Waiting for Start");
  p.key(joytest::Player::key_index(1), false); tick(60);
  clock.feed_byte(0xFA, engine::ClockSource::kUsb); tick(24);
  p.out.clear();
  p.key(joytest::Player::key_index(1), true); tick(24);
  ASSERT_STREQ(toast().c_str(), "");
  ASSERT_TRUE(p.out.count('n') > 0);
  // Starting over under a held rhythm is no reason to complain.
  clock.feed_byte(0xFA, engine::ClockSource::kUsb); tick(24);
  ASSERT_STREQ(toast().c_str(), "");
}

// The encoder has no say over the tempo while the clock is External, whether
// or not a master is there: the layer must not offer it.
static void test_layer_does_not_offer_a_tempo_it_cannot_set() {
  using P = app::contract::ParamId;
  NavContext c;
  c.key(k0, true);
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).clock_external);
  c.key(k0, false);
  c.edit(P::ClockSource, 1);  // Auto -> External
  c.key(k0, true);
  ASSERT_TRUE(app::prod::model_snapshot(c.input, c.ui).clock_external);
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().bpm, 120.0f);
}

// One port, two roles: the plug on the screen follows the role in force, not
// the one waiting for a restart.
static void test_usb_status_follows_the_port_role() {
  using P = app::contract::ParamId;
  NavContext c;
  c.state.usb_role_state().request(midi::UsbRole::Device);
  c.state.usb_role_state().apply_at_boot();
  c.ui.usb_host = {true, true, false};
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).usb.connected);
  c.edit(P::UsbRole, 1);  // Device -> Host
  ASSERT_EQ(c.state.config().usb_role, app::contract::UsbRole::Host);
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).usb.connected);
  c.state.usb_role_state().apply_at_boot();
  auto usb = app::prod::model_snapshot(c.input, c.ui).usb;
  ASSERT_TRUE(usb.enabled); ASSERT_TRUE(usb.connected); ASSERT_FALSE(usb.recovering);
  c.ui.usb_host = {true, false, false};  // the keyboard is pulled out
  ASSERT_FALSE(app::prod::model_snapshot(c.input, c.ui).usb.connected);
}

static void confirm_reset(NavContext& c);
static void test_toasts_for_saving_and_defaults() {
  using P = app::contract::ParamId;
  NavContext c; c.pass();
  // main.cpp clears settings_dirty once the write is done.
  app::prod::button_menu(c.input, c.ui);
  c.edit(P::Velocity, 1);
  c.pass(1100); c.nav.settings_dirty = false; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "");  // not over the list being edited
  app::prod::button_back(c.input, c.ui); c.pass();
  ASSERT_STREQ(c.toast().c_str(), "SETTINGS|Saved");
  // Playing also changes settings (A = key up); saving those stays quiet.
  c.pass(1000); c.tap(kA); c.pass(1100); c.nav.settings_dirty = false; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "");

  c.ui.storage_blocked = true;
  c.tap(kA); c.pass(1100); c.nav.settings_dirty = false; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "NOT SAVED|See System menu");
  c.pass(1000); c.tap(kA); c.pass(1100); c.nav.settings_dirty = false; c.pass();
  ASSERT_STREQ(c.toast().c_str(), "");  // said once

  confirm_reset(c);
  ASSERT_STREQ(c.toast().c_str(), "DEFAULTS|Restored");
}

// The keys' map is the first thing PLAY shows and comes back when the player
// has stopped for a while, but never under a chord or a rhythm that goes on.
static void test_key_map_returns_after_a_silence() {
  NavContext c;
  app::apply_progression_mode(c.engine, app::ProgressionMode::kMajor, c.state.settings());
  const auto resting = [&](uint32_t ms) {
    c.input.t += ms;
    app::prod::process_keypad_events(c.input, c.ui, {});
    return app::prod::model_snapshot(c.input, c.ui).resting;
  };
  ASSERT_TRUE(resting(10));
  c.key(0, true);
  ASSERT_FALSE(resting(60000));  // held for as long as the player likes
  c.key(0, false);
  ASSERT_FALSE(resting(3000));   // time to read the chord just played
  ASSERT_TRUE(resting(3000));
  c.engine.pulse_start(2, 0, 90);
  ASSERT_FALSE(resting(60000));  // latched: it plays on without a key
  c.engine.pulse_stop();
  ASSERT_TRUE(resting(6000));
}

// -- Encoder acceleration ----------------------------------------------------

static void test_fast_turns_cover_ground_and_slow_ones_do_not() {
  using P = app::contract::ParamId;
  NavContext c;
  auto turn = [&](uint32_t dt, int8_t d) { c.input.t += dt; app::prod::encoder_turn(c.input, c.ui, d); };
  c.input.t = 30;  // even right after power-up
  turn(0, 1); ASSERT_EQ(c.state.config().velocity, 91);
  for (int i = 0; i < 5; ++i) turn(80, 1);
  ASSERT_EQ(c.state.config().velocity, 96);
  c.edit(P::Velocity, -80); turn(500, 1);
  const int start = c.state.config().velocity;
  for (int i = 0; i < 20; ++i) turn(20, 1);
  ASSERT_EQ(c.state.config().velocity, 127);  // 20 quick clicks reach the end
  ASSERT_GT(127 - start, 60);
  // Turning back is exact again: the correction is never as wild as the turn.
  turn(20, -1); ASSERT_EQ(c.state.config().velocity, 126);
  turn(20, -1); ASSERT_LT(c.state.config().velocity, 125);

  // Clicks that pile up in one pass keep the speed of the movement.
  turn(500, -1); const int slow = c.state.config().velocity;
  turn(20, -1); const int first = slow - c.state.config().velocity;
  turn(0, -1);
  ASSERT_EQ(slow - c.state.config().velocity, 2 * first);

  // Names go one at a time however fast the knob spins.
  ASSERT_TRUE(c.focus(P::Scale));
  for (int i = 1; i <= 6; ++i) { turn(10, 1); ASSERT_EQ(c.state.config().scale, i); }
  c.tap(kHash);
  for (int i = 1; i <= 4; ++i) { turn(10, 1); ASSERT_EQ(c.ui.select_cursor, i); }
}

// -- Walking through the menus ----------------------------------------------

// The cursor's own value can lose its effect behind its back. The next one
// stands in, both directions still move, and it returns when it matters again.
static void test_play_cursor_leaves_a_value_that_stopped_mattering() {
  using P = app::contract::ParamId;
  NavContext c;
  c.edit(P::PlayTrigger, -1);  // Shot
  ASSERT_TRUE(c.focus(P::Duration));
  c.edit(P::PlayTrigger, 1);   // Hold
  ASSERT_EQ(c.current(), P::ChordChannel);
  const auto duration = c.state.config().duration_ms;
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_EQ(c.state.config().duration_ms, duration);
  ASSERT_EQ(c.state.config().chord_channel, 1u);
  c.edit(P::PlayTrigger, -1); ASSERT_EQ(c.current(), P::Duration);
  c.edit(P::PlayTrigger, 1);
  app::prod::button_bak(c.input, c.ui); ASSERT_EQ(c.current(), P::PlayTrigger);
  app::prod::encoder_click(c.input, c.ui); ASSERT_EQ(c.current(), P::ChordChannel);
  c.edit(P::Articulation, -1);  // Chord -> Arp: Roll has no effect
  ASSERT_TRUE(c.focus(P::Velocity));
  app::prod::button_bak(c.input, c.ui); ASSERT_EQ(c.current(), P::VoiceLeading);
}

// Whatever is edited, from the menu or behind it, the list keeps exactly one
// selected row, it is a visible one, and the next click moves from there.
static void test_menu_selection_survives_rows_coming_and_going() {
  using P = app::contract::ParamId;
  NavContext c;
  auto selected = [&] {
    const auto m = app::prod::model_snapshot(c.input, c.ui);
    int found = 0;
    for (uint8_t i = 0; i < m.row_count; ++i)
      if (m.rows[i].selected) { ++found; ASSERT_EQ(i, c.ui.select_cursor); ASSERT_EQ(m.rows[i].parameter, c.ui.selected_parameter); }
    ASSERT_EQ(found, 1);
  };
  c.tap(kHash);
  select_row(c, P::Articulation);
  app::prod::encoder_click(c.input, c.ui);
  for (int i = 0; i < 4; ++i) { app::prod::encoder_turn(c.input, c.ui, 1); }
  app::prod::button_back(c.input, c.ui); selected();

  // A row that vanishes from under the cursor hands over to a neighbour.
  auto config = c.state.config(); config.articulation = app::contract::Articulation::Arp;
  ASSERT_TRUE(app::commit_config(c.input, config));
  select_row(c, P::ArpGate); selected();
  config = c.state.config(); config.articulation = app::contract::Articulation::Chord;
  ASSERT_TRUE(app::commit_config(c.input, config)); c.pass(); selected();
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);

  // Rows added above it do not change which one is selected.
  select_row(c, P::Bpm);
  config = c.state.config(); config.articulation = app::contract::Articulation::Arp;
  ASSERT_TRUE(app::commit_config(c.input, config)); c.pass(); selected();
  ASSERT_EQ(c.ui.selected_parameter, P::Bpm);
}

// Two-valued rows flip on a press, whatever they are called; only BLE did.
static void test_two_valued_rows_flip_in_the_list() {
  using P = app::contract::ParamId;
  NavContext c;
  app::prod::button_system(c.input, c.ui);
  for (const P id : {P::KeypadAsJoy, P::BleEnabled, P::JoystickInvertX}) {
    select_row(c, id);
    const auto before = app::parameters::read(c.state.config(), id).value;
    app::prod::encoder_click(c.input, c.ui);
    ASSERT_EQ(app::parameters::read(c.state.config(), id).value, 1 - before);
    ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
    app::prod::encoder_click(c.input, c.ui);
    ASSERT_EQ(app::parameters::read(c.state.config(), id).value, before);
  }
  select_row(c, P::ClockSource);
  app::prod::encoder_click(c.input, c.ui);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Edit);
}

// The keypad keeps playing behind the menus, so an edit can be heard while it
// is made; a question on screen takes the keys away.
static void test_chords_play_behind_the_menus() {
  using P = app::contract::ParamId;
  NavContext c; CaptureOns capture; c.router.register_sink(&capture); c.hold_keys_major();
  c.tap(kHash);
  select_row(c, P::Voicing);
  app::prod::encoder_click(c.input, c.ui);
  c.key(k1, true); c.flush();
  ASSERT_EQ(capture.ons.size(), 3u);
  const int lowest = std::min({capture.ons[0].note, capture.ons[1].note, capture.ons[2].note});
  // Turning the value re-strikes the held chord with it.
  capture.ons.clear();
  app::prod::encoder_turn(c.input, c.ui, 1); c.flush();  // Default -> Drop2
  ASSERT_EQ(capture.ons.size(), 3u);
  ASSERT_LT(std::min({capture.ons[0].note, capture.ons[1].note, capture.ons[2].note}), lowest);
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Edit);
  c.key(k1, false); c.flush();
  ASSERT_FALSE(c.engine.held_active());

  app::prod::button_system(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, 100);
  while (c.ui.selected_action != app::contract::ConfirmationAction::Reset) app::prod::encoder_turn(c.input, c.ui, -1);
  app::prod::encoder_click(c.input, c.ui);
  capture.ons.clear();
  c.tap(k1); c.tap(kA); c.flush();
  ASSERT_TRUE(capture.ons.empty());
  ASSERT_EQ(c.state.config().key, 0u);
}

// A and B move the chord being held along with the name on the screen, as the
// octave and inversion keys do.
static void test_key_change_moves_the_held_chord() {
  NavContext c; CaptureOns capture; c.router.register_sink(&capture); c.hold_keys_major();
  c.edit(app::contract::ParamId::Humanize, -40);
  c.key(k1, true); c.flush(); capture.ons.clear();
  c.tap(kA); c.flush();
  ASSERT_EQ(capture.ons.size(), 3u);
  ASSERT_EQ(capture.offs, 3);
  bool pitch[12] = {};
  for (const auto& on : capture.ons) pitch[on.note % 12] = true;
  ASSERT_TRUE(pitch[1] && pitch[5] && pitch[8]);  // C# F G#
  ASSERT_STREQ(app::prod::model_snapshot(c.input, c.ui).active_chord_symbol, "C#");
}

// Trigger edited while a key is down: the release still ends the chord.
static void test_release_ends_the_chord_after_a_trigger_edit() {
  NavContext c; c.hold_keys_major();
  c.key(k1, true); c.flush();
  c.edit(app::contract::ParamId::PlayTrigger, -1);  // Hold -> Shot
  c.key(k1, false); c.flush();
  ASSERT_FALSE(c.engine.held_active());
  ASSERT_FALSE(c.nav.holding);
}

// Keypad-as-joystick: rolling from one direction to the next lets go of the
// first key last, and the second direction has to survive that.
static void test_rolling_between_keypad_directions_keeps_the_second() {
  NavContext c;
  c.edit(app::contract::ParamId::KeypadAsJoy, 1);
  c.key(k1, true); ASSERT_EQ(c.js.keypad_dir, 3);
  c.key(k2, true); ASSERT_EQ(c.js.keypad_dir, 2);
  c.key(k1, false); ASSERT_EQ(c.js.keypad_dir, 2);
  c.key(k2, false); ASSERT_EQ(c.js.keypad_dir, -1);
}

// The knob passes B to reach C, like the A and B keys: it is a wheel.
static void test_key_wraps_on_the_knob() {
  NavContext c;
  ASSERT_TRUE(c.focus(app::contract::ParamId::Key));
  app::prod::encoder_turn(c.input, c.ui, -1);
  ASSERT_STREQ(c.state.config().key_name, "B");
  app::prod::encoder_turn(c.input, c.ui, 1);
  ASSERT_STREQ(c.state.config().key_name, "C");
}

// Holding the knob against an end stop changes nothing, so nothing is saved.
static void test_an_edit_without_a_change_is_not_saved() {
  NavContext c;
  c.edit(app::contract::ParamId::Velocity, 100);
  c.nav.settings_dirty = false;
  const auto revision = c.nav.settings_revision;
  c.edit(app::contract::ParamId::Velocity, 1);
  ASSERT_FALSE(c.nav.settings_dirty);
  ASSERT_EQ(c.nav.settings_revision, revision);
}

// Every way in has its way out: `*`, BAK and # from each depth.
static void test_every_screen_leads_back_to_play() {
  using N = app::contract::NavigationMode;
  using Action = app::contract::ConfirmationAction;
  NavContext c;
  auto open_action = [&](Action action) {
    app::prod::button_system(c.input, c.ui);
    app::prod::encoder_turn(c.input, c.ui, 100);
    while (c.ui.selected_action != action) app::prod::encoder_turn(c.input, c.ui, -1);
    app::prod::encoder_click(c.input, c.ui);
  };
  for (const Action action : {Action::Panic, Action::Reset, Action::Reboot, Action::Dfu, Action::Info, Action::Calibrate}) {
    for (int way = 0; way < 4; ++way) {
      open_action(action);
      if (way == 0) { c.tap(kStar); c.tap(kStar); }
      if (way == 1) { app::prod::button_bak(c.input, c.ui); app::prod::button_bak(c.input, c.ui); }
      if (way == 2) c.tap(kHash);
      if (way == 3) { c.key(kStar, true); c.pass(650); c.key(kStar, false); }
      ASSERT_EQ(c.ui.navigation_mode, N::Play);
      ASSERT_FALSE(c.ui.info_open); ASSERT_FALSE(c.ui.calibration_open);
      ASSERT_EQ(c.ui.confirmation_action, Action::None);
      ASSERT_FALSE(c.ui.reboot_pending); ASSERT_FALSE(c.ui.dfu_reboot_pending);
    }
  }
}

// Repeat with an arpeggio or a strum rhythm is the pattern going round on the
// beat. The main loop used to start it over every Duration, cut to one beat.
static void test_repeat_loops_a_pattern_and_restrikes_a_chord() {
  using P = app::contract::ParamId;
  NavContext c; c.hold_keys_major();
  auto config = c.state.config();
  config.play_trigger = 2; config.duration_ms = 300; config.humanize = 0;
  config.articulation = app::contract::Articulation::Arp;
  config.arp_rate = 1;  // eighths, 250 ms at 120
  ASSERT_TRUE(app::commit_config(c.input, config));
  struct Times final : midi::TransportSink {
    std::vector<uint64_t> on;
    void send_note_on(uint8_t, uint8_t, uint8_t) override { on.push_back(g_test_time_us / 1000); }
    void send_note_off(uint8_t, uint8_t, uint8_t) override {}
    void send_pitch_bend(uint8_t, int16_t) override {}
    void send_control_change(uint8_t, uint8_t, uint8_t) override {}
  } sink;
  c.router.register_sink(&sink);
  // main.cpp's pass: strike again when due, then the engine.
  const auto run = [&](uint32_t ms) {
    for (uint32_t i = 0; i < ms; ++i) {
      g_test_time_us += 1000; ++c.input.t; esp_timer_fire_pending();
      if (c.nav.holding && c.nav.repeat_next_ms && static_cast<int32_t>(c.input.t - c.nav.repeat_next_ms) >= 0) {
        c.engine.trigger_step(static_cast<size_t>(c.nav.active_degree - 1), engine::TriggerMode::kOneShot);
        c.nav.repeat_next_ms = c.input.t + c.state.settings().note_length_ms;
      }
      if (i % 5 == 0) c.engine.loop();
    }
  };
  run(20);
  c.key(k1, true);
  run(4000);
  ASSERT_GE(sink.on.size(), size_t(16));
  for (size_t i = 2; i < sink.on.size(); ++i) ASSERT_NEAR(sink.on[i] - sink.on[i - 1], 250, 1);

  // Turned into plain chords under the finger, the key goes on repeating.
  c.edit(P::Articulation, -2);
  ASSERT_EQ(c.state.config().articulation, app::contract::Articulation::Chord);
  run(100);
  sink.on.clear();
  run(1500);
  ASSERT_NEAR(sink.on.size(), 5 * 3, 3);
  // And back into an arpeggio.
  c.edit(P::Articulation, 2);
  run(100);
  sink.on.clear();
  run(2000);
  ASSERT_NEAR(sink.on.size(), 8, 1);

  c.key(k1, false);
  run(300);
  sink.on.clear();
  run(1000);
  ASSERT_TRUE(sink.on.empty());
}

// A Shot of a pattern keeps its chord marked on the screen while it plays.
static void test_a_shot_of_a_pattern_is_shown_as_long_as_it_sounds() {
  NavContext c; c.hold_keys_major();
  auto config = c.state.config();
  config.play_trigger = 0;
  config.articulation = app::contract::Articulation::Arp;
  config.arp_rate = 0;  // three quarters: 1.5 s at 120
  ASSERT_TRUE(app::commit_config(c.input, config));
  c.engine.loop();
  c.tap(k1);
  int shown_ms = 0;
  for (int i = 0; i < 300; ++i) {
    g_test_time_us += 10000; esp_timer_fire_pending(); c.engine.loop(); c.pass(10);
    if (app::prod::model_snapshot(c.input, c.ui).performance_active) shown_ms += 10;
  }
  ASSERT_GE(shown_ms, 1000);
  ASSERT_LE(shown_ms, 1600);
  ASSERT_EQ(c.nav.chord_flash_until, 0u);
}

int main() {
  TEST_SUITE("Physical navigation");
  RUN_TEST(test_play_quick_adjusts_velocity); RUN_TEST(test_select_edit_live_back);
  RUN_TEST(test_filter_selection_and_menu_returns_to_play); RUN_TEST(test_edit_does_not_rollback);
  RUN_TEST(test_play_quick_adjust_is_independent_of_select_exploration);
  RUN_TEST(test_play_cursor_con_tap_steps_forward_and_wraps);
  RUN_TEST(test_bak_steps_backward_and_star_stays_a_noop);
  RUN_TEST(test_play_cursor_rotate_edits_the_focused_token);
  RUN_TEST(test_joystick_cursor_toggles_recipe_and_one_param);
  RUN_TEST(test_zero_toggle_does_not_disturb_either_cursor);
  RUN_TEST(test_play_cursor_channel_edit_flushes_old_channel);
  RUN_TEST(test_hash_tap_opens_menu_and_long_hash_opens_system);
  RUN_TEST(test_star_long_press_is_panic);
  RUN_TEST(test_panic_restarts_voice_leading);
  RUN_TEST(test_velocity_edit_reaches_the_next_chords_note_on);
  RUN_TEST(test_reset_restores_factory_defaults);
  RUN_TEST(test_first_push_on_a_new_device_is_music);
  RUN_TEST(test_reset_cancel_changes_nothing);
  RUN_TEST(test_genre_scale_keeps_its_display_name_across_unrelated_edits);
  RUN_TEST(test_commit_config_is_the_single_live_path);
  RUN_TEST(test_zero_layer_picks_presets);
  RUN_TEST(test_solo_keeps_its_settings_through_other_presets);
  RUN_TEST(test_zero_tap_switches_side_only_when_unused);
  RUN_TEST(test_zero_layer_is_silent_and_keeps_the_held_chord);
  RUN_TEST(test_phantom_star_in_the_layer_is_not_a_panic);
  RUN_TEST(test_tap_tempo);
  RUN_TEST(test_layer_encoder_turns_the_tempo);
  RUN_TEST(test_tempo_is_left_alone_under_an_external_clock);
  RUN_TEST(test_toasts_confirm_performance_keys);
  RUN_TEST(test_toast_expires_and_does_not_block);
  RUN_TEST(test_toasts_for_knob_edits);
  RUN_TEST(test_toast_for_a_running_latch);
  RUN_TEST(test_toast_when_a_rhythm_waits_for_a_clock);
  RUN_TEST(test_layer_does_not_offer_a_tempo_it_cannot_set);
  RUN_TEST(test_usb_status_follows_the_port_role);
  RUN_TEST(test_toasts_for_saving_and_defaults);
  RUN_TEST(test_key_map_returns_after_a_silence);
  RUN_TEST(test_fast_turns_cover_ground_and_slow_ones_do_not);
  RUN_TEST(test_play_cursor_leaves_a_value_that_stopped_mattering);
  RUN_TEST(test_menu_selection_survives_rows_coming_and_going);
  RUN_TEST(test_two_valued_rows_flip_in_the_list);
  RUN_TEST(test_chords_play_behind_the_menus);
  RUN_TEST(test_key_change_moves_the_held_chord);
  RUN_TEST(test_release_ends_the_chord_after_a_trigger_edit);
  RUN_TEST(test_rolling_between_keypad_directions_keeps_the_second);
  RUN_TEST(test_key_wraps_on_the_knob);
  RUN_TEST(test_an_edit_without_a_change_is_not_saved);
  RUN_TEST(test_every_screen_leads_back_to_play);
  RUN_TEST(test_repeat_loops_a_pattern_and_restrikes_a_chord);
  RUN_TEST(test_a_shot_of_a_pattern_is_shown_as_long_as_it_sounds);
  test_print_result(); return g_fail ? 1 : 0;
}
