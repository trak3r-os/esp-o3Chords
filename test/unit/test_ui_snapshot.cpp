#include "../framework.h"
#include "app/production_ui.h"
#include "app/settings_bridge.h"
#include "app/state.h"
#include "app/joystick_state.h"
#include "engine/engine.h"
#include "midi/router.h"
#include "midi/ble_midi.h"
#include "midi/usb_device_midi.h"
#include "../tools/screens.h"
#include "app/parameters.h"
#include "engine/music_theory.h"
#include "engine/pulse_player.h"
#include "golden.h"
#include "joy_stub.h"
#include "ui/display_names.h"
#include "ui/widgets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

struct SnapshotContext {
  app::AppState state; engine::Engine engine; midi::Router router;
  midi::BleMidi ble{router}; midi::UsbDeviceMidi usb{router}; app::JoystickState js;
  app::UiNavState nav; std::vector<engine::ProgressionStep> steps;
  app::InputContext input{state, engine, router, ble, usb, js, nav, steps, 0}; app::prod::UiState ui;
  SnapshotContext() { state.sanitize(); engine.begin(); engine.set_router(&router); app::apply_settings(state, engine, ble, usb); app::prod::begin(ui, input); }
};

static bool has_row(const app::contract::UiModel& m, app::contract::ParamId id, const char* value) {
  for (uint8_t i = 0; i < m.row_count; ++i) if (m.rows[i].parameter == id && std::string(m.rows[i].value) == value) return true;
  return false;
}

static void test_home_snapshot_contains_musical_and_transport_state() {
  SnapshotContext c; auto m = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_EQ(m.navigation.mode, app::contract::NavigationMode::Play);
  ASSERT_TRUE(std::string(m.config.key_name) == "C"); ASSERT_TRUE(std::string(m.config.scale_name) == "Major");
  ASSERT_TRUE(std::string(m.articulation_name) == "Chord"); ASSERT_TRUE(std::string(m.joystick_legend).find("JOY") == 0);
  ASSERT_EQ(m.config.bpm, 120.0f); ASSERT_TRUE(m.restart_required);
}

static void test_select_snapshot_has_real_values_and_actions() {
  SnapshotContext c; app::prod::button_menu(c.input, c.ui);  // Play -> Select (`#`; encoder push now steps the PLAY cursor instead).
  auto chord = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(has_row(chord, app::contract::ParamId::Velocity, "90"));
  ASSERT_TRUE(has_row(chord, app::contract::ParamId::Bpm, "120 BPM"));
  app::prod::button_back(c.input, c.ui);    // Select -> Play.
  // `0` toggles joystick_mode; the next Select entry picks it up as the filter.
  app::prod::process_keypad_events(c.input, c.ui, {{13, true}, {13, false}});
  app::prod::button_menu(c.input, c.ui);
  auto joystick = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(has_row(joystick, app::contract::ParamId::LeadChannel, "1"));
  app::prod::button_system(c.input, c.ui);  // Jumps straight to System, regardless of prior filter.
  auto system = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(has_row(system, app::contract::ParamId::ChordChannel, "1"));
  bool panic = false; for (uint8_t i = 0; i < system.row_count; ++i) panic |= system.rows[i].action == app::contract::ConfirmationAction::Panic;
  ASSERT_TRUE(panic);
}

static void test_edit_feedback_tracks_selected_param() {
  SnapshotContext c; app::prod::button_menu(c.input, c.ui);  // Play -> Select.
  app::prod::encoder_click(c.input, c.ui);  // Select -> Edit.
  auto m = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(m.feedback.active); ASSERT_EQ(m.feedback.parameter, app::contract::ParamId::Key); ASSERT_EQ(m.feedback.value, 0);
}

// Every screen of tools/screens.h that is drawn from plain data, pixel for
// pixel. `screen_dump <name>` shows one, contact_sheet.py all of them.
static void test_screens_match_their_goldens() {
  int checked = 0;
  for (const auto& screen : screens::all()) {
    if (!screen.golden) continue;  // boot_screen has its own, in test_golden_snapshots
    screens::Rig rig;
    screens::render(screen, rig);
    std::string message;
    const std::string name = std::string("ui_") + screen.name;
    const bool ok = golden::check(name.c_str(), golden::dump_screen(rig.oled), message);
    if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
    ASSERT_TRUE(ok);
    ++checked;
  }
  ASSERT_TRUE(checked > 40);
}

