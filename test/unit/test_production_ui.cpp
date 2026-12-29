#include "../framework.h"

#include "app/config_codec.h"
#include "app/input_joystick.h"
#include "app/parameters.h"
#include "app/production_ui.h"
#include "app/progression_modes.h"
#include "app/settings_bridge.h"
#include "app/state.h"
#include "app/joystick_state.h"
#include "drivers/joystick_analog.h"
#include "engine/engine.h"
#include "midi/router.h"
#include "midi/ble_midi.h"
#include "midi/usb_device_midi.h"
#include "ui/production_render.h"
#include "golden.h"
#include "joy_stub.h"

#include <cstdio>
#include <string>
#include <vector>

struct UiContext {
  app::AppState state; engine::Engine engine; midi::Router router;
  midi::BleMidi ble{router}; midi::UsbDeviceMidi usb{router}; app::JoystickState js;
  app::UiNavState nav; std::vector<engine::ProgressionStep> steps;
  app::InputContext input{state, engine, router, ble, usb, js, nav, steps, 0};
  app::prod::UiState ui; drivers::JoystickAnalog joystick; drivers::OledSsd13xx oled;

  UiContext() {
    state.sanitize(); engine.begin(); engine.set_router(&router);
    app::apply_settings(state, engine, ble, usb); app::prod::begin(ui, input);
    app::apply_progression_mode(engine, app::ProgressionMode::kMajor, state.settings());
    stub::oled_reset();
  }

  void edit(app::contract::ParamId id, int8_t delta = 1) {
    ui.navigation_mode = app::contract::NavigationMode::Edit;
    ui.selected_parameter = id;
    app::prod::encoder_turn(input, ui, delta);
  }

  // Recalls a preset through the Recipe row, as rotating the encoder does.
  void preset(app::PresetId id) {
    for (int i = 0; i < static_cast<int>(app::PresetId::kCount) && state.config().active_preset != id; ++i)
      edit(app::contract::ParamId::JoystickRecipe, 1);
    ui.navigation_mode = app::contract::NavigationMode::Play;
    ui.joystick_mode = true;
  }

  void render() {
    stub::oled_reset();
    ASSERT_TRUE(ui::render_production_screen(oled, {input, ui}));
    ASSERT_TRUE(stub::oled_flushed);
  }
};

static bool line_contains(const char* needle) {
  return stub::screen_contains(needle);
}

static bool has_selected_value(const app::contract::UiModel& model,
                               app::contract::ParamId id, const char* value) {
  for (uint8_t i = 0; i < model.row_count; ++i)
    if (model.rows[i].parameter == id && model.rows[i].selected &&
        std::string(model.rows[i].value) == value) return true;
  return false;
}

static void navigation_filters_and_renderer_follow_selection() {
  UiContext c;
  c.input.nav.active_degree = 1;
  app::prod::button_menu(c.input, c.ui);  // Play -> Select (`#`; encoder push now steps the PLAY cursor instead).
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::Chord);

  app::prod::encoder_turn(c.input, c.ui, 12);  // BPM in the chord list (Voicing now precedes it).
  ASSERT_EQ(c.ui.selected_parameter, app::contract::ParamId::Bpm);
  auto model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(has_selected_value(model, app::contract::ParamId::Bpm, "120 BPM"));
  c.render();
  ASSERT_TRUE(line_contains("BPM"));

  app::prod::button_system(c.input, c.ui);  // Jumps straight to Select + System.
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::System);
  model = app::prod::model_snapshot(c.input, c.ui);
  bool panic = false;
  for (uint8_t i = 0; i < model.row_count; ++i)
    panic |= model.rows[i].action == app::contract::ConfirmationAction::Panic;
  ASSERT_TRUE(panic);

  // Actions are actual selectable rows and require a second confirmation click.
  app::prod::encoder_turn(c.input, c.ui, 100);
  app::prod::encoder_turn(c.input, c.ui, -4);  // Reset row (last is Calibrate, then Info, DFU, Reboot, Reset).
  ASSERT_EQ(c.ui.selected_action, app::contract::ConfirmationAction::Reset);
  app::prod::encoder_click(c.input, c.ui);  // arm the confirmation
  c.render();
  ASSERT_TRUE(line_contains("CONFIRM"));
  ASSERT_TRUE(line_contains("Restore defaults?"));
  app::prod::encoder_turn(c.input, c.ui, 1);  // turn right: select YES
  app::prod::encoder_click(c.input, c.ui);  // execute reset
  ASSERT_EQ(c.state.config().joystick.recipe_id, app::contract::RecipeId::Expression);
  // Reset restores the factory defaults, not a bare Config{}.
  ASSERT_EQ(c.state.config().velocity, 90);
  ASSERT_EQ(c.state.config().usb_role, app::contract::UsbRole::Device);
  app::prod::encoder_turn(c.input, c.ui, 2);  // past Reboot to the DFU row.
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_EQ(c.ui.selected_action, app::contract::ConfirmationAction::Dfu);
  bool dfu_row_selected = false;
  for (uint8_t i = 0; i < model.row_count; ++i)
    if (model.rows[i].selected) dfu_row_selected = model.rows[i].action == app::contract::ConfirmationAction::Dfu;
  ASSERT_TRUE(dfu_row_selected);
  app::prod::encoder_click(c.input, c.ui);  // arm the confirmation
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_EQ(model.confirmation.action, app::contract::ConfirmationAction::Dfu);
  c.render();
  ASSERT_TRUE(line_contains("CONFIRM"));
  app::prod::encoder_turn(c.input, c.ui, 1);  // turn right: select YES
  app::prod::encoder_click(c.input, c.ui);  // execute DFU request
  ASSERT_TRUE(c.ui.dfu_reboot_pending);
}

