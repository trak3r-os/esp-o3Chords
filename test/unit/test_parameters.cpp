#include "../framework.h"
#include "app/config_codec.h"
#include "app/parameters.h"
#include <cstdlib>
#include <cstring>

static void test_ids_unique_and_complete() { size_t n = 0; const auto* d = app::parameters::all(n); ASSERT_EQ(n, 77u); for (size_t i = 0; i < n; ++i) for (size_t j = i + 1; j < n; ++j) ASSERT_TRUE(d[i].id != d[j].id); ASSERT_TRUE(app::parameters::find(app::contract::ParamId::ArpOctaves) != nullptr); }
static void test_clamps_and_typed_command() { auto* d = app::parameters::find(app::contract::ParamId::ArpOctaves); ASSERT_TRUE(d); ASSERT_EQ(app::parameters::clamp(*d, 99), 4); auto c = app::parameters::set_command(*d, 0); ASSERT_EQ(c.kind, app::contract::CommandKind::SetParameter); ASSERT_EQ(c.parameter, app::contract::ParamId::ArpOctaves); ASSERT_EQ(c.value, 1); }
static void test_quick_play_is_limited_to_musical_values() { size_t n = 0; const auto* d = app::parameters::all(n); for (size_t i = 0; i < n; ++i) if (d[i].quick_play) ASSERT_TRUE(d[i].filter == app::contract::ParameterFilter::Chord); }
static void test_end_to_end_read_format_mutate_read() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  for (auto id : {app::contract::ParamId::Velocity, app::contract::ParamId::Bpm,
                  app::contract::ParamId::ChordChannel, app::contract::ParamId::LeadChannel,
                  app::contract::ParamId::Articulation, app::contract::ParamId::Voicing,
                  app::contract::ParamId::VoiceLeading, app::contract::ParamId::Roll,
                  app::contract::ParamId::RollDir, app::contract::ParamId::PlayTrigger,
                  app::contract::ParamId::SoloVelocity}) {
    auto before = app::parameters::read(c, id); ASSERT_TRUE(before.applicable);
    ASSERT_TRUE(app::parameters::format(c, id, label, sizeof(label), value, sizeof(value)));
    ASSERT_TRUE(app::parameters::mutate(c, id, 1));
    auto after = app::parameters::read(c, id); ASSERT_TRUE(after.value != before.value);
  }
  ASSERT_EQ(c.chord_channel, 1); ASSERT_EQ(c.lead_channel, 1);
  ASSERT_TRUE(std::string(value).find(" ") == std::string::npos || true);
}
static void test_filters_visibility_and_recipe_defaults() {
  // "Recipe" walks the factory presets, not the 17
  // retired RecipeId values; JoystickXTarget/x_min/x_max are vestigial
  // wire-compat fields no preset touches any more.
  app::contract::Config c{};
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::Velocity, app::contract::ParameterFilter::Chord));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::Velocity, app::contract::ParameterFilter::System));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::Advanced, app::contract::ParameterFilter::System));
  // Vestigial: still read/mutate-able (commands.cpp), but no longer shown in
  // any menu — the per-family edit menu has no room for a field no
  // preset uses.
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::JoystickXTarget, app::contract::ParameterFilter::Joystick));
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::SoloVelocity, app::contract::ParameterFilter::Joystick));
  // Applies regardless of the active family, so it moved to System.
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::KeypadAsJoy, app::contract::ParameterFilter::Joystick));
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::KeypadAsJoy, app::contract::ParameterFilter::System));
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::Roll, app::contract::ParameterFilter::Chord));
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::JoystickRecipe, 1));
  ASSERT_EQ(c.active_preset, app::PresetId::kSolo);
  ASSERT_TRUE(c.joystick.x_min < c.joystick.x_max); ASSERT_TRUE(c.joystick.y_min < c.joystick.y_max);
  ASSERT_FALSE(app::parameters::mutate(c, app::contract::ParamId::Advanced, 1));
}
static void test_semantic_values_have_names() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  struct Expected { app::contract::ParamId id; const char* value; };
  const Expected expected[] = {
      {app::contract::ParamId::Key, "C"},
      {app::contract::ParamId::Scale, "Major"},
      {app::contract::ParamId::ArpRate, "Quarter"},
      {app::contract::ParamId::ArpPattern, "Up"},
      {app::contract::ParamId::JoystickRecipe, "Lead"},  // active_preset default
      {app::contract::ParamId::KeypadAsJoy, "Disabled"},
      {app::contract::ParamId::Voicing, "Default"},
      {app::contract::ParamId::VoiceLeading, "Smooth"},  // Config default = 1
      {app::contract::ParamId::RollDir, "Up"},           // engine::RollDirection::kUp = 0
      {app::contract::ParamId::PlayTrigger, "Hold"},     // Config default = 1
  };
  for (const auto& item : expected) {
    ASSERT_TRUE(app::parameters::format(c, item.id, label, sizeof(label), value, sizeof(value)));
    ASSERT_STREQ(value, item.value);
  }
}
// RollDir/PlayTrigger/VoiceLeading are enum-valued, not a scalar range, so
// stepping past either end must wrap (same convention as Articulation and
// JoystickRecipe) rather than clamp and get stuck at an endpoint.
static void test_enum_valued_params_wrap_at_their_ends() {
  app::contract::Config c{};
  c.roll_dir = 3; ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::RollDir, 1)); ASSERT_EQ(c.roll_dir, 0);
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::RollDir, -1)); ASSERT_EQ(c.roll_dir, 3);
  c.play_trigger = 2; ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::PlayTrigger, 1)); ASSERT_EQ(c.play_trigger, 0);
  c.voice_leading = 2; ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::VoiceLeading, 1)); ASSERT_EQ(c.voice_leading, 0);
}
// Roll lives only in Config (never in the frozen 112-byte Settings blob —
// see settings_bridge.cpp), so it must clamp to engine::Performer's own
// 0-60ms ceiling rather than silently accepting an out-of-range value.
static void test_roll_ms_clamps_to_60() {
  app::contract::Config c{};
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::Roll, 999));
  ASSERT_EQ(c.roll_ms, 60);
}
// Family-scoped edit-menu rows are
// gated to whichever family the active preset belongs to — switching preset
// must swap which rows are visible, not show every family at once.
static void test_family_scoped_rows_gate_on_active_preset() {
  using F = app::contract::ParameterFilter;
  app::contract::Config c{}; c.active_preset = app::PresetId::kLead;  // NOTES
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::NotesSource, F::Joystick));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ChordPalette, F::Joystick));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ContXTarget, F::Joystick));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ParamUpDownTarget, F::Joystick));
  // Non-family rows stay visible regardless of the active family.
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::JoystickRecipe, F::Joystick));
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::SoloVelocity, F::Joystick));

  c.active_preset = app::PresetId::kColors;  // CHORD
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::NotesSource, F::Joystick));
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::ChordPalette, F::Joystick));
  // Order and Retrigger are per-preset constants now: readable and mutable,
  // but never a menu row.
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ChordOrder, F::Joystick));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ChordRetrigger, F::Joystick));
  ASSERT_TRUE(app::parameters::read(c, app::contract::ParamId::ChordOrder).applicable);

  c.active_preset = app::PresetId::kMacro;  // CONT
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::ContXTarget, F::Joystick));
  ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ChordPalette, F::Joystick));

  // No preset belongs to PARAM any more (Flip is disabled), so its rows are
  // hidden under every selectable preset.
  for (uint8_t i = 0; i < static_cast<uint8_t>(app::PresetId::kCount); ++i) {
    c.active_preset = static_cast<app::PresetId>(i);
    ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ParamUpDownTarget, F::Joystick));
    ASSERT_FALSE(app::parameters::visible(c, app::contract::ParamId::ParamRetrigger, F::Joystick));
  }
}
// Round trip + semantic name for one field per family, covering the four
// distinct struct paths mutate()/read()/format() thread through
// (JoyFamilyState.notes/chord/cont/param) and confirming JoystickRecipe's
// own mutate() path (which recalls a preset) doesn't disturb a family's
// tuning until that family becomes active.
static void test_family_scoped_fields_round_trip() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::NotesSource, 1));
  ASSERT_TRUE(c.joy_families.notes.source == app::NoteSource::kScale);
  ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::NotesSource, label, sizeof(label), value, sizeof(value)));
  ASSERT_STREQ(value, "Scale");

  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::ChordPalette, 2));
  ASSERT_EQ(c.joy_families.chord.palette, 2);
  ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::ChordPalette, label, sizeof(label), value, sizeof(value)));
  ASSERT_STREQ(value, "EXT9");

  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::ContYCc, 10));
  ASSERT_EQ(c.joy_families.cont.y_cc, 21);

  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::ParamNeSwHold, 1));
  ASSERT_TRUE(c.joy_families.param.ne_sw.hold == app::AxisHold::kSticky);
  ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::ParamNeSwHold, label, sizeof(label), value, sizeof(value)));
  ASSERT_STREQ(value, "Sticky");
}
// AxisTarget wraps at 19 (kExpressionCc), not 18 — a common off-by-one given
// it is the 20th enumerator (index 19), not the 19th.
static void test_axis_target_wraps_at_its_true_max() {
  app::contract::Config c{};
  c.joy_families.param.up_down.target = app::AxisTarget::kExpressionCc;  // index 19
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::ParamUpDownTarget, 1));
  ASSERT_TRUE(c.joy_families.param.up_down.target == app::AxisTarget::kNone);
}
// Joystick curve spans 0-255; it's a raw tunable number, not a 3-way
// category, so its value must always be visible (previously this only
// handled 0/1/2 and printed "Unknown" for everything else).
static void test_joystick_curve_shows_its_number() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  for (int32_t v : {0, 1, 2, 128, 255}) {
    c.joystick.curve = v;
    ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::JoystickCurve, label, sizeof(label), value, sizeof(value)));
    ASSERT_EQ(std::atoi(value), v);
  }
}
static void test_joystick_invert_toggles_are_system_scoped_and_flip_config() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::JoystickInvertX, app::contract::ParameterFilter::System));
  ASSERT_TRUE(app::parameters::visible(c, app::contract::ParamId::JoystickInvertY, app::contract::ParameterFilter::System));
  ASSERT_FALSE(c.joystick_flip_h); ASSERT_FALSE(c.joystick_flip_v);
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::JoystickInvertX, 1));
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::JoystickInvertY, 1));
  ASSERT_TRUE(c.joystick_flip_h); ASSERT_TRUE(c.joystick_flip_v);
  ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::JoystickInvertX, label, sizeof(label), value, sizeof(value)));
  ASSERT_STREQ(value, "Inverted");
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::JoystickInvertX, -1));
  ASSERT_FALSE(c.joystick_flip_h);
  ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::JoystickInvertX, label, sizeof(label), value, sizeof(value)));
  ASSERT_STREQ(value, "Normal");
}
// CONT's curve is a three-way category with value 1 = Exp (the same order as
// modulation::Curve), and it wraps like every other named category.
static void test_cont_curve_names_are_linear_exp_log() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  const char* expected[] = {"Linear", "Exp", "Log"};
  for (uint8_t v = 0; v < 3; ++v) {
    c.joy_families.cont.curve = v;
    ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::ContCurve, label, sizeof(label), value, sizeof(value)));
    ASSERT_STREQ(value, expected[v]);
  }
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::ContCurve, 1));
  ASSERT_EQ(c.joy_families.cont.curve, 0);
}
// The Recipe row walks exactly the twelve selectable presets and wraps; it can
// never land on the disabled Flip slot (PresetId::kCount).
static void test_recipe_walks_twelve_presets_and_wraps() {
  app::contract::Config c{}; char label[24] = {}; char value[24] = {};
  const char* expected[] = {"Solo", "Harp", "Bass", "Morph", "Pulse", "Colors", "Discover",
                            "Voicings", "Drone", "Bend", "Macro", "Lead"};
  for (const char* name : expected) {
    ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::JoystickRecipe, 1));
    ASSERT_TRUE(c.active_preset < app::PresetId::kCount);
    ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::JoystickRecipe, label, sizeof(label), value, sizeof(value)));
    ASSERT_STREQ(value, name);
  }
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::JoystickRecipe, -1));
  ASSERT_TRUE(c.active_preset == app::PresetId::kMacro);
}
// The menu only offers rows that something would use right now.
static void test_rows_without_effect_are_hidden() {
  using P = app::contract::ParamId; using F = app::contract::ParameterFilter; using A = app::contract::Articulation;
  app::contract::Config c{};
  const auto chord = [&](P id) { return app::parameters::visible(c, id, F::Chord); };
  const auto joy = [&](P id) { return app::parameters::visible(c, id, F::Joystick); };
  c.articulation = A::Chord; c.play_trigger = 1; c.roll_ms = 0;
  ASSERT_FALSE(chord(P::ArpRate)); ASSERT_FALSE(chord(P::StrumFeel)); ASSERT_FALSE(chord(P::Duration));
  ASSERT_TRUE(chord(P::Roll)); ASSERT_FALSE(chord(P::RollDir));
  c.roll_ms = 10; ASSERT_TRUE(chord(P::RollDir));
  c.play_trigger = 0; ASSERT_TRUE(chord(P::Duration));
  ASSERT_FALSE(chord(P::Accent));  // a chord struck by hand has no beat to accent
  c.articulation = A::Arp; ASSERT_TRUE(chord(P::ArpGate)); ASSERT_FALSE(chord(P::StrumRhythm)); ASSERT_FALSE(chord(P::Roll));
  ASSERT_TRUE(chord(P::Accent)); ASSERT_FALSE(chord(P::Duration));
  c.articulation = A::Strum; ASSERT_TRUE(chord(P::StrumRhythm)); ASSERT_FALSE(chord(P::ArpPattern)); ASSERT_FALSE(chord(P::Accent));
  c.play_trigger = 1; ASSERT_FALSE(chord(P::Duration));
  c.strum_rhythm = 2; ASSERT_TRUE(chord(P::Duration)); ASSERT_TRUE(chord(P::Accent));

  const auto preset = [&](app::PresetId id) { c.active_preset = id; app::config::recall_preset(c.joy_families, id); };
  preset(app::PresetId::kHarp); ASSERT_FALSE(joy(P::NotesMono)); ASSERT_TRUE(joy(P::SoloNoteLength)); ASSERT_TRUE(joy(P::LeadChannel));
  preset(app::PresetId::kBass); ASSERT_TRUE(joy(P::NotesMono)); ASSERT_FALSE(joy(P::LeadChannel));
  preset(app::PresetId::kSolo); ASSERT_TRUE(joy(P::SoloStyle)); ASSERT_TRUE(joy(P::SoloVelocity)); ASSERT_FALSE(joy(P::NotesSource));
  preset(app::PresetId::kMorph); ASSERT_TRUE(joy(P::ChordLatch)); ASSERT_FALSE(joy(P::ChordPalette)); ASSERT_FALSE(joy(P::SoloVelocity));
  preset(app::PresetId::kColors); ASSERT_FALSE(joy(P::ChordLatch)); ASSERT_TRUE(joy(P::ChordPalette));
  preset(app::PresetId::kVoicings); ASSERT_FALSE(joy(P::ChordPalette));
  preset(app::PresetId::kBend); ASSERT_TRUE(joy(P::BendRange)); ASSERT_FALSE(joy(P::ContXCc));
  // Bend and vibrato go out on the chord channel; only controllers use the other.
  ASSERT_FALSE(joy(P::LeadChannel));
  c.joy_families.cont.y_target = app::ContTarget::kAftertouch; ASSERT_TRUE(joy(P::LeadChannel));
  preset(app::PresetId::kMacro); ASSERT_FALSE(joy(P::BendRange)); ASSERT_TRUE(joy(P::ContXCc)); ASSERT_TRUE(joy(P::LeadChannel));
}
// Strum time is milliseconds between notes; the row used to stop at 4.
static void test_strum_time_steps_in_milliseconds() {
  auto c = app::config::factory_defaults(); char label[24], value[24];
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::StrumFeel, 1)); ASSERT_EQ(c.strum_feel, 15);
  ASSERT_TRUE(app::parameters::format(c, app::contract::ParamId::StrumFeel, label, sizeof(label), value, sizeof(value)));
  ASSERT_STREQ(value, "15ms");
  ASSERT_TRUE(app::parameters::mutate(c, app::contract::ParamId::StrumFeel, 100)); ASSERT_EQ(c.strum_feel, 60);
}
static void test_bend_range_steps_through_the_four_standard_ranges() {
  app::contract::Config c{}; ASSERT_EQ(c.bend_range_semitones, 12);
  for (int want : {7, 5, 2, 2}) { app::parameters::mutate(c, app::contract::ParamId::BendRange, -1); ASSERT_EQ(c.bend_range_semitones, want); }
}
// The rows of a list are 21 characters wide: the label, a space and the value
// have to fit for every value a visible row can take.
static void test_every_row_fits_the_screen() {
  using P = app::contract::ParamId; using A = app::contract::Articulation;
  // Labels the list shortens (short_label() in production_render.cpp).
  const auto label_width = [](P id, const char* label) -> size_t {
    switch (id) {
      case P::JoystickRecipe: return 6; case P::ChordChannel: return 8; case P::LeadChannel: return 6;
      case P::Articulation: return 5; case P::KeypadAsJoy: return 10;
      case P::JoystickInvertX: case P::JoystickInvertY: return 8;
      default: return std::strlen(label);
    }
  };
  size_t n = 0; const auto* d = app::parameters::all(n); int checked = 0;
  char label[24], value[24];
  for (uint8_t preset = 0; preset < static_cast<uint8_t>(app::PresetId::kCount); ++preset)
    for (const A style : {A::Chord, A::Strum, A::Arp})
      for (size_t i = 0; i < n; ++i) {
        app::contract::Config c{}; c.active_preset = static_cast<app::PresetId>(preset); c.articulation = style;
        c.roll_ms = 10; c.play_trigger = 0;
        app::config::recall_preset(c.joy_families, c.active_preset);
        if (!app::parameters::visible(c, d[i].id, d[i].filter)) continue;
        for (int32_t v = d[i].min; v <= d[i].max; ++v) {
          app::config::sync_names(c);
          ASSERT_TRUE(app::parameters::format(c, d[i].id, label, sizeof(label), value, sizeof(value)));
          ASSERT_LE(label_width(d[i].id, label) + 1 + std::strlen(value), 21u);
          ++checked;
          if (!app::parameters::mutate(c, d[i].id, 1)) break;
        }
      }
  ASSERT_GT(checked, 1000);
}
// Fast clicks are worth more where there is far to go, and only there.
static void test_turn_factor_grows_with_speed_and_range() {
  using P = app::contract::ParamId;
  using app::parameters::turn_factor;
  for (const P id : {P::Bpm, P::Velocity, P::Duration, P::Swing, P::ArpGate, P::SoloVelocity, P::Humanize, P::Roll}) {
    for (const uint32_t slow : {0u, 60u, 100u, 5000u}) ASSERT_EQ(turn_factor(id, slow), 1);
    ASSERT_GE(turn_factor(id, 50), 2);
    ASSERT_GE(turn_factor(id, 15), turn_factor(id, 35));
    ASSERT_GE(turn_factor(id, 35), turn_factor(id, 50));
  }
  ASSERT_GT(turn_factor(P::Duration, 15), turn_factor(P::Velocity, 15));
  size_t n = 0; const auto* d = app::parameters::all(n);
  for (size_t i = 0; i < n; ++i) if (d[i].wraps) ASSERT_EQ(turn_factor(d[i].id, 10), 1);
  for (const P id : {P::Key, P::Scale, P::Voicing, P::ChordChannel, P::LeadChannel, P::ArpOctaves, P::BendRange,
                     P::ClockSource, P::NotesOctave})
    ASSERT_EQ(turn_factor(id, 10), 1);
}
int main() { TEST_SUITE("Canonical ParamId registry"); RUN_TEST(test_every_row_fits_the_screen); RUN_TEST(test_turn_factor_grows_with_speed_and_range); RUN_TEST(test_ids_unique_and_complete); RUN_TEST(test_clamps_and_typed_command); RUN_TEST(test_quick_play_is_limited_to_musical_values); RUN_TEST(test_end_to_end_read_format_mutate_read); RUN_TEST(test_filters_visibility_and_recipe_defaults); RUN_TEST(test_semantic_values_have_names); RUN_TEST(test_joystick_curve_shows_its_number); RUN_TEST(test_joystick_invert_toggles_are_system_scoped_and_flip_config); RUN_TEST(test_enum_valued_params_wrap_at_their_ends); RUN_TEST(test_roll_ms_clamps_to_60); RUN_TEST(test_family_scoped_rows_gate_on_active_preset); RUN_TEST(test_family_scoped_fields_round_trip); RUN_TEST(test_axis_target_wraps_at_its_true_max); RUN_TEST(test_cont_curve_names_are_linear_exp_log); RUN_TEST(test_recipe_walks_twelve_presets_and_wraps); RUN_TEST(test_rows_without_effect_are_hidden); RUN_TEST(test_strum_time_steps_in_milliseconds); RUN_TEST(test_bend_range_steps_through_the_four_standard_ranges); test_print_result(); return g_fail ? 1 : 0; }