// What a listener hears, to compare the pictures with.
struct Listener final : midi::TransportSink {
  std::vector<int> played;
  std::multiset<int> sounding;
  int last_bend = 0, bends = 0;
  explicit Listener(screens::Rig& rig) {
    rig.router.register_sink(this);
    rig.run(screens::Rig::kPassMs);  // the engine learns of it on its next pass
  }
  void send_note_on(uint8_t, uint8_t note, uint8_t) override { played.push_back(note); sounding.insert(note); }
  void send_note_off(uint8_t, uint8_t note, uint8_t) override { sounding.erase(note); }
  void send_pitch_bend(uint8_t, int16_t value) override { bends += value != last_bend; last_bend = value; }
  void send_control_change(uint8_t, uint8_t, uint8_t) override {}
};

static bool shows(screens::Rig& rig, const char* text) { rig.draw(); return stub::screen_contains(text); }

static void render_named(const char* name, screens::Rig& rig) {
  for (const auto& screen : screens::all())
    if (std::string(screen.name) == name) { screens::render(screen, rig); return; }
  ASSERT_TRUE(false);
}

// Each joystick screen tells what pushing the stick does while it is at rest.
static void test_joystick_screens_state_their_hint_at_rest() {
  for (const auto& info : app::kPresets) {
    screens::Rig rig;
    screens::at_rest(rig, info.id);
    ASSERT_TRUE(shows(rig, info.name));
    if (!stub::screen_contains(info.hint)) std::fprintf(stderr, "  %s: %s\n", info.name, info.hint);
    ASSERT_TRUE(stub::screen_contains(info.hint));
  }
}

static void test_preset_layer_shows_every_preset_the_tap_key_and_the_tempo() {
  screens::Rig rig;
  render_named("layer", rig);
  for (const char* word : {"Lead", "Solo", "Harp", "Bass", "Morph", "Pulse", "Color", "Disc", "Voice", "Drone",
                           "Bend", "Macro", "Tap", "120", "BPM"})
    ASSERT_TRUE(stub::screen_contains(word));
}

// The layer opens over PLAY and over a joystick screen alike.
static void test_the_model_opens_the_preset_layer() {
  screens::Rig rig;
  rig.ui.preset_layer = true;
  ui::render_production_screen(rig.oled, {rig.input, rig.ui});
  ASSERT_TRUE(stub::screen_contains("Tap"));
  ASSERT_FALSE(stub::screen_contains("Velocity"));
}

static void test_a_toast_pops_up_over_the_open_screen_and_goes() {
  screens::Rig rig;
  rig.tap(3);  // A: a semitone up
  ASSERT_TRUE(shows(rig, "C# Major"));
  ASSERT_TRUE(stub::screen_contains("Velocity"));  // what the encoder holds stays readable
  rig.settle();
  ASSERT_FALSE(shows(rig, "C# Major"));
}

static void test_a_stick_that_must_recentre_says_so() {
  screens::Rig rig;
  render_named("bend_recenter", rig);
  ASSERT_TRUE(stub::screen_contains("Release the stick"));
  ASSERT_FALSE(stub::screen_contains("Pitch and vibrato"));
  rig.let_go();
  ASSERT_FALSE(shows(rig, "Release the stick"));
  ASSERT_TRUE(stub::screen_contains("Pitch and vibrato"));
  // Only while the stick is really pushed, however long the flag stays.
  screens::Rig live;
  screens::at_rest(live, app::PresetId::kBend);
  live.input.js.bend_neutral_required = true;
  ASSERT_FALSE(shows(live, "Release the stick"));
  live.input.js.raw_x = 400;
  ASSERT_TRUE(shows(live, "Release the stick"));
}