static void paramid_edits_reach_config_settings_and_engine() {
  UiContext c;
  c.edit(app::contract::ParamId::Bpm, 1);
  c.edit(app::contract::ParamId::Key, 1);
  c.edit(app::contract::ParamId::Scale, 1);
  c.edit(app::contract::ParamId::ChordChannel, 2);
  c.edit(app::contract::ParamId::LeadChannel, 3);
  ASSERT_EQ(c.state.config().bpm, 121.0f);
  ASSERT_EQ(c.state.config().key, 1u);
  ASSERT_EQ(c.state.config().scale, 1u);
  ASSERT_EQ(c.state.config().chord_channel, 2u);
  ASSERT_EQ(c.state.config().lead_channel, 3u);
  ASSERT_STREQ(c.state.config().key_name, "C#");
  ASSERT_STREQ(c.state.config().scale_name, "Natural Minor");
  ASSERT_STREQ(c.state.settings().key, "C#");
  ASSERT_STREQ(c.state.settings().scale, "Natural Minor");
  ASSERT_STREQ(c.engine.progression().steps()[0].chord_quality.c_str(), "min");
  ASSERT_EQ(c.engine.channel(), 2u);
  ASSERT_EQ(c.engine.lead_channel(), 3u);
}

// Regression: apply_progression_mode() was once only called at boot with the
// hardcoded kMajor default, so 21 of the 22 ProgressionMode presets were
// unreachable from the UI. Scale walks all 22, and each one both retunes the engine's 7
// degree qualities and updates the display name.
static void scale_param_reaches_every_genre_mode() {
  UiContext c;
  for (int i = 0; i < 21; ++i) c.edit(app::contract::ParamId::Scale, 1);
  ASSERT_EQ(c.state.config().scale, 21u);
  ASSERT_STREQ(c.state.config().scale_name, "Flamenco");
  // Genre presets run on the major scale for chord-tone resolution
  // (progression_modes.cpp) — only the display name changes, not the
  // engine-facing scale string.
  ASSERT_STREQ(c.state.settings().scale, "Major");
  const auto& steps = c.engine.progression().steps();
  ASSERT_EQ(static_cast<int>(steps.size()), 7);
  ASSERT_EQ(steps[0].scale_degree, 1);
  ASSERT_STREQ(steps[0].chord_quality.c_str(), "min");
  // Scale does not wrap; one more step forward stays clamped at the last mode.
  c.edit(app::contract::ParamId::Scale, 1);
  ASSERT_EQ(c.state.config().scale, 21u);
}

static void recipe_overrides_keypad_and_home_are_real() {
  // "Recipe" walks the factory presets. JoystickXTarget/YTarget/
  // Curve are vestigial wire-compat fields no preset touches any more, so
  // each just starts from its own default and takes the delta directly.
  UiContext c;
  c.preset(app::PresetId::kBass);
  c.ui.joystick_mode = false;
  c.edit(app::contract::ParamId::JoystickXTarget, 10);
  c.edit(app::contract::ParamId::JoystickYTarget, 5);
  c.edit(app::contract::ParamId::JoystickCurve, 1);
  c.edit(app::contract::ParamId::KeypadAsJoy, 1);
  auto model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_EQ(model.config.active_preset, app::PresetId::kBass);
  ASSERT_EQ(model.config.joystick.x_target, 11u);
  ASSERT_EQ(model.config.joystick.y_target, 16u);
  ASSERT_EQ(model.config.joystick.curve, 1u);
  ASSERT_TRUE(model.config.joystick.keypad_as_joy);
  ASSERT_TRUE(std::string(model.joystick_legend).find("Bass") != std::string::npos);

  c.ui.navigation_mode = app::contract::NavigationMode::Play;
  c.render();
  ASSERT_TRUE(line_contains("Major"));
}

