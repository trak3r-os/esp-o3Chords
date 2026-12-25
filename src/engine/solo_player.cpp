#include "engine/solo_player.h"

#include <algorithm>
#include <cstdlib>

namespace engine {

namespace {

using Style = app::SoloStyle;

constexpr uint16_t kBar = 96;
constexpr uint16_t kHalf = 48;  // strong beats: 1 and 3
constexpr uint16_t kBeat = 24;

constexpr uint8_t kNever = 255;
constexpr int kImpossible = 30000;

// What a style likes. Costs are relative: about 3 is a mild dislike, 10 a
// strong one.
struct Taste {
  uint8_t level_left, level_right;  // how busy at the two ends of X
  uint8_t leap[13];                 // moving by this many semitones
  uint8_t turn;                     // changing direction
  uint8_t tension;                  // a non-chord tone on beat 2 or 4
  uint8_t chromatic;                // a note outside the scale
  uint8_t pull;                     // straying from the planned contour, per semitone
  uint8_t drift;                    // how far a run travels, tenths of a semitone per step
  uint8_t span;                     // how far it may stray from the register, semitones
  uint8_t flip;                     // % chance that a run turns back
  uint8_t arc;                      // % of the phrase arc
  uint8_t arpeggio;                 // % of runs that climb the chord
  uint8_t enclosure;                // % of runs that circle their target
  uint8_t recall;                   // % of phrases that open with the last motif
  uint8_t legato;                   // gate when the next step sounds, %
  uint8_t hold, final_hold;         // longest note before a silence, ticks
};

constexpr Taste kTaste[static_cast<size_t>(Style::kCount)] = {
    // Melodic
    {10, 84, {9, 0, 0, 3, 3, 6, 14, 7, 12, 14, 22, 26, 10}, 3, 7, kNever, 3,
     9, 5, 40, 100, 0, 0, 50, 103, 66, 72},
    // Blues
    {17, 84, {3, 1, 0, 0, 3, 3, 10, 6, 12, 14, 16, 22, 9}, 2, 5, kNever, 2,
     13, 6, 40, 100, 0, 0, 45, 88, 24, 36},
    // Bebop
    {18, 100, {18, 0, 0, 2, 3, 6, 12, 9, 12, 14, 18, 24, 18}, 4, 9, 3, 2,
     17, 9, 30, 100, 25, 35, 25, 92, 15, 20},
    // Flow
    {8, 100, {26, 0, 0, 2, 3, 6, 12, 10, 14, 16, 20, 24, 16}, 10, 6, kNever, 3,
     20, 10, 12, 120, 50, 0, 40, 101, 30, 44},
};
// Climbing the chord, steps are the exception.
constexpr uint8_t kArpeggioLeap[13] = {26, 9, 7, 0, 0, 0, 3, 3, 8, 10, 16, 20, 14};

// A rhythm: the level from which each step of the bar sounds. The first notes
// to appear as X moves right are the ones the figure hangs on.
struct Groove {
  uint8_t straight[16];
  uint8_t triplet[12];
};
constexpr uint8_t kGrooves = 4;

constexpr Groove kGroove[static_cast<size_t>(Style::kCount)][kGrooves] = {
    {   // Melodic: long notes with a few short ones
        {{5, 97, 62, 90, 30, 94, 45, 92, 12, 96, 66, 84, 38, 90, 55, 94},
         {5, 70, 62, 30, 78, 58, 12, 72, 66, 38, 80, 50}},
        {{5, 95, 70, 92, 60, 96, 28, 88, 12, 94, 58, 92, 35, 92, 48, 86},
         {5, 62, 75, 45, 60, 66, 12, 74, 50, 30, 66, 70}},
        {{8, 96, 40, 92, 25, 92, 64, 86, 56, 95, 14, 90, 42, 88, 68, 93},
         {8, 76, 40, 25, 64, 70, 56, 80, 14, 44, 66, 60}},
        {{52, 96, 12, 90, 35, 94, 60, 92, 10, 90, 44, 86, 30, 96, 66, 92},
         {52, 78, 12, 35, 80, 56, 10, 66, 46, 30, 74, 62}},
    },
    {   // Blues: shuffled riffs that lean on the off-beat
        {{10, 92, 35, 85, 52, 90, 26, 80, 14, 95, 55, 88, 34, 96, 48, 90},
         {10, 75, 30, 52, 70, 26, 14, 80, 55, 34, 78, 46}},
        {{44, 90, 12, 84, 24, 92, 36, 90, 16, 94, 60, 80, 50, 90, 30, 92},
         {44, 68, 12, 24, 82, 36, 16, 64, 60, 50, 76, 30}},
        {{10, 90, 54, 82, 40, 94, 15, 88, 32, 86, 45, 92, 20, 95, 58, 84},
         {10, 60, 54, 40, 72, 15, 32, 82, 45, 20, 68, 58}},
        {{12, 84, 28, 78, 18, 95, 58, 92, 50, 90, 22, 86, 36, 92, 44, 88},
         {12, 66, 28, 18, 74, 58, 50, 78, 22, 36, 70, 44}},
    },
    {   // Bebop: eighths, with a turn of sixteenths when pushed
        {{15, 90, 38, 94, 24, 78, 32, 82, 12, 96, 42, 88, 28, 92, 35, 95},
         {15, 66, 38, 24, 58, 32, 12, 70, 42, 28, 68, 35}},
        {{40, 92, 16, 84, 30, 95, 36, 88, 12, 80, 44, 76, 26, 94, 62, 90},
         {40, 70, 16, 30, 66, 36, 12, 60, 44, 26, 72, 62}},
        {{12, 80, 36, 77, 28, 94, 40, 92, 20, 90, 34, 96, 45, 86, 18, 93},
         {12, 58, 36, 28, 68, 40, 20, 66, 34, 45, 70, 18}},
        {{18, 95, 34, 90, 14, 92, 60, 86, 38, 84, 22, 79, 32, 96, 42, 88},
         {18, 68, 34, 14, 72, 60, 38, 58, 22, 32, 66, 42}},
    },
    {   // Flow: everything sounds, the stick only opens the sixteenths
        {{5, 72, 30, 80, 16, 76, 38, 84, 8, 70, 34, 82, 20, 78, 40, 86},
         {5, 50, 34, 16, 54, 40, 8, 48, 36, 20, 56, 42}},
        {{5, 78, 36, 70, 18, 84, 28, 74, 10, 80, 40, 72, 22, 86, 32, 76},
         {5, 54, 38, 18, 48, 34, 10, 56, 42, 22, 50, 36}},
        {{5, 70, 40, 82, 22, 72, 34, 86, 8, 76, 28, 78, 16, 74, 42, 84},
         {5, 48, 42, 22, 50, 36, 8, 52, 32, 16, 54, 40}},
        {{5, 76, 32, 74, 20, 80, 42, 78, 12, 72, 38, 86, 18, 82, 30, 70},
         {5, 52, 36, 20, 56, 42, 12, 50, 40, 18, 48, 34}},
    },
};

// Where a phrase climbs and settles, in semitones around the register, at its
// start, quarters and end.
constexpr uint8_t kArcs = 4;
constexpr int8_t kArc[kArcs][5] = {
    {-3, 1, 4, 5, -1},   // arch
    {5, 4, 1, -2, -4},   // fall
    {-4, -2, 1, 5, 2},   // rise
    {2, -3, -3, 2, 0},   // dip
};

// When a chord tone lies outside the scale, the scale bends to it: this is the
// neighbour it replaces, by its interval above the root (a major third takes
// the place of the minor one below, a minor seventh of the major one above).
constexpr int8_t kReplaces[12] = {1, 1, -1, 1, -1, 1, 1, -1, -1, -1, 1, -1};

float clamp_unit(float v, float low) {
  if (!(v > low)) return low;  // also NaN
  return v < 1.0f ? v : 1.0f;
}

Style known(Style style) { return style < Style::kCount ? style : Style::kMelodic; }

const Taste& taste_of(Style style) { return kTaste[static_cast<size_t>(style)]; }

constexpr bool strong(uint16_t tick) { return tick % kHalf == 0; }

constexpr uint16_t pitch_bit(int note) { return static_cast<uint16_t>(1u << (note % 12)); }

}  // namespace

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

void SoloPlayer::reset(uint32_t seed) {
  const SoloHarmony harmony = harmony_;
  *this = SoloPlayer{};
  // Spread the seed: callers pass counters, and close xorshift states start alike.
  seed = (seed ^ (seed >> 16)) * 0x45d9f3bu;
  seed = (seed ^ (seed >> 16)) * 0x45d9f3bu;
  rng_ = (seed ^ (seed >> 16)) | 1u;
  set_harmony(harmony);
  guide_due_ = false;
}

uint32_t SoloPlayer::random() {
  rng_ ^= rng_ << 13;
  rng_ ^= rng_ >> 17;
  rng_ ^= rng_ << 5;
  return rng_;
}

void SoloPlayer::set_harmony(const SoloHarmony& harmony) {
  if (harmony == harmony_ && chord_mask_) return;
  const uint16_t old_chord = chord_mask_;
  const uint8_t old_root = root_;
  harmony_ = harmony;

  const uint8_t chord_count = std::min<uint8_t>(harmony.chord_count, harmony.chord.size());
  const uint8_t scale_count = std::min<uint8_t>(harmony.scale_count, harmony.scale.size());
  chord_mask_ = scale_mask_ = 0;
  for (uint8_t i = 0; i < chord_count; ++i) chord_mask_ |= pitch_bit(harmony.chord[i]);
  for (uint8_t i = 0; i < scale_count; ++i) scale_mask_ |= pitch_bit(harmony.scale[i]);
  root_ = chord_count ? harmony.chord[0] % 12 : scale_count ? harmony.scale[0] % 12 : 0;
  // Without a chord, the scale's own tonic chord holds the line together.
  if (!chord_mask_) {
    for (uint8_t i = 0; i < scale_count && i < 5; i += 2) chord_mask_ |= pitch_bit(harmony.scale[i]);
  }

  for (int interval = 0; interval < 12; ++interval) {
    const uint16_t tone = pitch_bit(root_ + interval);
    if (!(chord_mask_ & tone) || (scale_mask_ & tone)) continue;
    const uint16_t replaced = pitch_bit(root_ + interval + kReplaces[interval] + 12);
    if (scale_count >= 7) scale_mask_ &= static_cast<uint16_t>(~replaced);
    scale_mask_ |= tone;
  }
  scale_mask_ |= chord_mask_;

  const auto has = [this](int interval) { return (chord_mask_ & pitch_bit(root_ + interval)) != 0; };
  const auto take = [this, &has](int interval) {
    if (has(interval)) guide_mask_ |= pitch_bit(root_ + interval);
  };
  guide_mask_ = 0;
  take(3); take(4); take(10); take(11);
  if (has(3) && has(6) && !has(10) && !has(11)) take(9);  // diminished seventh
  if (!guide_mask_) { take(5); take(2); }                 // suspended
  if (!guide_mask_) guide_mask_ = chord_mask_;

  // Blue notes belong to the key, not to the chord of the moment.
  const int tonic = scale_count ? harmony.scale[0] % 12 : root_;
  blue_mask_ = (pitch_bit(tonic + 3) | pitch_bit(tonic + 6) | pitch_bit(tonic + 10)) & ~scale_mask_;

  if (chord_mask_ == old_chord && root_ == old_root) return;
  run_size_ = run_pos_ = 0;
  motif_bar_ = 0xFF;
  guide_due_ = started_;
  // A long note that the new chord contradicts has to move, a passing note
  // that it adopts no longer does.
  unresolved_ = (unresolved_ || ringing_ > 0) && last_note_ >= 0 && !in_chord(last_note_);
}

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------

uint8_t SoloPlayer::grid_for(const SoloControl& control) const {
  switch (control.speed) {
    case app::SoloSpeed::kQuarter: return 24;
    case app::SoloSpeed::kEighth: return 12;
    case app::SoloSpeed::kTriplet: return 8;
    case app::SoloSpeed::kSixteenth: return 6;
    default: break;
  }
  static constexpr uint8_t kGrid[4] = {24, 12, 8, 6};
  static constexpr float kFrom[3] = {-0.55f, 0.30f, 0.65f};
  const float x = clamp_unit(control.x, -1.0f);
  uint8_t zone = 0;
  for (uint8_t i = 0; i < 3; ++i) {
    // The current zone holds on a little, so a stick resting on a border does
    // not flicker between two subdivisions.
    const float grip = !grid_ ? 0.0f : grid_ <= kGrid[i + 1] ? -0.05f : 0.05f;
    if (x >= kFrom[i] + grip) zone = i + 1;
  }
  // A blues shuffles: its eighths are the outer notes of triplets.
  if (control.style == Style::kBlues && zone == 1) zone = 2;
  return kGrid[zone];
}

uint16_t SoloPlayer::step_ticks(const SoloControl& control, uint16_t tick_in_bar) const {
  const uint8_t grid = tick_in_bar % kBeat == 0 || !grid_ ? grid_for(control) : grid_;
  return static_cast<uint16_t>(grid - tick_in_bar % grid);
}

// ---------------------------------------------------------------------------
// Phrase
// ---------------------------------------------------------------------------

void SoloPlayer::begin_bar(Style style) {
  notes_in_bar_ = 0;
  if (++bar_ >= phrase_.bars || style != phrase_.style) {
    compose_phrase(style);
    bar_ = 0;
  }
  if (phrase_.bar[bar_].role == Role::kState) motif_size_ = 0;
}

void SoloPlayer::compose_phrase(Style style) {
  const Taste& taste = taste_of(style);
  const uint8_t old_arc = phrase_.arc;
  const bool led_in = phrase_.bars && phrase_.pickup < kBar;
  phrase_ = Phrase{};
  phrase_.style = style;
  phrase_.bars = 4;
  phrase_.arc = static_cast<uint8_t>(roll(kArcs));
  if (phrase_.arc == old_arc) phrase_.arc = static_cast<uint8_t>((phrase_.arc + 1) % kArcs);
  motif_bar_ = 0xFF;

  const uint8_t groove = static_cast<uint8_t>(roll(kGrooves));
  const uint8_t other = static_cast<uint8_t>((groove + 1 + roll(kGrooves - 1)) % kGrooves);
  Bar& a = phrase_.bar[0];
  Bar& b = phrase_.bar[1];
  Bar& c = phrase_.bar[2];
  Bar& d = phrase_.bar[3];
  a.role = motif_size_ >= 3 && roll(100) < taste.recall ? Role::kVary : Role::kState;
  a.groove = b.groove = groove;
  c.groove = d.groove = other;
  b.role = Role::kRepeat;
  c.lift = 10;                    // the third bar is where a phrase goes somewhere
  d.lift = level_ > 30 ? -6 : 0;  // and the last one lets go

  int breath = kHalf;  // silence at the end of the phrase, ticks
  switch (style) {
    case Style::kBlues:
      // Call, the same call again, then the answer. Each leaves room.
      a.until = static_cast<uint8_t>(roll(2) ? 60 : 72);
      b.until = a.until;
      d.until = 48;
      d.role = roll(2) ? Role::kRepeat : Role::kFree;
      breath = kHalf + kBeat;
      break;
    case Style::kBebop:
      if (roll(3) == 0) {
        phrase_.bars = 2;
        b.role = Role::kFree;
      } else {
        c.role = roll(2) ? Role::kRepeat : Role::kFree;
        b.role = c.role == Role::kRepeat ? Role::kFree : Role::kRepeat;
      }
      if (!led_in && roll(3)) a.from = kBeat / 2;
      breath = roll(2) ? kBeat + kBeat / 2 : kHalf - 4;
      break;
    case Style::kFlow:
      c.role = roll(2) ? Role::kRepeat : Role::kFree;
      breath = kBeat;
      break;
    default:
      if (roll(3) == 0) std::swap(b.role, c.role);  // the answer waits a bar
      if (roll(2)) b.until = 84;
      breath = roll(3) ? kHalf - 4 : kHalf + kBeat - 4;
      break;
  }
  // A busy line takes shorter breaths, but it does breathe.
  if (level_ > 60) breath = breath * (140 - level_) / 80;
  Bar& ending = phrase_.bar[phrase_.bars - 1];
  ending.until = static_cast<uint8_t>(kBar - std::max(breath, 11));
  if (breath >= 36 && roll(5) < 2) phrase_.pickup = static_cast<uint8_t>(roll(2) ? 84 : 72);
}

bool SoloPlayer::sounds(uint8_t bar, uint16_t tick) const {
  if (bar >= phrase_.bars) return phrase_.pickup < kBar && tick == 0;
  const Bar& b = phrase_.bar[bar];
  if (tick < b.from) return false;
  if (tick >= b.until) return bar + 1 == phrase_.bars && tick >= phrase_.pickup;
  if (guide_due_ && strong(tick)) return true;
  const Groove& groove = kGroove[static_cast<size_t>(phrase_.style)][b.groove];
  const uint16_t slot = tick - tick % grid_;
  const uint8_t threshold = grid_ == 8 ? groove.triplet[slot / 8] : groove.straight[slot / 6];
  return threshold <= level_ + b.lift;
}

bool SoloPlayer::ends_phrase(uint8_t bar, uint16_t tick) const {
  if (bar + 1 != phrase_.bars) return false;
  for (uint16_t t = tick + grid_; t < phrase_.bar[bar].until; t += grid_) {
    if (sounds(bar, t)) return false;
  }
  return tick < phrase_.bar[bar].until;
}

int SoloPlayer::reach() const {
  return std::max<int>(grid_, phrase_.style == Style::kMelodic ? kBeat : 16);
}

int SoloPlayer::register_at(uint8_t bar, uint16_t tick) const {
  const int length = phrase_.bars * kBar;
  const int at = std::min(bar * kBar + tick, length - 1) * 4;
  const int8_t* arc = kArc[phrase_.arc] + at / length;
  const int height = arc[0] * (length - at % length) + arc[1] * (at % length);
  const int offset = height * taste_of(phrase_.style).arc / 100 / length;
  return std::clamp(static_cast<int>(register_q8_ >> 8) + offset, low_ + 2, high_ - 2);
}

int SoloPlayer::shift_in_scale(int note, int degrees) const {
  const int step = degrees < 0 ? -1 : 1;
  while (degrees != 0) {
    do note += step; while (!in_scale(note));
    degrees -= step;
  }
  return note;
}

// Finds the transposition at which the motif fits the harmony best: its
// anchors on chord tones, within reach and near the register.
void SoloPlayer::place_motif(uint8_t bar) {
  motif_bar_ = bar;
  motif_shift_ = 0;
  int best = kImpossible;
  const int home = register_at(bar, kHalf);
  const bool riff = phrase_.style == Style::kBlues;
  // The register may have moved a long way since: start from the right octave.
  int total = 0;
  for (uint8_t i = 0; i < motif_size_; ++i) total += motif_[i];
  const int away = home - total / motif_size_;
  int degrees = 0;
  for (int pc = 0; pc < 12; ++pc) degrees += in_scale(pc);
  const int octaves = (std::abs(away) + 5) / 12 * (away < 0 ? -degrees : degrees);
  for (int shift = octaves - 5; shift <= octaves + 5; ++shift) {
    int cost = roll(4);
    int sum = 0;
    for (uint8_t i = 0; i < motif_size_; ++i) {
      const int note = shift_in_scale(motif_[i], shift);
      sum += note;
      if ((motif_anchors_ >> i & 1) && !in_chord(note)) cost += 5;
    }
    cost += 2 * std::max(0, std::abs(sum / motif_size_ - home) - 3);
    if (last_note_ >= 0) cost += std::max(0, std::abs(shift_in_scale(motif_[0], shift) - last_note_) - 4);
    if ((shift == 0) != riff) cost += 4;
    if (cost < best) { best = cost; motif_shift_ = static_cast<int8_t>(shift); }
  }
}

int SoloPlayer::motif_pitch(uint8_t bar, uint8_t index) const {
  if (bar != motif_bar_ || index >= motif_size_) return -1;
  return std::max(0, shift_in_scale(motif_[index], motif_shift_));
}

// ---------------------------------------------------------------------------
// Line
// ---------------------------------------------------------------------------

// Plans the notes from `tick` to the next anchor.
void SoloPlayer::plan_run(uint16_t tick) {
  int notes = 1;
  uint8_t bar = bar_;
  uint8_t index = notes_in_bar_;  // of the anchor, in its bar
  uint16_t at = tick;
  run_gap_[0] = 0;
  while (!strong(at) && notes < kMaxRun) {
    uint8_t b = bar;
    uint16_t t = at;
    int gap = 0;
    do {
      gap += grid_;
      t += grid_;
      if (t >= kBar) { t -= kBar; ++b; }
    } while (gap < reach() && !sounds(b, t));
    if (gap > reach() || !sounds(b, t)) break;
    index = b == bar ? index + 1 : 0;
    bar = b;
    at = t;
    run_gap_[notes++] = static_cast<uint8_t>(gap);
  }
  if (bar < phrase_.bars && bar != motif_bar_ && motif_size_ &&
      (phrase_.bar[bar].role == Role::kRepeat || phrase_.bar[bar].role == Role::kVary)) {
    place_motif(bar);
  }
  const bool guide = guide_due_ && strong(at);
  const int target = choose_target(notes, bar, at, motif_pitch(bar, index), guide);
  draw_line(target, notes, tick, guide);
  run_size_ = static_cast<uint8_t>(notes);
  run_pos_ = 0;
  run_wait_ = 0;
}

int SoloPlayer::choose_target(int notes, uint8_t bar, uint16_t tick, int motif, bool guide) {
  const Taste& taste = taste_of(phrase_.style);
  const int home = register_at(bar, tick);
  const int from = last_note_ >= 0 ? last_note_ : home;
  if (from > home + taste.span) direction_ = -1;
  else if (from < home - taste.span) direction_ = 1;
  else if (roll(100) < taste.flip) direction_ = static_cast<int8_t>(-direction_);

  const int aim = motif >= 0 ? motif : from + direction_ * taste.drift * notes / 10;
  const bool resolving = unresolved_ && notes == 1;
  const bool ending = ends_phrase(bar, tick);
  const uint16_t tones = guide ? guide_mask_ : chord_mask_;

  int best = kImpossible;
  int target = from;
  // An octave each way always holds a chord tone. The line may start outside
  // the range when the range itself moved.
  for (int note = std::max(1, from - 12); note <= std::min(127, from + 12); ++note) {
    if (!(tones & pitch_bit(note))) continue;
    int cost = roll(5);
    const int distance = std::abs(note - from);
    if (guide || resolving) {
      cost += 10 * distance;
    } else {
      cost += (motif >= 0 ? 5 : 2) * std::abs(note - aim);
      cost += 3 * std::max(0, std::abs(note - home) - taste.span);
      if (notes == 1) cost += taste.leap[distance];
      else if (!distance) cost += 5;
    }
    if (ending) {
      const int interval = (note - root_ + 12) % 12;
      cost += interval == 0 || interval == 3 || interval == 4 ? 0 : interval == 7 ? 2 : 5;
    }
    if (note < low_ || note > high_) cost += 40 * std::max(low_ - note, note - high_);
    if (cost < best) { best = cost; target = note; }
  }
  return target;
}

// Fills run_ with the cheapest line of `notes` notes that ends on `target`: a
// shortest-path search over pitch and direction.
void SoloPlayer::draw_line(int target, int notes, uint16_t tick, bool guide) {
  const int end = notes - 1;
  run_[end] = static_cast<uint8_t>(target);
  if (notes == 1) return;

  const Taste& taste = taste_of(phrase_.style);
  const int from = last_note_ >= 0 ? last_note_ : target;
  const bool after_silence = since_onset_ > reach();
  const bool blues = phrase_.style == Style::kBlues;

  // The contour to follow: the motif, or a line to the target that swells
  // when there is more time than distance.
  std::array<int16_t, kMaxRun> contour{};
  std::array<uint16_t, kMaxRun> at{};
  const bool motif = !guide && motif_pitch(bar_, notes_in_bar_) >= 0;
  const bool arpeggio = !motif && roll(100) < taste.arpeggio;
  int start = from;
  if (after_silence) {  // a run-up, from the side the line comes from
    start = target + (from > target ? 2 : -2) * notes;
  }
  const int slack = notes - std::abs(target - start) * 7 / 12;
  const int swell = std::max(0, std::min(slack, 6)) * (arpeggio ? 2 : 1);
  const int home = register_at(bar_, tick);
  const int side = start > home + 2 ? -1 : start < home - 2 ? 1 : roll(2) ? 1 : -1;
  for (int i = 0; i < notes; ++i) {
    at[i] = i ? at[i - 1] + run_gap_[i] : tick;
    const int bump = side * swell * 2 * std::min(i + 1, end - i) / notes;
    const int pitch = motif && at[i] < kBar ? motif_pitch(bar_, static_cast<uint8_t>(notes_in_bar_ + i)) : -1;
    contour[i] = static_cast<int16_t>(pitch >= 0 ? pitch : start + (target - start) * (i + 1) / notes + bump);
  }

  // Notes decided beforehand: an enclosure goes around the target, scale step
  // above and semitone below, before landing on it.
  std::array<int16_t, kMaxRun> fixed{};
  fixed[end] = static_cast<int16_t>(target);
  int enclosed = end;
  if (!motif && notes >= 3 && roll(100) < taste.enclosure) {
    const int above = shift_in_scale(target, 1);
    const int below = target - 1;
    if (std::max(std::abs(above - from), std::abs(below - from)) <= 9 && above < 127 && below > 0) {
      const bool above_first = roll(3) != 0;
      enclosed = end - 2;
      fixed[enclosed] = static_cast<int16_t>(above_first ? above : below);
      fixed[enclosed + 1] = static_cast<int16_t>(above_first ? below : above);
    }
  }

  constexpr int kReach = 7;
  constexpr int kWidth = 12 + 2 * kReach + 1;
  const int bottom = std::max(1, std::min(from, target) - kReach);
  const int top = std::min({127, std::max(from, target) + kReach, bottom + kWidth - 1});
  const int width = top - bottom + 1;

  // cost[pitch][came from below]
  std::array<std::array<int16_t, 2>, kWidth> cost{};
  std::array<std::array<int16_t, 2>, kWidth> before;
  uint8_t back[kMaxRun][kWidth][2] = {};  // previous pitch << 1 | previous direction

  const auto node = [&](int i, int note) -> int {
    if (fixed[i]) return note == fixed[i] ? 0 : kImpossible;
    int c = roll(5) + taste.pull * (motif ? 2 : 1) * std::abs(note - contour[i]);
    if (!in_scale(note)) {
      if (blues && (blue_mask_ & pitch_bit(note))) c -= 5;
      else if (taste.chromatic != kNever) c += taste.chromatic;
      else return kImpossible;
    }
    if (!in_chord(note)) {
      if (arpeggio) c += 12;
      if (at[i] % kBeat == 0) c += taste.tension;
    }
    if (note < low_ || note > high_) c += 20 * std::max(low_ - note, note - high_);
    return c;
  };
  const auto move = [&](int i, int a, int b) -> int {  // to note i
    const int distance = std::abs(b - a);
    if (distance > 12) return kImpossible;
    int c = (arpeggio ? kArpeggioLeap : taste.leap)[distance];
    if (i == 0 && after_silence) return c / 2;
    if (i > enclosed) return 0;
    if (guide && i == end) c += 8 * std::max(0, distance - 2);  // slip into the new chord
    if (in_chord(a)) return c;
    // Passing notes move on by step; the ones outside the scale by semitone.
    if (distance == 0) return c + 25;
    if (!in_scale(a)) return c + (distance == 1 ? 0 : distance == 2 && blues ? 2 : 40);
    if (distance > 2 && shift_in_scale(a, b > a ? 1 : -1) != b) return c + 40;
    return c;
  };

  for (int i = 0; i < notes; ++i) {
    before = cost;
    for (int p = 0; p < width; ++p) {
      const int note = bottom + p;
      cost[p] = {kImpossible, kImpossible};
      const int here = node(i, note);
      if (here >= kImpossible) continue;
      if (i == 0) {
        if (last_note_ < 0) { cost[p] = {static_cast<int16_t>(here), static_cast<int16_t>(here)}; continue; }
        const int moved = move(0, from, note);
        if (moved < kImpossible) cost[p][note >= from] = static_cast<int16_t>(here + moved);
        continue;
      }
      for (int q = 0; q < width; ++q) {
        if (before[q][0] >= kImpossible && before[q][1] >= kImpossible) continue;
        const int moved = move(i, bottom + q, note);
        if (moved >= kImpossible) continue;
        for (int was_up = 0; was_up < 2; ++was_up) {
          if (before[q][was_up] >= kImpossible) continue;
          const int up = p == q ? was_up : p > q;
          const int total = before[q][was_up] + here + moved + (up != was_up ? taste.turn : 0);
          if (total < cost[p][up]) {
            cost[p][up] = static_cast<int16_t>(total);
            back[i][p][up] = static_cast<uint8_t>(q << 1 | was_up);
          }
        }
      }
    }
  }

  int p = target - bottom;
  int up = cost[p][1] < cost[p][0];
  if (cost[p][up] >= kImpossible) {  // no way through: the target is always reachable
    run_.fill(static_cast<uint8_t>(target));
    return;
  }
  for (int i = end; i > 0; --i) {
    const uint8_t previous = back[i][p][up];
    p = previous >> 1;
    up = previous & 1;
    run_[i - 1] = static_cast<uint8_t>(bottom + p);
  }
}

// ---------------------------------------------------------------------------
// Playing
// ---------------------------------------------------------------------------

SoloStep SoloPlayer::next(const SoloControl& control, uint16_t tick_in_bar) {
  const uint16_t tick = tick_in_bar % kBar;
  const uint8_t len = static_cast<uint8_t>(step_ticks(control, tick));
  const Style style = known(control.style);
  const Taste& taste = taste_of(style);
  const bool opening = !started_;
  if (!opening && tick != next_tick_) {  // the caller took its own time
    const int late = (tick + kBar - next_tick_) % kBar;
    ringing_ = std::max(0, ringing_ - late);
    run_wait_ = static_cast<int16_t>(run_wait_ - late);
    since_onset_ = static_cast<uint16_t>(std::min(since_onset_ + late, 0xFFF));
  }

  if (opening || tick % kBeat == 0) {
    const uint8_t grid = grid_for(control);
    if (grid != grid_) run_size_ = run_pos_ = 0;
    grid_ = grid;
    const float busy = (clamp_unit(control.x, -1.0f) + 1.0f) / 2.0f;
    level_ = static_cast<uint8_t>(taste.level_left + busy * (taste.level_right - taste.level_left));
  }

  const int center = std::min<int>(control.center, 127);
  low_ = static_cast<int16_t>(std::max(1, center - 24));
  high_ = static_cast<int16_t>(std::min(127, center + 24));
  const int32_t home = (center << 8) + static_cast<int32_t>(clamp_unit(control.y, -1.0f) * 18 * 256);
  if (opening) register_q8_ = center << 8;
  register_q8_ += std::clamp<int32_t>(home - register_q8_, -64 * len, 64 * len);  // six semitones per beat

  if (opening || tick <= last_tick_) begin_bar(style);
  if (opening && tick >= kHalf) {
    // Too late in the bar to state anything: lead into the next one.
    phrase_.bars = 1;
    phrase_.bar[0] = Bar{};
    phrase_.pickup = kBar - kBeat;
  }
  started_ = true;
  last_tick_ = tick;
  next_tick_ = static_cast<uint16_t>((tick + len) % kBar);

  // The first step off the grid only waits for it. A caller that keeps
  // stepping off the grid still gets its notes.
  const bool wait = tick % grid_ != 0 && !off_grid_;
  off_grid_ = tick % grid_ != 0;

  const bool first = last_note_ < 0;
  const bool planned = run_pos_ < run_size_;
  if (scale_mask_ && !wait &&
      (planned ? run_wait_ <= 0 : unresolved_ || first || sounds(bar_, tick))) {
    if (!planned) plan_run(tick);
    return play(control, tick, len);
  }
  push_trail(ringing_ > 0 ? static_cast<uint8_t>(last_note_) : 0);
  ringing_ = std::max(0, ringing_ - len);
  run_wait_ = static_cast<int16_t>(run_wait_ - len);
  since_onset_ = static_cast<uint16_t>(std::min(since_onset_ + len, 0xFFF));
  return {};
}

SoloStep SoloPlayer::play(const SoloControl& control, uint16_t tick, uint8_t len) {
  const uint8_t note = run_[run_pos_++];
  const bool anchor = run_pos_ == run_size_;
  if (phrase_.bar[bar_].role == Role::kState && motif_size_ < kMaxMotif) {
    if (!motif_size_) motif_anchors_ = 0;
    if (anchor) motif_anchors_ |= static_cast<uint16_t>(1u << motif_size_);
    motif_[motif_size_++] = note;
  }
  ++notes_in_bar_;
  last_note_ = note;
  unresolved_ = !in_chord(note);
  if (strong(tick)) guide_due_ = false;

  SoloStep step;
  step.rest = false;
  step.note = note;
  step.velocity = velocity_for(control, tick);
  step.gate_percent = gate_for(tick, len);
  ringing_ = std::max(0, len * step.gate_percent / 100 - len);
  run_wait_ = static_cast<int16_t>((run_pos_ < run_size_ ? run_gap_[run_pos_] : 0) - len);
  since_onset_ = len;
  push_trail(note);
  return step;
}

SoloStep SoloPlayer::finish(const SoloControl& control) {
  if (!unresolved_ || !scale_mask_) return {};
  run_[0] = static_cast<uint8_t>(choose_target(1, bar_, last_tick_, -1, false));
  run_pos_ = 0;
  run_size_ = 1;
  return play(control, next_tick_, static_cast<uint8_t>(step_ticks(control)));
}

uint16_t SoloPlayer::gate_for(uint16_t tick, uint8_t len) const {
  const Taste& taste = taste_of(phrase_.style);
  int free = len;  // ticks to the next note
  if (run_pos_ < run_size_) {
    free = run_gap_[run_pos_];
    if (run_[run_pos_] == last_note_) return static_cast<uint16_t>(free * 80 / len);
  } else {
    uint16_t t = tick + len;
    uint8_t bar = bar_;
    if (t >= kBar) { t -= kBar; ++bar; }
    while (free < kBar && !sounds(bar, t)) {
      free += grid_;
      t += grid_;
      if (t >= kBar) { t -= kBar; ++bar; }
    }
  }
  if (free <= reach()) return static_cast<uint16_t>(free * taste.legato / len);
  const int longest = ends_phrase(bar_, tick) ? taste.final_hold : taste.hold;
  return static_cast<uint16_t>(std::min(free * 95 / 100, std::max<int>(longest, len * 3 / 4)) * 100 / len);
}

uint8_t SoloPlayer::velocity_for(const SoloControl& control, uint16_t tick) {
  const float intensity = clamp_unit(control.intensity, 0.0f);
  const bool cut_off = run_pos_ >= run_size_ && !strong(tick);  // the last note before a silence
  int accent = strong(tick) ? 100 : tick % kBeat == 0 ? 92 : cut_off ? 98 : 85;
  if (phrase_.style == Style::kBebop && tick % kBeat != 0) accent += 6;  // the off-beats swing
  if (unresolved_ && !in_scale(last_note_)) accent -= 8;                // leans into the next one
  accent += std::clamp(last_note_ - static_cast<int>(register_q8_ >> 8), -6, 6);
  accent += roll(5) - 2;
  const int loudest = std::min<int>(control.velocity, 127);
  const int loudness = static_cast<int>(static_cast<float>(loudest) * (0.4f + 0.6f * intensity));
  return static_cast<uint8_t>(std::clamp(loudness * accent / 100, 1, 127));
}

}  // namespace engine