// Turns one row through its values and checks that both halves are drawn whole.
static void check_menu_row(app::PresetId preset, app::contract::ParameterFilter filter,
                           const app::parameters::Descriptor& row) {
  screens::Rig rig;
  screens::at_rest(rig, preset);
  if (!app::parameters::visible(rig.state.config(), row.id, filter)) return;
  rig.ui.navigation_mode = app::contract::NavigationMode::Select;
  rig.ui.parameter_filter = filter;
  rig.ui.selected_parameter = row.id;
  for (int step = 0; step <= std::min<int>(row.max - row.min, 24); ++step, rig.set(row.id, 1)) {
    ui::render_production_screen(rig.oled, {rig.input, rig.ui});
    char label[24], value[24];
    app::parameters::format(rig.state.config(), row.id, label, sizeof(label), value, sizeof(value));
    const char* shown = ui::display_value(rig.state.config(), row.id, value);
    // Bluetooth reads "On, waiting": its switch and its link in one value.
    const bool whole = stub::screen_contains(ui::display_label(row.id, label)) &&
        (row.id == app::contract::ParamId::BleEnabled || stub::screen_contains(shown));
    if (!whole) std::fprintf(stderr, "  %s / %s is cut\n", label, shown);
    ASSERT_TRUE(whole);
  }
}

static void test_menu_rows_have_room_for_label_and_value() {
  size_t count = 0;
  const auto* rows = app::parameters::all(count);
  for (size_t i = 0; i < count; ++i) {
    check_menu_row(app::PresetId::kLead, app::contract::ParameterFilter::Chord, rows[i]);
    check_menu_row(app::PresetId::kLead, app::contract::ParameterFilter::System, rows[i]);
    for (const auto& info : app::kPresets)
      check_menu_row(info.id, app::contract::ParameterFilter::Joystick, rows[i]);
  }
}

// -- The pictures against what is heard ------------------------------------------

// The improviser plans ahead of the sound; the line may not.
static void test_the_solo_line_ends_on_the_note_that_sounds() {
  screens::Rig rig;
  screens::at_rest(rig, app::PresetId::kSolo, 6);
  Listener ear(rig);
  rig.push(1);
  int compared = 0;
  for (int frame = 0; frame < 120; ++frame) {
    rig.run(screens::Rig::kFrameMs);
    if (ear.played.empty()) continue;
    const auto preview = app::joystick_preview(rig.input);
    int newest = 0;
    for (uint8_t i = 0; i < preview.solo_trail_count; ++i) if (preview.solo_trail[i]) newest = preview.solo_trail[i];
    // Humanize moves a note a few ms around its tick, so the one just before
    // or after it may be on the screen, never one that is further off.
    const size_t n = ear.played.size();
    const bool heard = newest == ear.played[n - 1] || (n > 1 && newest == ear.played[n - 2]);
    if (!heard) std::fprintf(stderr, "  frame %d: %d drawn, %d heard\n", frame, newest, ear.played[n - 1]);
    ASSERT_TRUE(heard);
    ++compared;
  }
  ASSERT_TRUE(compared > 100);
  ASSERT_TRUE(ear.played.size() > 8);
}

static void test_a_finished_solo_gives_the_steering_back() {
  screens::Rig rig;
  screens::at_rest(rig, app::PresetId::kSolo, 6);
  ASSERT_TRUE(shows(rig, "Calm"));
  rig.push(1);
  rig.run(1500);
  ASSERT_FALSE(shows(rig, "Calm"));
  rig.let_go();
  rig.run(300);
  ASSERT_TRUE(shows(rig, "Calm"));
}

// A filled block is a chord that rings, under a playhead that runs on time.
static void test_the_pulse_lane_agrees_with_the_chord_that_rings() {
  screens::Rig rig;
  screens::at_rest(rig, app::PresetId::kPulse, 2);
  rig.set(app::contract::ParamId::Humanize, -100);
  Listener ear(rig);
  rig.push(5);
  rig.run(500);
  int agree = 0, ringing = 0, silent = 0;
  constexpr int kLooks = 400;
  for (int look = 0; look < kLooks; ++look) {
    rig.run(7);
    const auto preview = app::joystick_preview(rig.input);
    const auto& pattern = engine::pulse_pattern(static_cast<uint8_t>(preview.active_dir));
    const int now = preview.pulse_tick % pattern.length;
    bool filled = false;
    for (uint8_t i = 0; i < pattern.num_hits; ++i)
      filled |= now >= pattern.hits[i].tick && now < pattern.hits[i].tick + pattern.gate;
    const bool rings = !ear.sounding.empty();
    agree += filled == rings;
    rings ? ++ringing : ++silent;
  }
  ASSERT_TRUE(ringing > 40);
  ASSERT_TRUE(silent > 40);
  ASSERT_TRUE(agree > kLooks * 9 / 10);  // the rest are looks within a tick of an edge
}

