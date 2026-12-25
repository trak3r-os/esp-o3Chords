#pragma once

#include "app/joy_family.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace engine {

// What the stick asks of the soloist. Refreshed on every main-loop pass while
// the Solo preset is active.
struct SoloControl {
  bool active = false;
  float x = 0.0f;          // -1 (left, sparse) .. +1 (right, busy)
  float y = 0.0f;          // -1 (down) .. +1 (up): where the line is heading
  float intensity = 0.0f;  // 0..1 deflection: how hard it plays
  app::SoloStyle style = app::SoloStyle::kMelodic;
  app::SoloSpeed speed = app::SoloSpeed::kStick;
  uint8_t velocity = 100;  // the configured solo velocity, at full intensity
  uint8_t center = 72;     // MIDI note the line gravitates to
};

// The harmony under the solo, as pitch classes 0-11. chord[0] is the root,
// scale[0] the tonic.
struct SoloHarmony {
  std::array<uint8_t, 8> chord{};
  uint8_t chord_count = 0;
  std::array<uint8_t, 12> scale{};
  uint8_t scale_count = 0;
  bool operator==(const SoloHarmony& o) const {
    return chord == o.chord && chord_count == o.chord_count && scale == o.scale && scale_count == o.scale_count;
  }
  bool operator!=(const SoloHarmony& o) const { return !(*this == o); }
};

struct SoloStep {
  bool rest = true;  // nothing starts here; a long note may still be ringing
  uint8_t note = 0;
  uint8_t velocity = 0;
  // Length as a share of the step. Just over 100 overlaps into the next note
  // (legato); several hundred is a long note, held through the rests after it.
  uint16_t gate_percent = 80;
};

// The improviser: a pure, deterministic note generator. It knows nothing about
// MIDI, clocks or tasks; Engine asks for one step at a time and schedules it:
//
//   const uint16_t len = solo.step_ticks(control, tick_in_bar);
//   const SoloStep s = solo.next(control, tick_in_bar);   // again in len ticks
//
// How it thinks: a phrase of a few bars is laid out first (which bar states a
// motif, which one answers it, where it breathes, the arc of its register).
// Inside it every unbroken run of notes ends on an anchor - a strong beat or
// the last note before a silence - and an anchor is always a chord tone. The
// notes on the way there are the cheapest path under the style's taste for
// steps, leaps, turns and chromatic notes, so passing notes always lead
// somewhere.
class SoloPlayer {
 public:
  static constexpr uint16_t kPpq = 24;

  // Starts a new improvisation. The same seed and inputs give the same line.
  void reset(uint32_t seed);
  void set_harmony(const SoloHarmony& harmony);
  const SoloHarmony& harmony() const { return harmony_; }

  // Length in clock ticks (24 per quarter note) of the step that starts at
  // `tick_in_bar`. A new subdivision only begins on a beat, and a step that
  // starts off the grid is cut short to land on it, so waiting this long after
  // every step keeps the line on the beat whatever the stick does. Ask again
  // for every step instead of caching it, before or after next().
  uint16_t step_ticks(const SoloControl& control, uint16_t tick_in_bar) const;
  // The same, for the step that follows the last one played.
  uint16_t step_ticks(const SoloControl& control) const { return step_ticks(control, next_tick_); }

  // The next step, `tick_in_bar` (0-95, 4/4) being where it falls.
  SoloStep next(const SoloControl& control, uint16_t tick_in_bar);

  // The step to play instead of next() when the solo is told to stop: the
  // resolution of a line left on a passing note, or a rest.
  SoloStep finish(const SoloControl& control);

  // The last notes played, oldest first, for the screen. 0 marks a rest; a
  // long note repeats for as long as it rings.
  static constexpr size_t kTrail = 24;
  uint8_t trail_size() const { return trail_size_; }
  uint8_t trail_at(uint8_t i) const { return trail_[(trail_head_ + kTrail - trail_size_ + i) % kTrail]; }

 private:
  static constexpr uint8_t kMaxRun = 8;     // half a bar of sixteenths
  static constexpr uint8_t kMaxMotif = 16;  // a bar of sixteenths

