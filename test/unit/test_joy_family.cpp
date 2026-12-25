// Tests: the JoyFamily/preset data model: twelve selectable presets in four
// families (NOTES, SOLO, CHORD, CONT). Harmony folded into Drone; Arp/Feel/Dynamics
// and the PARAM-family Flip preset are no longer offered.
#include "../framework.h"
#include "app/contracts/contracts.h"
#include "app/joy_family.h"

using namespace app;

// The order is the keypad's: four presets per row, keys 1 2 3 A / 4 5 6 B /
// 7 8 9 C.
static void test_twelve_presets_in_keypad_order() {
  struct Expected { const char* name; JoyFamily family; };
  static constexpr Expected kExpected[] = {
      {"Lead", JoyFamily::kNotes},  {"Solo", JoyFamily::kSolo},   {"Harp", JoyFamily::kNotes},   {"Bass", JoyFamily::kNotes},
      {"Morph", JoyFamily::kChord}, {"Pulse", JoyFamily::kChord}, {"Colors", JoyFamily::kChord}, {"Discover", JoyFamily::kChord},
      {"Voicings", JoyFamily::kChord}, {"Drone", JoyFamily::kNotes}, {"Bend", JoyFamily::kCont}, {"Macro", JoyFamily::kCont},
  };
  const size_t n = static_cast<size_t>(PresetId::kCount);
  ASSERT_EQ(n, sizeof(kExpected) / sizeof(kExpected[0]));
  for (size_t i = 0; i < n; ++i) {
    ASSERT_STREQ(kPresets[i].name, kExpected[i].name);
    ASSERT_TRUE(kPresets[i].family == kExpected[i].family);
    ASSERT_EQ(static_cast<size_t>(kPresets[i].id), i);
    ASSERT_EQ(preset_for_key(static_cast<uint8_t>(i)), kPresets[i].id);
    ASSERT_TRUE(std::strlen(kPresets[i].hint) > 0 && std::strlen(kPresets[i].hint) <= 21);
  }
  // The bottom row (* 0 # D) has other jobs in the 0-layer.
  for (uint8_t key = 12; key < 16; ++key) ASSERT_EQ(preset_for_key(key), PresetId::kCount);
}

static void test_harp_sweeps_chord_tones() {
  const auto s = preset_defaults(PresetId::kHarp);
  ASSERT_TRUE(s.notes.source == NoteSource::kChordTones);
  ASSERT_TRUE(s.notes.gesture == NoteGesture::kSweep);
  ASSERT_TRUE(s.notes.channel == NoteChannel::kLead);
}

// No selectable preset belongs to PARAM any more: Flip was its only member.
static void test_no_preset_belongs_to_the_param_family() {
  for (size_t i = 0; i < static_cast<size_t>(PresetId::kCount); ++i)
    ASSERT_TRUE(kPresets[i].family != JoyFamily::kParam);
}

static void test_lead_preset_matches_melody_sub_a() {
  auto s = preset_defaults(PresetId::kLead);
  ASSERT_TRUE(s.notes.source == NoteSource::kScale);
  ASSERT_TRUE(s.notes.gesture == NoteGesture::kWalk);
  ASSERT_TRUE(s.notes.voices == NoteVoices::kNote);
  ASSERT_TRUE(s.notes.sustain == NoteSustain::kMomentary);
  ASSERT_TRUE(s.notes.velocity_mode == NoteVelocityMode::kByDistance);
  ASSERT_TRUE(s.notes.channel == NoteChannel::kLead);
}

static void test_bass_preset_matches_bassclock() {
  auto s = preset_defaults(PresetId::kBass);
  ASSERT_TRUE(s.notes.source == NoteSource::kScale);
  ASSERT_TRUE(s.notes.gesture == NoteGesture::kClock);
  ASSERT_EQ(s.notes.octave, -2);
  ASSERT_TRUE(s.notes.mono);
}

static void test_drone_preset_matches_drone() {
  auto s = preset_defaults(PresetId::kDrone);
  ASSERT_TRUE(s.notes.source == NoteSource::kDegrees);
  ASSERT_TRUE(s.notes.gesture == NoteGesture::kClock);
  ASSERT_TRUE(s.notes.voices == NoteVoices::kChord);
  ASSERT_TRUE(s.notes.sustain == NoteSustain::kLatch);
}

static void test_apply_legacy_harmony_override_matches_old_harmony_preset() {
  // Harmony folded into Drone (config migration table): forcing
  // voices=note/mono=true/channel=lead on top of Drone's own defaults must
  // reproduce exactly what the old, now-deleted Harmony preset was.
  auto s = preset_defaults(PresetId::kDrone);
  apply_legacy_harmony_override(s.notes);
  ASSERT_TRUE(s.notes.source == NoteSource::kDegrees);  // unrelated to Harmony; Drone's own default survives
  ASSERT_TRUE(s.notes.gesture == NoteGesture::kClock);
  ASSERT_TRUE(s.notes.voices == NoteVoices::kNote);
  ASSERT_TRUE(s.notes.mono);
  ASSERT_TRUE(s.notes.sustain == NoteSustain::kLatch);
  ASSERT_TRUE(s.notes.channel == NoteChannel::kLead);
}

static void test_colors_preset_matches_quality() {
  auto s = preset_defaults(PresetId::kColors);
  ASSERT_EQ(s.chord.palette, 0u);  // CLSC
  ASSERT_TRUE(s.chord.order == ChordOrder::kFixed);
}