static void test_the_harp_points_at_the_string_it_plucked() {
  screens::Rig rig;
  screens::at_rest(rig, app::PresetId::kHarp, 1);
  Listener ear(rig);
  int plucks = 0;
  for (int step = 1; step <= 18; ++step) {
    const size_t before = ear.played.size();
    rig.to(0, step * 0.05f, 60);
    const auto preview = app::joystick_preview(rig.input);
    if (ear.played.size() == before) continue;
    ASSERT_TRUE(preview.harp_cursor >= 0 && preview.harp_cursor < preview.harp_count);
    ASSERT_EQ(static_cast<int>(preview.harp_notes[preview.harp_cursor]), ear.played.back());
    ASSERT_TRUE((preview.harp_ringing >> preview.harp_cursor) & 1);
    char note[8];
    engine::midi_note_label(static_cast<uint8_t>(ear.played.back()), note, sizeof(note));
    note[1] = '\0';  // the octave is a subscript
    ASSERT_TRUE(shows(rig, note));
    ++plucks;
  }
  ASSERT_TRUE(plucks >= 3);
}

// Vibrato swings the bend that is sent, not the reading.
static void test_the_bend_reading_is_steady_under_vibrato() {
  screens::Rig rig;
  screens::at_rest(rig, app::PresetId::kBend, 5);
  Listener ear(rig);
  rig.to(0.75f, 0.6f, 100);
  rig.run(60);
  ASSERT_TRUE(shows(rig, "+7.0"));
  const int before = ear.bends;
  for (int frame = 0; frame < 40; ++frame) {
    rig.run(screens::Rig::kFrameMs);
    ASSERT_TRUE(shows(rig, "+7.0"));
  }
  ASSERT_TRUE(ear.bends > before + 20);
}

// At a tempo between two numbers the reading settles on one of them.
static void test_a_followed_tempo_does_not_flicker() {
  for (const float bpm : {86.2f, 90.5f, 123.5f, 174.0f}) {
    screens::Rig rig;
    std::srand(3);
    double tick = rig.input.t;
    std::set<int> shown;
    for (int i = 0; i < 24 * 30; ++i) {
      tick += 60000.0 / bpm / 24;
      const double arrives = tick + std::rand() % 3 - 1;  // USB carries MIDI in 1 ms frames
      if (arrives > rig.input.t) rig.run(static_cast<uint32_t>(std::lround(arrives - rig.input.t)));
      rig.engine.midi_clock().feed_byte(0xF8, engine::ClockSource::kUsb);
      if (i > 24 * 4) shown.insert(rig.model().tempo);
    }
    ASSERT_EQ(static_cast<int>(shown.size()), 1);
    ASSERT_TRUE(std::fabs(*shown.begin() - bpm) <= 1.0f);
  }
}

// The Drone dial names the lowest note of the chord each direction holds,
// octave included, whatever the chords are built from.
static void test_the_drone_dial_names_what_sounds() {
  int compared = 0;
  for (const char* source : {"Degrees", "Scale", "Chord tones", "Intervals", "Pentatonic"}) {
    for (int dir = 0; dir < 8; ++dir) {
      screens::Rig rig;
      screens::at_rest(rig, app::PresetId::kDrone);
      rig.choose(app::contract::ParamId::NotesSource, source);
      rig.settle();
      const std::string label = app::joystick_preview(rig.input).compass[dir];
      Listener ear(rig);
      rig.push(dir);
      rig.run(100);
      ASSERT_FALSE(ear.played.empty());
      char first[8];
      engine::midi_note_label(static_cast<uint8_t>(ear.played.front()), first, sizeof(first));
      if (label != first) std::fprintf(stderr, "  %s, direction %d: %s drawn, %s heard\n", source, dir, label.c_str(), first);
      ASSERT_TRUE(label == first);
      ++compared;
    }
  }
  ASSERT_EQ(compared, 40);
}

// -- Words that follow the state ---------------------------------------------------