  // What a bar does in its phrase.
  enum class Role : uint8_t {
    kState,   // plays a new motif and remembers it
    kRepeat,  // the motif again, moved to where it fits the harmony
    kVary,    // the motif's notes in another rhythm
    kFree,    // carries on without it
  };
  struct Bar {
    Role role = Role::kFree;
    uint8_t groove = 0;
    int8_t lift = 0;     // how much busier than the stick asks
    uint8_t from = 0;    // silent before this tick
    uint8_t until = 96;  // silent from this tick on
  };
  struct Phrase {
    std::array<Bar, 4> bar{};
    uint8_t bars = 0;
    uint8_t pickup = 96;  // from this tick the last bar leads into the next phrase
    uint8_t arc = 0;
    app::SoloStyle style = app::SoloStyle::kMelodic;
  };

  uint32_t random();
  int roll(int sides) { return static_cast<int>((random() >> 16) * static_cast<uint32_t>(sides) >> 16); }

  uint8_t grid_for(const SoloControl& control) const;
  void begin_bar(app::SoloStyle style);
  void compose_phrase(app::SoloStyle style);
  void place_motif(uint8_t bar);
  bool sounds(uint8_t bar, uint16_t tick) const;
  int register_at(uint8_t bar, uint16_t tick) const;  // where the line wants to be
  int motif_pitch(uint8_t bar, uint8_t index) const;  // -1: not a bar of the motif, or past its end
  bool ends_phrase(uint8_t bar, uint16_t tick) const;
  void plan_run(uint16_t tick);
  int choose_target(int notes, uint8_t bar, uint16_t tick, int motif, bool guide);
  void draw_line(int target, int notes, uint16_t tick, bool guide);
  SoloStep play(const SoloControl& control, uint16_t tick, uint8_t len);
  // Two notes at most this many ticks apart belong to one line, further apart
  // there is a silence between them: a swung eighth, or a beat when singing.
  int reach() const;
  uint16_t gate_for(uint16_t tick, uint8_t len) const;
  uint8_t velocity_for(const SoloControl& control, uint16_t tick);

  // Lines on paper may dip below note 0, so these take negative notes too.
  static int pitch_class(int note) { return (note % 12 + 12) % 12; }
  bool in_chord(int note) const { return chord_mask_ >> pitch_class(note) & 1; }
  bool in_scale(int note) const { return scale_mask_ >> pitch_class(note) & 1; }
  int shift_in_scale(int note, int degrees) const;

  void push_trail(uint8_t note) {
    trail_[trail_head_] = note;
    trail_head_ = static_cast<uint8_t>((trail_head_ + 1) % kTrail);
    if (trail_size_ < kTrail) ++trail_size_;
  }

  SoloHarmony harmony_{};
  // The harmony as sets of pitch classes, bit 0 = C.
  uint16_t chord_mask_ = 0;
  uint16_t scale_mask_ = 0;  // bent to agree with the chord
  uint16_t guide_mask_ = 0;  // the notes that tell this chord from the last one
  uint16_t blue_mask_ = 0;
  uint8_t root_ = 0;

  uint32_t rng_ = 1;

  // Time
  bool started_ = false;
  bool off_grid_ = false;
  uint8_t grid_ = 0;  // ticks per step in the current beat
  uint8_t level_ = 0;  // how busy, 0-100: a groove step sounds at or above its own
  uint16_t last_tick_ = 0;
  uint16_t next_tick_ = 0;

  // Phrase
  Phrase phrase_{};
  uint8_t bar_ = 0;
  uint8_t notes_in_bar_ = 0;
  std::array<uint8_t, kMaxMotif> motif_{};
  uint8_t motif_size_ = 0;
  uint16_t motif_anchors_ = 0;  // bit per motif note that was an anchor
  uint8_t motif_bar_ = 0xFF;    // the bar motif_shift_ was chosen for
  int8_t motif_shift_ = 0;      // scale steps

  // Line
  int16_t last_note_ = -1;
  int8_t direction_ = 1;
  uint16_t since_onset_ = 0;  // ticks
  bool unresolved_ = false;  // the last note is a passing note
  bool guide_due_ = false;   // the chord changed: say so on the next strong beat
  int ringing_ = 0;      // ticks left of the last note
  int32_t register_q8_ = 0;  // 1/256 semitones
  int16_t low_ = 1;
  int16_t high_ = 127;
  std::array<uint8_t, kMaxRun> run_{};
  std::array<uint8_t, kMaxRun> run_gap_{};  // ticks from the note before
  uint8_t run_size_ = 0;
  uint8_t run_pos_ = 0;
  int16_t run_wait_ = 0;  // ticks to its next note

  std::array<uint8_t, kTrail> trail_{};
  uint8_t trail_head_ = 0;
  uint8_t trail_size_ = 0;
};

}  // namespace engine