// Golden framebuffer snapshot for the play screen: key, scale and beat in the
// header, the chord with its degree and notes, the keyboard, and the
// focused-setting footer. Degree I held and sounding.
static void play_screen_matches_golden() {
  UiContext c;
  auto cfg = c.state.config();
  cfg.play_trigger = 1;  // Hold.
  cfg.roll_ms = 18;
  // Explicit, not assumed: a fresh Config comes from Settings' defaults
  // (velocity 90), not Config{}'s own member default.
  cfg.velocity = 100;
  ASSERT_TRUE(app::commit_config(c.input, cfg));
  app::prod::process_keypad_events(c.input, c.ui, {{0, true}});  // Degree I, held.
  auto model = app::prod::model_snapshot(c.input, c.ui);
  // Pad names at the model level: direct and unambiguous, unlike searching
  // rendered pixels for a non-sounding pad's text, whose digit is knocked
  // out separately from its name.
  ASSERT_STREQ(model.pad_symbols[0], "C");
  ASSERT_STREQ(model.pad_symbols[1], "Dm");
  ASSERT_STREQ(model.pad_symbols[2], "Em");
  ASSERT_STREQ(model.pad_symbols[3], "F");
  ASSERT_STREQ(model.pad_symbols[4], "G");
  ASSERT_STREQ(model.pad_symbols[5], "Am");
  ASSERT_STREQ(model.pad_symbols[6], "Bo");
  ASSERT_STREQ(model.inversion_name, "AUTO");
  ASSERT_STREQ(model.inversion_code, "AR");  // voice-led; the first chord is root position

  c.render();
  // Content checks independent of exact pixel position, so a golden update
  // still has something catching a wrong VALUE (not just a moved pixel).
  ASSERT_TRUE(line_contains("Major"));       // header: the scale
  ASSERT_TRUE(line_contains("120"));         // and the tempo
  ASSERT_TRUE(line_contains("C E G"));       // the chord's notes
  ASSERT_TRUE(line_contains("Velocity"));    // footer: the PLAY cursor's default slot
  ASSERT_TRUE(line_contains("100"));
  ASSERT_FALSE(line_contains("READY"));
  ASSERT_FALSE(line_contains("Dm"));         // the chord map has given way to the chord
  ASSERT_FALSE(line_contains("Oct"));        // register at rest: nothing to say

  std::string message;
  const bool ok = golden::check("play_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);
}

// The footer follows the PLAY cursor: it names the focused setting and shows
// its live value, so every Config-backed value is reachable without a menu.
static void play_screen_footer_follows_the_cursor() {
  UiContext c;
  auto cfg = c.state.config();
  cfg.roll_ms = 18;
  cfg.play_trigger = 0;  // Shot: with Hold, Duration has no effect and is passed over
  ASSERT_TRUE(app::commit_config(c.input, cfg));
  c.render();
  // No chord yet: the screen is a map of what each key plays.
  for (const char* chord : {"C", "Dm", "Em", "F", "G", "Am"}) ASSERT_TRUE(line_contains(chord));
  ASSERT_TRUE(line_contains("Inv-"));
  ASSERT_TRUE(line_contains("Inv+"));
  ASSERT_FALSE(line_contains("READY"));
  ASSERT_TRUE(line_contains("Velocity"));
  ASSERT_TRUE(line_contains("90"));

  app::prod::button_bak(c.input, c.ui);  // Velocity -> Roll
  c.render();
  ASSERT_TRUE(line_contains("Roll"));
  ASSERT_TRUE(line_contains("18ms"));
  ASSERT_FALSE(line_contains("Velocity"));

  app::prod::encoder_click(c.input, c.ui);  // -> Velocity
  app::prod::encoder_click(c.input, c.ui);  // -> Trigger
  app::prod::encoder_click(c.input, c.ui);  // -> Duration
  app::prod::encoder_turn(c.input, c.ui, 1);
  c.render();
  ASSERT_TRUE(line_contains("Duration"));
  ASSERT_TRUE(line_contains("250ms"));
}

// An armed colour is announced in the play screen's header, and the next chord
// key plays with it.
static void play_screen_shows_an_armed_colour() {
  UiContext c;
  c.preset(app::PresetId::kColors);
  app::dispatch_keypad_joy_direction(c.input, 1);  // NE -> add9
  app::dispatch_keypad_joy_direction(c.input, -1);
  ASSERT_STREQ(c.engine.modifier().quality_name(), "add9");
  c.ui.joystick_mode = false;
  c.render();
  ASSERT_TRUE(line_contains("+add9"));
  app::prod::process_keypad_events(c.input, c.ui, {{1, true}});  // Degree II.
  auto model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.active_chord_symbol, "Dadd9");
  ASSERT_STREQ(model.pad_symbols[1], "Dm");  // the pads keep showing the scale's own chords
  c.render();
  ASSERT_TRUE(line_contains("+add9"));
  ASSERT_TRUE(line_contains("D F# A E"));

  // Disarming removes the tag.
  app::dispatch_keypad_joy_direction(c.input, 1);
  app::dispatch_keypad_joy_direction(c.input, -1);
  c.render();
  ASSERT_FALSE(line_contains("+add9"));
}