static void test_a_latched_effect_says_how_to_stop_it() {
  {
    screens::Rig rig;
    screens::at_rest(rig, app::PresetId::kSolo, 1);
    screens::latch(rig);
    rig.push(0); rig.run(300); rig.let_go(); rig.settle();
    ASSERT_TRUE(shows(rig, "Flick to stop"));
    rig.push(0, 20); rig.run(60); rig.let_go(); rig.settle();  // and that does
    ASSERT_FALSE(shows(rig, "Flick to stop"));
    ASSERT_TRUE(stub::screen_contains("Calm"));
  }
  screens::Rig rig;
  screens::at_rest(rig, app::PresetId::kMorph, 1);
  screens::latch(rig);
  rig.push(2); rig.let_go(); rig.settle();
  ASSERT_TRUE(shows(rig, "Push again to stop"));
  ASSERT_TRUE(stub::screen_contains("Held"));
  rig.push(2); rig.let_go(); rig.settle();
  ASSERT_FALSE(shows(rig, "Push again to stop"));
}

static void test_the_layer_owns_the_tempo_only_with_its_own_clock() {
  screens::Rig own;
  own.key(13); own.run(300);
  ASSERT_TRUE(shows(own, "Tap"));
  screens::Rig follows;
  follows.key(13);
  for (int i = 0; i < 100; ++i) {
    follows.engine.midi_clock().feed_byte(0xF8, engine::ClockSource::kUsb);
    follows.run(29);
  }
  ASSERT_TRUE(shows(follows, "Ext"));
  ASSERT_FALSE(stub::screen_contains("Tap"));
}

static void test_a_chord_nobody_receives_says_what_is_missing() {
  screens::Rig rig(false);
  rig.chord(1); rig.run(100);
  ASSERT_TRUE(shows(rig, "Connect USB or Bluetooth"));
  stub::ble_linked = true;
  rig.chord(1, false); rig.run(100);
  rig.chord(1); rig.run(100);
  ASSERT_FALSE(shows(rig, "Connect USB or Bluetooth"));
}

static void test_a_two_word_scale_is_shortened_not_cut() {
  screens::Rig rig;
  rig.choose(app::contract::ParamId::Scale, "Natural Minor");
  rig.settle();
  ASSERT_TRUE(shows(rig, "Natural Minor") || stub::screen_contains("N.Minor"));
  screens::arm(rig, 1);  // the colour waiting takes room from it
  ASSERT_TRUE(shows(rig, "N.Minor"));
}

// The tiny font of the PLAY header only has capitals, where a minor seventh
// must not read as a major one.
static void test_a_waiting_colour_is_not_mistaken_for_another() {
  screens::Rig rig;
  screens::arm(rig, 6, "7THS");
  ASSERT_TRUE(std::string(rig.engine.modifier().quality_name()) == "min7");
  const char minor[] = {'+', drivers::fb::kGlyphMinor, '7', '\0'};
  ASSERT_TRUE(shows(rig, minor));
  ASSERT_FALSE(stub::screen_contains("+M7"));
}

static void test_the_degree_tells_half_diminished_from_diminished() {
  screens::Rig rig;
  rig.choose(app::contract::ParamId::Scale, "Sevenths");
  rig.settle();
  rig.chord(7); rig.run(100);
  ASSERT_TRUE(std::string(rig.model().active_chord_symbol) == "Bm7b5");
  const char half[] = {'v', 'i', 'i', drivers::fb::kGlyphHalfDim, '7', '\0'};
  ASSERT_TRUE(shows(rig, half));
  screens::arm(rig, 4, "7THS");  // dim7
  rig.chord(7); rig.run(100);
  ASSERT_TRUE(std::string(rig.model().active_chord_symbol) == "Bdim7");
  const char full[] = {'v', 'i', 'i', drivers::fb::kGlyphDegree, '7', '\0'};
  ASSERT_TRUE(shows(rig, full));
}

// Until the restart the port keeps its old role, and so does its link.
static void test_a_role_that_waits_for_a_restart_has_no_link() {
  screens::Rig rig;
  rig.system();
  rig.menu_to(app::contract::ParamId::UsbRole);
  ASSERT_TRUE(shows(rig, "Device, linked"));
  rig.click(); rig.turn(1); rig.click();
  ASSERT_TRUE(shows(rig, "Host"));
  ASSERT_TRUE(stub::screen_contains("Restart needed"));
  ASSERT_FALSE(stub::screen_contains("linked"));
}

// -- The keypad map of the idle PLAY screen ----------------------------------------

static bool lit(const screens::Rig& rig, int x, int y) {
  return (rig.oled.framebuffer()[(y >> 3) * 128 + x] >> (y & 7)) & 1;
}