static void test_discover_preset_ranks_by_consonance() {
  auto s = preset_defaults(PresetId::kDiscover);
  ASSERT_TRUE(s.chord.order == ChordOrder::kRanking);
}

// Voicings has no field of its own left: a direction writes the Voicing
// parameter and nothing is retriggered, so its ChordParams are the plain ones.
static void test_voicings_preset_is_plain_chord_params() {
  auto s = preset_defaults(PresetId::kVoicings);
  ChordParams plain;
  ASSERT_EQ(s.chord.palette, plain.palette);
  ASSERT_TRUE(s.chord.order == ChordOrder::kFixed);
  ASSERT_FALSE(s.chord.retrigger);
}

static void test_bend_preset_matches_bend() {
  auto s = preset_defaults(PresetId::kBend);
  ASSERT_TRUE(s.cont.x_target == ContTarget::kBend);
  ASSERT_TRUE(s.cont.y_target == ContTarget::kVibrato);
  ASSERT_TRUE(s.cont.bend_snap == ContBendSnap::kChordTones);
}

static void test_macro_preset_sends_cc_both_axes() {
  auto s = preset_defaults(PresetId::kMacro);
  ASSERT_TRUE(s.cont.x_target == ContTarget::kCc);
  ASSERT_TRUE(s.cont.y_target == ContTarget::kCc);
}

// Flip is disabled: the name survives only as an alias of kCount, so it is
// out of range for kPresets and recalls nothing.
static void test_flip_is_a_disabled_alias_of_count() {
  ASSERT_TRUE(PresetId::kFlip == PresetId::kCount);
  JoyFamilyState fresh;
  auto s = preset_defaults(PresetId::kFlip);
  ASSERT_TRUE(s.param.up_down.target == fresh.param.up_down.target);
  ASSERT_TRUE(s.param.left_right.target == AxisTarget::kNone);
  ASSERT_TRUE(s.notes.source == fresh.notes.source);
  ASSERT_TRUE(s.cont.x_target == fresh.cont.x_target);
}

static void test_preset_defaults_only_touch_their_own_family() {
  // preset_defaults() returns a full JoyFamilyState; the other three
  // families in it must stay at their plain defaults, matching the
  // "editing one family never disturbs another" invariant this data model
  // exists to support.
  JoyFamilyState fresh;
  auto s = preset_defaults(PresetId::kBass);
  ASSERT_TRUE(s.chord.palette == fresh.chord.palette);
  ASSERT_TRUE(s.cont.x_target == fresh.cont.x_target);
  ASSERT_TRUE(s.param.up_down.target == fresh.param.up_down.target);
}

static void test_joystick_push_param_covers_every_preset() {
  contract::ParamId out;
  ASSERT_TRUE(joystick_push_param(PresetId::kLead, out)); ASSERT_TRUE(out == contract::ParamId::NotesSource);
  ASSERT_TRUE(joystick_push_param(PresetId::kBass, out)); ASSERT_TRUE(out == contract::ParamId::NotesSource);
  ASSERT_TRUE(joystick_push_param(PresetId::kDrone, out)); ASSERT_TRUE(out == contract::ParamId::NotesSource);
  ASSERT_TRUE(joystick_push_param(PresetId::kColors, out)); ASSERT_TRUE(out == contract::ParamId::ChordPalette);
  ASSERT_TRUE(joystick_push_param(PresetId::kDiscover, out)); ASSERT_TRUE(out == contract::ParamId::ChordPalette);
  ASSERT_TRUE(joystick_push_param(PresetId::kHarp, out)); ASSERT_TRUE(out == contract::ParamId::NotesSource);
  ASSERT_TRUE(joystick_push_param(PresetId::kSolo, out)); ASSERT_TRUE(out == contract::ParamId::SoloStyle);
  ASSERT_TRUE(joystick_push_param(PresetId::kMorph, out)); ASSERT_TRUE(out == contract::ParamId::ChordLatch);
  ASSERT_TRUE(joystick_push_param(PresetId::kPulse, out)); ASSERT_TRUE(out == contract::ParamId::ChordLatch);
  ASSERT_FALSE(joystick_push_param(PresetId::kVoicings, out));
  ASSERT_FALSE(joystick_push_param(PresetId::kBend, out));
  ASSERT_FALSE(joystick_push_param(PresetId::kMacro, out));
  ASSERT_FALSE(joystick_push_param(PresetId::kFlip, out));
}

int main() {
  TEST_SUITE("JoyFamily — data model");
  RUN_TEST(test_twelve_presets_in_keypad_order);
  RUN_TEST(test_harp_sweeps_chord_tones);
  RUN_TEST(test_no_preset_belongs_to_the_param_family);
  RUN_TEST(test_lead_preset_matches_melody_sub_a);
  RUN_TEST(test_bass_preset_matches_bassclock);
  RUN_TEST(test_drone_preset_matches_drone);
  RUN_TEST(test_apply_legacy_harmony_override_matches_old_harmony_preset);
  RUN_TEST(test_colors_preset_matches_quality);
  RUN_TEST(test_discover_preset_ranks_by_consonance);
  RUN_TEST(test_voicings_preset_is_plain_chord_params);
  RUN_TEST(test_bend_preset_matches_bend);
  RUN_TEST(test_macro_preset_sends_cc_both_axes);
  RUN_TEST(test_flip_is_a_disabled_alias_of_count);
  RUN_TEST(test_preset_defaults_only_touch_their_own_family);
  RUN_TEST(test_joystick_push_param_covers_every_preset);
  test_print_result();
  return g_fail ? 1 : 0;
}