// The longest scale name shares the header with the tempo, the beat and the
// transports; with a chord held nothing on the screen may push it out.
static void play_screen_header_survives_the_longest_scale_name() {
  UiContext c;
  for (int i = 0; i < 2; ++i) c.edit(app::contract::ParamId::Scale, 1);  // -> Harmonic Minor
  ASSERT_STREQ(c.state.config().scale_name, "Harmonic Minor");
  c.edit(app::contract::ParamId::Key, 1);                      // -> C#, the widest key
  c.ui.navigation_mode = app::contract::NavigationMode::Play;  // edit() above left it in Edit.
  app::prod::process_keypad_events(c.input, c.ui, {{0, true}});  // Degree I, held.
  c.render();
  ASSERT_TRUE(line_contains("Harmonic Minor"));
  ASSERT_TRUE(line_contains("120"));
}

// Golden framebuffer snapshots for the
// two screens draw_model() renders generically for every ParamId rather than
// per-family: the Select-mode row list and the Edit-mode single-value editor
// (the large number over a bar with both ends of its range).
static void select_list_screen_matches_golden() {
  UiContext c;
  c.input.nav.active_degree = 1;
  app::prod::button_menu(c.input, c.ui);  // Play -> Select, Chord filter, default row = Key.
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Select);
  ASSERT_EQ(c.ui.parameter_filter, app::contract::ParameterFilter::Chord);
  c.render();
  ASSERT_TRUE(line_contains("Chords"));
  ASSERT_TRUE(line_contains("Tonality"));  // the selected row's section
  ASSERT_TRUE(line_contains("Key"));
  ASSERT_TRUE(line_contains("Velocity"));

  std::string message;
  const bool ok = golden::check("select_list_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);
}