// A chord symbol as the map spells it, in either of the fonts it uses.
static bool shows_chord(const char* symbol) {
  std::string root(1, symbol[0]);
  const char* rest = symbol + 1;
  if (*rest == '#') { root += drivers::fb::kGlyphSharp; ++rest; }
  for (const auto font : {drivers::fb::Font::kBody, drivers::fb::Font::kTiny}) {
    char quality[16];
    ui::quality_text(rest, font, quality, sizeof(quality));
    if (quality[0] == 'o') quality[0] = drivers::fb::kGlyphDegree;
    if (stub::screen_contains((root + quality).c_str())) return true;
  }
  return false;
}

static void test_the_idle_screen_says_what_every_key_does() {
  screens::Rig rig;
  rig.draw();
  for (const char* chord : {"C", "Dm", "Em", "F", "G", "Am", "Bo"}) ASSERT_TRUE(shows_chord(chord));
  for (const char* words : {"Inv-", "Inv+", "Key+", "Key-", "Oct+", "Oct-", "Panic", "Stick", "Hold Presets", "Menu"})
    ASSERT_TRUE(stub::screen_contains(words));
  // And they do: tapped or held in the way it says.
  const auto key = rig.state.config().key;
  rig.tap(3); ASSERT_EQ(rig.state.config().key, key + 1);
  rig.tap(7); ASSERT_EQ(rig.state.config().key, key);
  rig.tap(11); ASSERT_EQ(rig.engine.modifier().octave_shift(), 1);
  rig.tap(15); ASSERT_EQ(rig.engine.modifier().octave_shift(), 0);
  rig.tap(13); ASSERT_TRUE(rig.ui.joystick_mode);
  rig.tap(13); ASSERT_FALSE(rig.ui.joystick_mode);
  rig.key(13); rig.run(700); ASSERT_TRUE(rig.model().preset_layer); rig.key(13, false);
  rig.tap(14); ASSERT_EQ(rig.ui.navigation_mode, app::contract::NavigationMode::Select);
}

// Whatever the key and the scale: every chord is whole and keeps to its cell.
static void test_the_map_has_room_for_every_chord() {
  const int scales = app::parameters::find(app::contract::ParamId::Scale)->max;
  int checked = 0;
  for (int scale = 0; scale <= scales; ++scale) {
    for (int key = 0; key < 12; ++key) {
      screens::Rig rig;
      for (int i = 0; i < scale; ++i) rig.set(app::contract::ParamId::Scale, 1);
      rig.set(app::contract::ParamId::Key, key);
      rig.settle();
      rig.draw();
      const auto m = rig.model();
      for (const auto& symbol : m.pad_symbols) {
        const bool whole = shows_chord(symbol);
        if (!whole) std::fprintf(stderr, "  %s %s: %s is cut\n", m.config.key_name, m.config.scale_name, symbol);
        ASSERT_TRUE(whole);
        ++checked;
      }
      for (const int gutter : {34, 68, 100})
        for (int y = 11; y < 40; ++y) {
          if (lit(rig, gutter, y))
            std::fprintf(stderr, "  %s %s: ink at %d,%d\n", m.config.key_name, m.config.scale_name, gutter, y);
          ASSERT_FALSE(lit(rig, gutter, y));
        }
    }
  }
  ASSERT_EQ(checked, (scales + 1) * 12 * 7);
}

// With the keys as the stick the map turns into the compass they then are.
static void test_keys_that_are_the_stick_are_shown_as_one() {
  static constexpr uint8_t kDigits[9] = {0, 1, 2, 4, 5, 6, 8, 9, 10};
  screens::Rig rig;
  screens::keys(rig);
  Listener ear(rig);
  rig.draw();
  for (const char* gone : {"Inv-", "Inv+", "Dm", "Em"}) ASSERT_FALSE(stub::screen_contains(gone));
  ASSERT_TRUE(stub::screen_contains("Key+"));
  for (int i = 0; i < 9; ++i) {
    rig.key(kDigits[i]); rig.run(20);
    ASSERT_EQ(rig.js.keypad_dir, ui::kKeyCompass[i]);
    rig.key(kDigits[i], false); rig.run(20);
  }
  // Bend and Macro read a position: there the keys do nothing, and it says so.
  for (const auto preset : {app::PresetId::kBend, app::PresetId::kMacro}) {
    screens::Rig still;
    screens::at_rest(still, preset);
    screens::keys(still);
    ASSERT_TRUE(shows(still, "Only the stick moves it"));
    still.tap(13);
    ASSERT_TRUE(shows(still, "1-9 do nothing"));
    Listener silence(still);
    for (const uint8_t digit : kDigits) { still.tap(digit); still.run(50); }
    ASSERT_TRUE(silence.played.empty());
    ASSERT_EQ(silence.bends, 0);
  }
}

