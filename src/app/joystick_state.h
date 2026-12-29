#pragma once

#include "app/types.h"
#include "app/contracts/contracts.h"
#include "util/fixed_vec.h"

#include <array>
#include <cstdint>

namespace app {

// The Harp preset's hand on the strings.
struct HarpState {
  static constexpr uint8_t kStrings = 12;
  int8_t cursor = -1;         // string under the stick, -1 with the hand lifted
  bool returning = false;     // the stick is springing back: strings stay silent
  bool through_rest = false;  // ...and has reached the centre since
  bool wait_rest = false;     // the stick must come back to the centre first
  uint32_t active_ms = 0;     // last crossing, or arrival at the centre
  uint32_t next_pluck_ms = 0; // when the strings already on their way have sounded
  // What was plucked last on each string and until when it rings (screen).
  std::array<uint8_t, kStrings> ring_note{};
  std::array<uint32_t, kStrings> ring_until{};
};

struct JoystickState {
  // Core
  JoystickPlayMode mode = JoystickPlayMode::kQuality;
  uint8_t quality_map_index = 0;
  bool quality_retrigger = false;
  // True while any live preset (Morph, Pulse, Solo) keeps going with the stick
  // released; `latched_dir` is the direction Morph and Pulse keep.
  bool latch_active = false;
  int8_t latched_dir = -1;
  bool last_btn = false;
  int8_t last_dir = -1;
  // Physical and keypad-as-joy gestures have independent edge tracking.  A
  // release from one source must not synthesize a release for the other.
  int8_t physical_dir = -1;
  int8_t keypad_dir = -1;
  int16_t raw_x = 0;  // centered ADC X value for XY graph
  int16_t raw_y = 0;  // centered ADC Y value for XY graph
  // Movement since the previous pass (process_joystick). `speed` is in axis
  // units per ms, negative when unknown; `outward` is the change of the
  // deflection, negative on the way back to the centre.
  int16_t motion_x = 0;
  int16_t motion_y = 0;
  uint32_t motion_ms = 0;
  uint16_t motion_elapsed = 0;  // ms between the last two passes, 0 when unknown
  bool motion_valid = false;
  float stick_speed = -1.0f;
  float stick_outward = 0.0f;

  // Pitch bend
  int16_t last_bend = 0;
  bool bend_neutral_required = false;
  bool recipe_neutral_required = false;
  float bend_snap_semitones = 0.0f;

  // Note playback: NOTES family, Sustain=momentary (direct-MIDI, self-managed).
  std::array<uint8_t, 8> note_active{};
  uint8_t note_active_count = 0;
  uint8_t note_channel = 0;
  bool note_one_shot = false;
  uint32_t note_off_due_ms = 0;
  std::array<contract::VoiceToken, 8> note_tokens{};
  uint8_t last_note = 60;
  int8_t note_octave = 0;

  // Walk state (NOTES, Gesture=walk)
  uint8_t walk_index = 0;
  bool walk_started = false;  // the note at walk_index has been played

  // Browse state (CHORD active direction / degree tracking)
  uint8_t browse_index = 0;

  // Velocity-from-distance curve, read by NOTES momentary clock playback
  // (Velocity=byDistance).
  uint8_t chordvel_curve = 0;   // 0=linear, 1=exp, 2=log

  // NOTES family, Sustain=latch: one sustained note (or chord, if Voices=chord)
  // per direction. Mono=on means "only one direction latched at a time," not
  // a separate mechanism.
  uint8_t drone_active_mask = 0; // Bitmask: which of 8 dirs have active latch notes
  uint8_t drone_notes[8] = {};
  util::FixedVec<uint8_t, 8> drone_chords[8];
  util::FixedVec<contract::VoiceToken, 8> drone_tokens[8];
  uint8_t drone_channels[8] = {};

  // Live presets (joy_live.cpp): Harp, Morph, Pulse, Solo.
  HarpState harp{};
  bool latch_cancelled = false;   // the push that ended a latch does nothing else
  float push_level = 0.0f;        // how far the stick is, or was last, pushed: 0..1
  uint32_t push_level_ms = 0;
  bool morph_applied = false;     // the modifier's quality is Morph's
  bool pulse_running = false;
  uint8_t pulse_velocity = 0;
  uint32_t pulse_harmony = 0;     // fingerprint of everything that shapes the chord
  bool solo_running = false;      // latched: improvises with the stick released
  bool solo_flick_stops = false;  // this push began while it was already running
  uint32_t solo_push_ms = 0;
  bool clock_running = false;     // external transport, to notice its Stop

  // CONT family: last CC values sent per axis, for change-only dedup.
  int16_t cc_last_x = -1;
  int16_t cc_last_y = -1;

  // CHORD family, Moves=voicing.
  uint8_t voicing_selection = 0; // engine::VoicingSpread
  bool voicing_auto_reset = true;// Reset voicing when chord changes

  // CHORD family, Order=ranking: tension-sorted quality slots
  // (discover_rebuild_slots), one per compass direction (kDiscoverMap ranks
  // all 8 directions; none is reserved for a suggestion).
  const char* discover_slots[8] = {};   // 8 tension-sorted qualities (0=least tense)

  // Improvements
  bool joy_vel_enabled = false;           // (C) velocity-from-distance
  bool keypad_as_joy = false;             // Use keypad 1-9 as joystick directions
  bool keypad_gesture_active = false;
  uint8_t voicing_last_degree = 0;        // (D) track chord changes
  uint8_t cc_dead_zone = 10;              // (F) center dead zone
  uint8_t cc_preset = 0;                  // (G) 0=Custom,1-4=presets
  uint8_t bend_vibrato_depth = 0;         // (I) from Y-axis

  // PARAM family: per-axis (up_down, left_right, nw_se, ne_sw) momentary
  // bookkeeping — the value a Hold=momentary axis must restore on release.
  int32_t param_saved_value[4] = {};
  bool param_axis_active[4] = {};
};

}  // namespace app