static void edit_value_screen_matches_golden() {
  UiContext c;
  c.edit(app::contract::ParamId::Velocity, 5);  // Select -> Edit leaves navigation_mode = Edit.
  ASSERT_EQ(c.ui.navigation_mode, app::contract::NavigationMode::Edit);
  c.render();
  ASSERT_TRUE(line_contains("Velocity"));
  ASSERT_TRUE(line_contains("95"));
  ASSERT_TRUE(line_contains("127"));  // the top of the range

  std::string message;
  const bool ok = golden::check("edit_value_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);
}

// Golden framebuffer snapshots for the
// two NOTES joystick bodies — kBass (gesture=clock, the compass) and kLead
// (gesture=walk, the scale strip).
static void notes_clock_screen_matches_golden() {
  UiContext c;
  c.preset(app::PresetId::kBass);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kBass);
  ASSERT_TRUE(c.state.config().joy_families.notes.gesture == app::NoteGesture::kClock);
  c.ui.joystick_mode = true;
  c.ui.navigation_mode = app::contract::NavigationMode::Play;  // edit() above left it in Edit.
  c.render();
  ASSERT_TRUE(line_contains("Bass"));   // the preset, held by the encoder
  ASSERT_TRUE(line_contains("Scale"));  // the push-reachable parameter: Source
  ASSERT_TRUE(line_contains("C2"));     // N: the root, two octaves down (octave 4 = MIDI 60)
  ASSERT_TRUE(line_contains("E2"));     // E
  ASSERT_TRUE(line_contains("Major"));
  ASSERT_TRUE(line_contains("8 ways, 8 bass notes"));  // what the stick does

  std::string message;
  const bool ok = golden::check("notes_clock_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);

  // Pushed, the screen names the note and how hard it plays; with Vel mode =
  // Distance the stick decides that, so there is no fixed velocity to show.
  c.js.physical_dir = 0;
  c.render();
  ASSERT_TRUE(line_contains("Vel 100"));
  c.edit(app::contract::ParamId::NotesVelMode, 1);
  c.ui.navigation_mode = app::contract::NavigationMode::Play;
  c.render();
  ASSERT_FALSE(line_contains("Vel 100"));
}

static void notes_walk_screen_matches_golden() {
  UiContext c;
  c.preset(app::PresetId::kLead);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kLead);
  ASSERT_TRUE(c.state.config().joy_families.notes.source == app::NoteSource::kScale);
  ASSERT_TRUE(c.state.config().joy_families.notes.gesture == app::NoteGesture::kWalk);
  ASSERT_TRUE(c.state.config().joy_families.notes.velocity_mode == app::NoteVelocityMode::kByDistance);
  ASSERT_TRUE(c.state.config().joy_families.notes.channel == app::NoteChannel::kLead);
  c.ui.joystick_mode = true;
  c.render();
  ASSERT_TRUE(line_contains("Lead"));   // the preset, held by the encoder
  ASSERT_TRUE(line_contains("Scale"));
  ASSERT_TRUE(line_contains("C5"));     // the walk starts above the keypad's chords
  for (const char* step : {"D", "E", "F", "G", "A", "B"}) ASSERT_TRUE(line_contains(step));
  ASSERT_TRUE(line_contains("Vel 100"));
  ASSERT_TRUE(line_contains("Up/down plays a scale"));

  std::string message;
  const bool ok = golden::check("notes_walk_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);
}

// Golden framebuffer snapshot for CONT (kMacro: the 2D pad with one readout
// per axis).
static void cont_screen_matches_golden() {
  UiContext c;
  c.preset(app::PresetId::kMacro);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kMacro);
  c.ui.joystick_mode = true;
  c.ui.navigation_mode = app::contract::NavigationMode::Play;
  c.render();
  ASSERT_TRUE(line_contains("Macro"));  // the preset, held by the encoder
  ASSERT_TRUE(line_contains("CC1 Mod wheel"));
  ASSERT_TRUE(line_contains("CC11 Expression"));

  std::string message;
  const bool ok = golden::check("cont_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);

  // Each axis is named after what it sends.
  c.edit(app::contract::ParamId::ContXTarget, 1);  // CC -> Aftertouch
  c.edit(app::contract::ParamId::ContYCc, 74 - 11);
  c.ui.navigation_mode = app::contract::NavigationMode::Play;
  c.render();
  ASSERT_TRUE(line_contains("Aftertouch"));
  ASSERT_TRUE(line_contains("CC74 Cutoff"));
  ASSERT_FALSE(line_contains("Mod wheel"));
}

// Golden framebuffer snapshot for CHORD/Colors: the 8-way compass of
// qualities. A direction arms its quality for the next chord key; the armed
// cell is outlined and the left column names what the next chord will get.
static void chord_colors_screen_matches_golden() {
  UiContext c;
  c.preset(app::PresetId::kColors);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kColors);
  c.render();
  ASSERT_TRUE(line_contains("Colors"));   // the preset, held by the encoder
  ASSERT_TRUE(line_contains("Classic"));  // the push-reachable parameter: Palette
  ASSERT_FALSE(line_contains("Next chord"));  // nothing armed

  app::prod::process_keypad_events(c.input, c.ui, {{0, true}});  // Degree I, held.
  app::dispatch_keypad_joy_direction(c.input, 1);   // NE -> add9, armed...
  app::dispatch_keypad_joy_direction(c.input, -1);  // ...and it stays armed at centre.
  ASSERT_STREQ(c.engine.modifier().quality_name(), "add9");
  c.render();
  ASSERT_TRUE(line_contains("Next chord"));
  ASSERT_TRUE(line_contains("add9"));
  ASSERT_TRUE(line_contains("maj7"));
  ASSERT_TRUE(line_contains("sus4"));

  std::string message;
  const bool ok = golden::check("chord_colors_screen", golden::dump_screen(c.oled), message);
  if (!ok) std::fprintf(stderr, "  %s\n", message.c_str());
  ASSERT_TRUE(ok);
}