static void test_the_dials_show_the_keys_that_push_them() {
  for (const auto preset : {app::PresetId::kSolo, app::PresetId::kBass, app::PresetId::kMorph, app::PresetId::kPulse,
                            app::PresetId::kColors, app::PresetId::kVoicings, app::PresetId::kDrone}) {
    screens::Rig rig;
    screens::at_rest(rig, preset);
    rig.draw();
    const int cx = preset == app::PresetId::kVoicings ? 64 : 88;
    ASSERT_TRUE(lit(rig, cx + 9, 32));   // the ring round the stick
    screens::keys(rig);
    rig.draw();
    ASSERT_FALSE(lit(rig, cx + 9, 32));
    ASSERT_TRUE(stub::screen_contains("4")); ASSERT_TRUE(stub::screen_contains("5")); ASSERT_TRUE(stub::screen_contains("6"));
  }
}

// Lead and Harp have no dial; their footer names the keys, and keeps its word.
static void test_the_keys_play_the_way_the_footer_says() {
  constexpr uint8_t kTwo = 1, kEight = 9;
  screens::Rig lead;
  screens::at_rest(lead, app::PresetId::kLead);
  screens::keys(lead);
  ASSERT_TRUE(shows(lead, "2 steps up, 8 down"));
  Listener steps(lead);
  for (const uint8_t key : {kTwo, kTwo, kEight}) { lead.tap(key); lead.run(300); }
  ASSERT_EQ(static_cast<int>(steps.played.size()), 3);
  ASSERT_TRUE(steps.played[1] > steps.played[0]);
  ASSERT_TRUE(steps.played[2] < steps.played[1]);

  screens::Rig harp;
  screens::at_rest(harp, app::PresetId::kHarp);
  screens::keys(harp);
  ASSERT_TRUE(shows(harp, "2 strums up, 8 down"));
  Listener strings(harp);
  for (const uint8_t key : {kTwo, kEight}) {
    strings.played.clear();
    harp.key(key); harp.run(500); harp.key(key, false); harp.run(300);
    ASSERT_TRUE(strings.played.size() >= 4);
    // Up or down to the last string, and not back again.
    if (key == kTwo) ASSERT_TRUE(std::is_sorted(strings.played.begin(), strings.played.end()));
    else ASSERT_TRUE(std::is_sorted(strings.played.rbegin(), strings.played.rend()));
  }
}

// What a latch keeps playing is named for as long as it plays.
static void test_the_chord_side_names_what_is_latched() {
  for (const auto preset : {app::PresetId::kPulse, app::PresetId::kSolo, app::PresetId::kDrone, app::PresetId::kMorph}) {
    const char* name = app::kPresets[static_cast<size_t>(preset)].name;
    screens::Rig rig;
    screens::at_rest(rig, preset, 1);
    screens::latch(rig);
    rig.push(2); rig.run(300); rig.let_go();
    rig.tap(13);
    rig.settle();
    ASSERT_FALSE(rig.model().toast.active);
    ASSERT_TRUE(shows(rig, name));
    rig.key(12); rig.run(700); rig.key(12, false);
    rig.settle();
    ASSERT_FALSE(shows(rig, name));
  }
}

static void test_a_host_port_with_nobody_on_it_is_unheard() {
  screens::Rig rig;
  rig.choose(app::contract::ParamId::UsbRole, "Host");
  rig.state.usb_role_state().apply_at_boot();
  rig.settle();
  rig.chord(1); rig.run(100);
  rig.ui.usb_host.connected = true;
  ASSERT_FALSE(shows(rig, "Connect USB or Bluetooth"));
  rig.chord(1, false); rig.ui.usb_host.connected = false; stub::usb_linked = false; rig.run(100);
  rig.chord(1); rig.run(100);
  ASSERT_TRUE(shows(rig, "Connect USB or Bluetooth"));
}

static void test_a_clock_that_never_came_has_no_tempo() {
  screens::Rig rig;
  ASSERT_TRUE(shows(rig, "120"));
  rig.choose(app::contract::ParamId::ClockSource, "External");
  rig.settle();
  ASSERT_FALSE(shows(rig, "120"));
  ASSERT_TRUE(stub::screen_contains("--"));
}

// -- The panel's bus -----------------------------------------------------------------

// Whatever moves has to fit the 18 pictures a second the main loop draws.
static void test_moving_screens_keep_up_with_the_bus() {
  for (const auto& screen : screens::all()) {
    if (!screen.play) continue;
    screens::Rig rig;
    screens::render(screen, rig);
    if (rig.ui.navigation_mode != app::contract::NavigationMode::Play) continue;
    screens::Panel panel;
    panel.show(rig.oled.framebuffer());
    double busy = 0;
    constexpr int kFrames = 60;
    for (int frame = 0; frame < kFrames; ++frame) {
      const uint32_t due = rig.input.t + screens::Rig::kFrameMs;
      if (screen.move) screen.move(rig, frame);
      if (static_cast<int32_t>(due - rig.input.t) > 0) rig.run(due - rig.input.t);
      rig.draw();
      busy += panel.show(rig.oled.framebuffer());
    }
    if (busy / kFrames >= screens::Rig::kFrameMs / 2.0)
      std::fprintf(stderr, "  %s keeps the bus busy for %.0f ms a frame\n", screen.name, busy / kFrames);
    ASSERT_TRUE(busy / kFrames < screens::Rig::kFrameMs / 2.0);
  }
}

int main() {
  TEST_SUITE("UI model snapshot and screens");
  RUN_TEST(test_home_snapshot_contains_musical_and_transport_state);
  RUN_TEST(test_select_snapshot_has_real_values_and_actions);
  RUN_TEST(test_edit_feedback_tracks_selected_param);
  RUN_TEST(test_screens_match_their_goldens);
  RUN_TEST(test_joystick_screens_state_their_hint_at_rest);
  RUN_TEST(test_preset_layer_shows_every_preset_the_tap_key_and_the_tempo);
  RUN_TEST(test_the_model_opens_the_preset_layer);
  RUN_TEST(test_a_toast_pops_up_over_the_open_screen_and_goes);
  RUN_TEST(test_a_stick_that_must_recentre_says_so);
  RUN_TEST(test_menu_rows_have_room_for_label_and_value);
  RUN_TEST(test_the_solo_line_ends_on_the_note_that_sounds);
  RUN_TEST(test_a_finished_solo_gives_the_steering_back);
  RUN_TEST(test_the_pulse_lane_agrees_with_the_chord_that_rings);
  RUN_TEST(test_the_harp_points_at_the_string_it_plucked);
  RUN_TEST(test_the_bend_reading_is_steady_under_vibrato);
  RUN_TEST(test_the_drone_dial_names_what_sounds);
  RUN_TEST(test_a_latched_effect_says_how_to_stop_it);
  RUN_TEST(test_the_layer_owns_the_tempo_only_with_its_own_clock);
  RUN_TEST(test_a_chord_nobody_receives_says_what_is_missing);
  RUN_TEST(test_a_two_word_scale_is_shortened_not_cut);
  RUN_TEST(test_a_followed_tempo_does_not_flicker);
  RUN_TEST(test_a_waiting_colour_is_not_mistaken_for_another);
  RUN_TEST(test_the_degree_tells_half_diminished_from_diminished);
  RUN_TEST(test_a_role_that_waits_for_a_restart_has_no_link);
  RUN_TEST(test_the_idle_screen_says_what_every_key_does);
  RUN_TEST(test_the_map_has_room_for_every_chord);
  RUN_TEST(test_keys_that_are_the_stick_are_shown_as_one);
  RUN_TEST(test_the_dials_show_the_keys_that_push_them);
  RUN_TEST(test_the_keys_play_the_way_the_footer_says);
  RUN_TEST(test_the_chord_side_names_what_is_latched);
  RUN_TEST(test_a_host_port_with_nobody_on_it_is_unheard);
  RUN_TEST(test_a_clock_that_never_came_has_no_tempo);
  RUN_TEST(test_moving_screens_keep_up_with_the_bus);
  test_print_result();
  return g_fail ? 1 : 0;
}