// CHORD/Voicings shares the compass, with voicing names in the cells and the
// one in force outlined.
static void chord_voicings_screen_names_the_voicing() {
  UiContext c;
  c.preset(app::PresetId::kVoicings);
  c.render();
  ASSERT_TRUE(line_contains("Voicings"));
  for (const char* name : {"Default", "Close", "Drop2", "Drop3", "Open", "Shell", "Rootless", "Guitar"})
    ASSERT_TRUE(line_contains(name));
  ASSERT_FALSE(line_contains("Next chord"));
  const std::string before = golden::dump_screen(c.oled);

  app::dispatch_keypad_joy_direction(c.input, 6);   // S -> Open
  app::dispatch_keypad_joy_direction(c.input, -1);
  ASSERT_EQ(c.state.config().voicing_spread, static_cast<uint8_t>(engine::VoicingSpread::kOpen));
  c.render();
  ASSERT_TRUE(before != golden::dump_screen(c.oled));  // the outline moved
  // The play screen's Voicing slot reads the same value.
  c.ui.joystick_mode = false;
  while (app::prod::model_snapshot(c.input, c.ui).navigation.parameter != app::contract::ParamId::Voicing)
    app::prod::encoder_click(c.input, c.ui);
  c.render();
  ASSERT_TRUE(line_contains("Voicing"));
  ASSERT_TRUE(line_contains("Open"));
}

// CHORD/Discover: the ranked compass, on the 7THS palette.
static void chord_discover_screen_shows_the_ranked_palette() {
  UiContext c;
  c.preset(app::PresetId::kDiscover);
  app::prod::process_keypad_events(c.input, c.ui, {{0, true}});
  c.render();
  ASSERT_TRUE(line_contains("Discover"));
  ASSERT_TRUE(line_contains("Sevenths"));
  ASSERT_TRUE(line_contains("Suggests a chord"));
}

// The wheel: ParamId::Key's own editor, in place of the generic value screen.
// Degree I made dominant (a foreign Bb in C major) leads to F, the neighbour
// on the circle of fifths, and Dm is the chord both keys share.
static void key_wheel_shows_modulation_hint_for_a_foreign_chord() {
  UiContext c;
  c.engine.progression().steps_mutable()[0].chord_quality = "dom7";  // I7: C E G Bb.
  c.input.nav.active_degree = 1;
  c.ui.navigation_mode = app::contract::NavigationMode::Edit;
  c.ui.selected_parameter = app::contract::ParamId::Key;
  c.render();
  ASSERT_TRUE(line_contains("KEY"));
  ASSERT_TRUE(line_contains("\x88 F"));   // arrow to the destination
  ASSERT_TRUE(line_contains("via"));
  ASSERT_TRUE(line_contains("Dm"));      // the pivot, named as its key plays it
  ASSERT_FALSE(line_contains("Hold a chord"));  // not the no-suggestion fallback
}

// With nothing sounding there is nothing foreign, so suggest_modulation()
// gets no input and the wheel says so rather than showing a stale hint.
static void key_wheel_falls_back_without_a_sounding_chord() {
  UiContext c;
  c.input.nav.active_degree = -1;
  c.ui.navigation_mode = app::contract::NavigationMode::Edit;
  c.ui.selected_parameter = app::contract::ParamId::Key;
  c.render();
  ASSERT_TRUE(line_contains("KEY"));
  ASSERT_TRUE(line_contains("Major"));
  ASSERT_TRUE(line_contains("Hold a chord"));
  ASSERT_FALSE(line_contains("via"));
}

// End-to-end: the joystick edit menu (# from a JOY-mode play screen) must
// list the active family's own parameters, not the old fixed 4-row
// Joystick block — this is the real UiState -> model_snapshot() path the
// OLED renders from, not just parameters::visible() in isolation.
static void joystick_edit_menu_lists_the_active_familys_rows() {
  UiContext c;
  c.preset(app::PresetId::kLead);
  app::prod::button_menu(c.input, c.ui);  // Play -> Select, filter = Joystick
  auto model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_EQ(model.config.active_preset, app::PresetId::kLead);  // NOTES family

  bool saw_notes_source = false, saw_joystick_x = false, saw_chord_palette = false;
  for (uint8_t i = 0; i < model.row_count; ++i) {
    if (model.rows[i].parameter == app::contract::ParamId::NotesSource) saw_notes_source = true;
    if (model.rows[i].parameter == app::contract::ParamId::JoystickXTarget) saw_joystick_x = true;
    if (model.rows[i].parameter == app::contract::ParamId::ChordPalette) saw_chord_palette = true;
  }
  ASSERT_TRUE(saw_notes_source);
  ASSERT_FALSE(saw_joystick_x);   // vestigial, hidden from every menu now
  ASSERT_FALSE(saw_chord_palette);  // wrong family — NOTES is active, not CHORD

  // Recipe stays first every time — the encoder always starts on it.
  ASSERT_TRUE(model.row_count > 0);
  ASSERT_EQ(model.rows[0].parameter, app::contract::ParamId::JoystickRecipe);

  // Switching Recipe to a CHORD preset must swap the whole block, not
  // accumulate NOTES rows alongside CHORD ones.
  c.preset(app::PresetId::kColors);
  ASSERT_EQ(c.state.config().active_preset, app::PresetId::kColors);
  c.ui.navigation_mode = app::contract::NavigationMode::Select;
  c.ui.parameter_filter = app::contract::ParameterFilter::Joystick;
  model = app::prod::model_snapshot(c.input, c.ui);
  saw_notes_source = false; saw_chord_palette = false;
  for (uint8_t i = 0; i < model.row_count; ++i) {
    if (model.rows[i].parameter == app::contract::ParamId::NotesSource) saw_notes_source = true;
    if (model.rows[i].parameter == app::contract::ParamId::ChordPalette) saw_chord_palette = true;
  }
  ASSERT_FALSE(saw_notes_source);
  ASSERT_TRUE(saw_chord_palette);
  // CHORD's menu block is Palette alone: Order/Retrigger are per-preset
  // constants, and the removed Explore/Moves/Apply/OnCenter rows are gone.
  for (uint8_t i = 0; i < model.row_count; ++i) {
    ASSERT_TRUE(model.rows[i].parameter != app::contract::ParamId::ChordOrder);
    ASSERT_TRUE(model.rows[i].parameter != app::contract::ParamId::ChordRetrigger);
  }
}

// A channel is shown as players count it, 1-16, with both ends of the range.
static void channel_edit_screen_shows_the_full_number() {
  UiContext c;
  c.edit(app::contract::ParamId::ChordChannel, 11);  // 0 -> 11 (displayed "12").
  c.render();
  ASSERT_TRUE(line_contains("Chord channel"));
  ASSERT_TRUE(line_contains("12"));
  ASSERT_TRUE(line_contains("16"));

  c.edit(app::contract::ParamId::LeadChannel, 9);  // 0 -> 9 (displayed "10").
  c.render();
  ASSERT_TRUE(line_contains("Joy channel"));
  ASSERT_TRUE(line_contains("10"));
}

static void quick_id_feedback_save_pending_and_input_release_are_observable() {
  UiContext c;
  app::prod::button_menu(c.input, c.ui);  // Play -> Select (`#`; encoder push now steps the PLAY cursor instead).
  app::prod::encoder_turn(c.input, c.ui, 12);
  app::prod::encoder_click(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, 1);  // BPM 120 -> 121.
  auto edit_model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_EQ(edit_model.navigation.mode, app::contract::NavigationMode::Edit);
  ASSERT_EQ(edit_model.feedback.parameter, app::contract::ParamId::Bpm);
  ASSERT_EQ(edit_model.feedback.value, 121);
  ASSERT_TRUE(edit_model.settings_dirty);
  c.render();
  ASSERT_TRUE(line_contains("121"));
  ASSERT_TRUE(line_contains("BPM"));

  app::prod::button_back(c.input, c.ui);
  app::prod::encoder_turn(c.input, c.ui, -10); // Explore Key without editing.
  app::prod::button_back(c.input, c.ui);
  const auto velocity_before = c.state.settings().velocity;
  app::prod::encoder_turn(c.input, c.ui, 1);
  // The PLAY cursor is independent of what SELECT/EDIT last touched: BPM and
  // Key stay put, velocity (play_cursor's default slot) is what moved.
  ASSERT_EQ(c.state.config().bpm, 121.0f);
  ASSERT_EQ(c.state.config().key, 0u);
  ASSERT_EQ(c.state.settings().velocity, velocity_before + 1);
  auto dirty_model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(dirty_model.settings_dirty);

  c.edit(app::contract::ParamId::UsbRole, 1);
  auto pending = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_TRUE(pending.restart_required);
  c.ui.navigation_mode = app::contract::NavigationMode::Play;

  // Config/ParamId is the authority; centered ADC must not release keypad joy.
  c.edit(app::contract::ParamId::KeypadAsJoy, 1);
  c.ui.navigation_mode = app::contract::NavigationMode::Play;
  app::prod::process_keypad_events(c.input, c.ui, {{0, true}});
  ASSERT_EQ(c.js.keypad_dir, 3);
  stub::joy_reset();
  app::process_joystick(c.input, c.joystick, drivers::JoystickAnalogConfig{});
  ASSERT_EQ(c.js.keypad_dir, 3);
  c.ui.navigation_mode = app::contract::NavigationMode::Select;
  app::prod::process_keypad_events(c.input, c.ui, {{0, false}});
  ASSERT_EQ(c.js.keypad_dir, -1);
}

static void play_screen_exposes_chord_key_octave_and_joystick_movement() {
  UiContext c;
  app::prod::process_keypad_events(c.input, c.ui, {{0, true}});  // Degree I.
  auto model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.active_chord_name, "C Major");
  ASSERT_STREQ(model.active_chord_degree, "I T0");  // tension appended
  ASSERT_STREQ(model.active_chord_notes, "C E G");
  ASSERT_STREQ(model.octave_name, "NORMAL");

  c.nav.dirty = false;
  c.nav.key_nav_mode = app::KeyNavMode::kFifths;
  app::prod::process_keypad_events(c.input, c.ui, {{3, true}});  // A: key up a fifth.
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.config.key_name, "G");
  ASSERT_STREQ(model.active_chord_name, "G Major");
  ASSERT_TRUE(c.nav.dirty);
  ASSERT_TRUE(model.settings_dirty);

  c.nav.dirty = false;
  app::prod::process_keypad_events(c.input, c.ui, {{11, true}}); // C: octave up.
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.octave_name, "UP 1");
  ASSERT_TRUE(c.nav.dirty);

  ASSERT_STREQ(model.inversion_name, "AUTO");                    // voice leading picks it
  app::prod::process_keypad_events(c.input, c.ui, {{10, true}}); // 9: AUTO -> manual root position.
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.inversion_name, "ROOT");
  ASSERT_STREQ(model.inversion_code, "R");
  app::prod::process_keypad_events(c.input, c.ui, {{10, true}}); // 9: first inversion.
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.inversion_name, "1ST");
  ASSERT_STREQ(model.active_chord_notes, "B D G");
  app::prod::process_keypad_events(c.input, c.ui, {{9, true}});  // 8: back to root.
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.inversion_name, "ROOT");

  stub::joy_dir = 1;
  stub::joy_x = 1500;
  stub::joy_y = -1500;
  app::process_joystick(c.input, c.joystick, drivers::JoystickAnalogConfig{});
  model = app::prod::model_snapshot(c.input, c.ui);
  ASSERT_STREQ(model.joystick_status, "UP-R");

  c.input.t += app::kToastMs;  // the keys' own confirmation has gone
  c.render();
  // Octave and inversion moved by hand take the place of the note names.
  ASSERT_TRUE(line_contains("Major"));
  ASSERT_TRUE(line_contains("Oct +1"));
  ASSERT_TRUE(line_contains("Root"));
}

int main() {
  TEST_SUITE("Production UI end to end and golden screens");
  RUN_TEST(navigation_filters_and_renderer_follow_selection);
  RUN_TEST(paramid_edits_reach_config_settings_and_engine);
  RUN_TEST(scale_param_reaches_every_genre_mode);
  RUN_TEST(recipe_overrides_keypad_and_home_are_real);
  RUN_TEST(channel_edit_screen_shows_the_full_number);
  RUN_TEST(quick_id_feedback_save_pending_and_input_release_are_observable);
  RUN_TEST(play_screen_exposes_chord_key_octave_and_joystick_movement);
  RUN_TEST(play_screen_matches_golden);
  RUN_TEST(play_screen_footer_follows_the_cursor);
  RUN_TEST(play_screen_shows_an_armed_colour);
  RUN_TEST(play_screen_header_survives_the_longest_scale_name);
  RUN_TEST(select_list_screen_matches_golden);
  RUN_TEST(edit_value_screen_matches_golden);
  RUN_TEST(notes_clock_screen_matches_golden);
  RUN_TEST(notes_walk_screen_matches_golden);
  RUN_TEST(cont_screen_matches_golden);
  RUN_TEST(chord_colors_screen_matches_golden);
  RUN_TEST(chord_voicings_screen_names_the_voicing);
  RUN_TEST(chord_discover_screen_shows_the_ranked_palette);
  RUN_TEST(key_wheel_shows_modulation_hint_for_a_foreign_chord);
  RUN_TEST(key_wheel_falls_back_without_a_sounding_chord);
  RUN_TEST(joystick_edit_menu_lists_the_active_familys_rows);
  test_print_result();
  return g_fail ? 1 : 0;
}
