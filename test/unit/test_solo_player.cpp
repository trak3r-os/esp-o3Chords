// Tests: SoloPlayer, the improviser behind the Solo preset.
//
// Its lines are random by design, so most of these check musical properties
// over many seeds, every style and a moving stick, instead of fixed notes.
#include "../framework.h"
#include "engine/solo_player.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

using namespace engine;
using app::SoloSpeed;
using app::SoloStyle;

namespace {

constexpr SoloStyle kStyles[] = {SoloStyle::kMelodic, SoloStyle::kBlues, SoloStyle::kBebop, SoloStyle::kFlow};
constexpr int kSeeds = 16;

SoloHarmony harmony(std::initializer_list<int> chord, std::initializer_list<int> scale = {0, 2, 4, 5, 7, 9, 11}) {
  SoloHarmony h;
  for (int pc : chord) h.chord[h.chord_count++] = static_cast<uint8_t>(pc);
  for (int pc : scale) h.scale[h.scale_count++] = static_cast<uint8_t>(pc);
  return h;
}

const SoloHarmony kDm7 = harmony({2, 5, 9, 0});
const SoloHarmony kG7 = harmony({7, 11, 2, 5});
const SoloHarmony kCmaj7 = harmony({0, 4, 7, 11});
const SoloHarmony kC = harmony({0, 4, 7});
const SoloHarmony kG = harmony({7, 11, 2});
const SoloHarmony kAm = harmony({9, 0, 4});
const SoloHarmony kF = harmony({5, 9, 0});
const SoloHarmony kChanges[] = {kDm7, kG7, kCmaj7, kCmaj7, kC, kG, kAm, kF};

bool holds(const std::array<uint8_t, 8>& set, uint8_t count, int note) {
  return std::find(set.begin(), set.begin() + count, note % 12) != set.begin() + count;
}
bool chord_tone(const SoloHarmony& h, int note) { return holds(h.chord, h.chord_count, note); }
bool scale_tone(const SoloHarmony& h, int note) {
  return std::find(h.scale.begin(), h.scale.begin() + h.scale_count, note % 12) != h.scale.begin() + h.scale_count;
}
bool guide_tone(const SoloHarmony& h, int note) {
  const int interval = (note - h.chord[0] + 120) % 12;
  return chord_tone(h, note) && (interval == 3 || interval == 4 || interval == 10 || interval == 11);
}

SoloControl control(SoloStyle style, float x = 0.0f, float y = 0.0f, SoloSpeed speed = SoloSpeed::kStick) {
  SoloControl c;
  c.active = true;
  c.style = style;
  c.speed = speed;
  c.x = x;
  c.y = y;
  c.intensity = 0.8f;
  return c;
}

struct Note {
  int at = 0;  // ticks from the start
  int note = 0;
  int velocity = 0;
  int length = 0;
  int step = 0;
  SoloHarmony harmony;  // it was played over
  bool settled = false;  // a chord tone, or adopted by a chord that came before the next note
  int tick() const { return at % 96; }
};

// Plays `bars` bars; `stage` may change the control and the harmony before
// every step.
template <typename Stage>
std::vector<Note> perform(uint32_t seed, int bars, SoloControl c, Stage stage, int start = 0) {
  SoloPlayer solo;
  SoloHarmony h = kChanges[0];
  solo.set_harmony(h);
  solo.reset(seed);
  std::vector<Note> line;
  for (int at = start; at < bars * 96;) {
    stage(at, c, h);
    solo.set_harmony(h);
    const int len = solo.step_ticks(c, static_cast<uint16_t>(at % 96));
    if (!line.empty()) line.back().settled |= chord_tone(h, line.back().note);
    const SoloStep s = solo.next(c, static_cast<uint16_t>(at % 96));
    if (!s.rest) line.push_back({at, s.note, s.velocity, len * s.gate_percent / 100, len, h, chord_tone(h, s.note)});
    at += len;
  }
  return line;
}

// One chord per bar, stick still.
std::vector<Note> solo_over_changes(uint32_t seed, int bars, const SoloControl& c) {
  return perform(seed, bars, c, [](int at, SoloControl&, SoloHarmony& h) { h = kChanges[at / 96 % 8]; });
}

// A restless player: the stick wanders and jumps, chords come at any time.
struct Restless {
  uint32_t state;
  bool switch_speed = true;
  uint32_t random() { state = state * 1664525u + 1013904223u; return state >> 8; }
  void operator()(int, SoloControl& c, SoloHarmony& h) {
    if (random() % 5 == 0) c.x = static_cast<float>(random() % 201) / 100.0f - 1.0f;
    if (random() % 7 == 0) c.y = static_cast<float>(random() % 201) / 100.0f - 1.0f;
    if (random() % 9 == 0) c.intensity = static_cast<float>(random() % 101) / 100.0f;
    if (random() % 13 == 0) h = kChanges[random() % 8];
    if (switch_speed && random() % 40 == 0) c.speed = static_cast<SoloSpeed>(random() % 5);
  }
};

struct Tally {
  int hits = 0, total = 0;
  void add(bool hit) { hits += hit; ++total; }
  double share() const { return total ? static_cast<double>(hits) / total : 0.0; }
};

}  // namespace

// ---------------------------------------------------------------------------
// Harmony
// ---------------------------------------------------------------------------

static void test_strong_beats_are_chord_tones() {
  for (SoloStyle style : kStyles) {
    Tally strong, beats;
    for (float x : {-0.8f, 0.0f, 0.45f, 1.0f}) {
      for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        for (const Note& n : solo_over_changes(seed, 8, control(style, x))) {
          if (n.tick() % 48 == 0) strong.add(chord_tone(n.harmony, n.note));
          if (n.tick() % 24 == 0) beats.add(chord_tone(n.harmony, n.note));
        }
      }
    }
    ASSERT_GT(strong.total, 700);
    ASSERT_EQ(strong.hits, strong.total);
    ASSERT_GT(beats.share(), 0.8);
  }
}

static void test_passing_notes_always_resolve() {
  for (SoloStyle style : kStyles) {
    Tally by_step;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      const std::vector<Note> line = perform(seed, 16, control(style), Restless{seed});
      for (size_t i = 0; i + 1 < line.size(); ++i) {
        if (line[i].settled) continue;
        // Something follows at once: the next step, a swung eighth, a sung beat.
        ASSERT_LE(line[i + 1].at - line[i].at, std::max(style == SoloStyle::kMelodic ? 24 : 16, line[i].step));
        if (line[i].harmony == line[i + 1].harmony) by_step.add(std::abs(line[i + 1].note - line[i].note) <= 2);
      }
    }
    ASSERT_GT(by_step.total, 150);
    // The exceptions are bebop's enclosures.
    ASSERT_GT(by_step.share(), style == SoloStyle::kBebop ? 0.85 : 0.97);
  }
}

static void test_phrases_end_on_chord_tones() {
  for (SoloStyle style : kStyles) {
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      const std::vector<Note> line = perform(seed, 16, control(style), Restless{seed * 7});
      for (size_t i = 0; i + 1 < line.size(); ++i) {
        if (line[i + 1].at - line[i].at > 24) ASSERT_TRUE(line[i].settled);
      }
    }
  }
}

static void test_a_chord_change_is_answered_with_its_guide_tone() {
  for (SoloStyle style : kStyles) {
    for (float x : {-0.8f, 0.0f, 0.45f, 1.0f}) {
      Tally close;
      for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        // The chord moves on every other half bar, a sixteenth late.
        const std::vector<Note> line = perform(seed, 16, control(style, x),
            [](int at, SoloControl&, SoloHarmony& h) { h = kChanges[(at + 90) / 144 % 4]; });
        SoloHarmony heard = line.front().harmony;
        for (size_t i = 1; i < line.size(); ++i) {
          if (line[i].tick() % 48 != 0 || line[i].harmony == heard) continue;
          heard = line[i].harmony;
          ASSERT_TRUE(guide_tone(heard, line[i].note));
          ASSERT_LE(std::abs(line[i].note - line[i - 1].note), 7);
          close.add(std::abs(line[i].note - line[i - 1].note) <= 3);
        }
      }
      ASSERT_GT(close.total, 100);
      ASSERT_GT(close.share(), 0.85);
    }
  }
}

static void test_a_ringing_note_gives_way_to_the_new_chord() {
  int moved = 0;
  for (uint32_t seed = 1; seed <= 200; ++seed) {
    SoloPlayer solo;
    solo.set_harmony(kC);
    solo.reset(seed);
    const SoloControl c = control(SoloStyle::kMelodic, -0.2f, 0.0f, SoloSpeed::kEighth);
    int ringing = 0;
    uint8_t held = 0;
    for (int at = 0; at < 8 * 96; at += 12) {
      const SoloStep s = solo.next(c, static_cast<uint16_t>(at % 96));
      ringing = s.rest ? ringing - 12 : 12 * s.gate_percent / 100 - 12;
      if (!s.rest) held = s.note;
      if (ringing < 12 || held % 12 != 0) continue;
      solo.set_harmony(kG);  // C against a G chord
      const SoloStep answer = solo.next(c, static_cast<uint16_t>((at + 12) % 96));
      ASSERT_FALSE(answer.rest);
      ASSERT_TRUE(chord_tone(kG, answer.note));
      ASSERT_LE(std::abs(answer.note - held), 2);
      ++moved;
      break;
    }
  }
  ASSERT_GT(moved, 50);
}

static void test_the_scale_bends_to_a_borrowed_chord() {
  // E7 in C major: the G gives way to its G#.
  const SoloHarmony e7 = harmony({4, 8, 11, 2});
  int sharp = 0;
  for (SoloStyle style : {SoloStyle::kMelodic, SoloStyle::kFlow}) {
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      for (const Note& n : perform(seed, 8, control(style), [&](int, SoloControl&, SoloHarmony& h) { h = e7; })) {
        ASSERT_NE(n.note % 12, 7);
        sharp += n.note % 12 == 8;
      }
    }
  }
  ASSERT_GT(sharp, 100);
}

// ---------------------------------------------------------------------------
// Line
// ---------------------------------------------------------------------------

static void test_no_leap_exceeds_an_octave() {
  for (SoloStyle style : kStyles) {
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      Restless stick{seed * 31};
      // The octave setting moves under the line as well.
      const std::vector<Note> line = perform(seed, 16, control(style), [&](int at, SoloControl& c, SoloHarmony& h) {
        stick(at, c, h);
        c.center = static_cast<uint8_t>(48 + 12 * (at / 200 % 5));
      });
      for (size_t i = 1; i < line.size(); ++i) ASSERT_LE(std::abs(line[i].note - line[i - 1].note), 12);
    }
  }
}

static void test_lines_move_mostly_by_step() {
  for (SoloStyle style : {SoloStyle::kMelodic, SoloStyle::kBlues, SoloStyle::kBebop}) {
    Tally steps;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      const std::vector<Note> line = solo_over_changes(seed, 16, control(style, 0.2f));
      for (size_t i = 1; i < line.size(); ++i) steps.add(std::abs(line[i].note - line[i - 1].note) <= 2);
    }
    ASSERT_GT(steps.share(), 0.6);
  }
}

static void test_y_steers_the_register() {
  for (SoloStyle style : kStyles) {
    double mean[3] = {};
    for (int side = 0; side < 3; ++side) {
      long sum = 0, count = 0;
      for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        for (const Note& n : solo_over_changes(seed, 12, control(style, 0.0f, static_cast<float>(side - 1)))) {
          ASSERT_GE(n.note, 72 - 26);
          ASSERT_LE(n.note, 72 + 26);
          if (n.at < 4 * 96) continue;
          sum += n.note;
          ++count;
        }
      }
      mean[side] = static_cast<double>(sum) / count;
    }
    ASSERT_NEAR(mean[1], 72.0, 4.0);
    ASSERT_NEAR(mean[0], 72.0 - 16.0, 4.0);
    ASSERT_NEAR(mean[2], 72.0 + 16.0, 4.0);
  }
}

static void test_y_is_followed_within_two_bars() {
  for (SoloStyle style : kStyles) {
    Tally arrived;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      const std::vector<Note> line = perform(seed, 9, control(style), [](int at, SoloControl& c, SoloHarmony& h) {
        h = kC;
        c.y = at < 4 * 96 ? -1.0f : 1.0f;
      });
      for (const Note& n : line) if (n.at >= 6 * 96 && n.at < 7 * 96) arrived.add(n.note >= 72 + 4);
    }
    ASSERT_GT(arrived.share(), 0.95);
  }
}

// ---------------------------------------------------------------------------
// Rhythm
// ---------------------------------------------------------------------------

static double notes_per_bar(const SoloControl& c) {
  size_t count = 0;
  for (uint32_t seed = 1; seed <= kSeeds; ++seed) count += solo_over_changes(seed, 16, c).size();
  return static_cast<double>(count) / (kSeeds * 16);
}

static void test_x_goes_from_sparse_to_busy() {
  for (SoloStyle style : kStyles) {
    for (SoloSpeed speed : {SoloSpeed::kStick, SoloSpeed::kQuarter, SoloSpeed::kEighth, SoloSpeed::kTriplet,
                            SoloSpeed::kSixteenth}) {
      double previous = 0.0;
      for (float x : {-1.0f, -0.4f, 0.2f, 1.0f}) {
        const double now = notes_per_bar(control(style, x, 0.0f, speed));
        ASSERT_GE(now, previous);
        previous = now;
      }
      const double left = notes_per_bar(control(style, -1.0f, 0.0f, speed));
      ASSERT_GT(left, 0.5);
      ASSERT_GT(previous, left * (speed == SoloSpeed::kQuarter ? 1.15 : 1.5));
    }
  }
}

static void test_x_picks_the_subdivision_when_speed_follows_the_stick() {
  SoloPlayer solo;
  solo.reset(1);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, -1.0f), 0), 24);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, 0.0f), 0), 12);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, 0.5f), 0), 8);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, 1.0f), 0), 6);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kBlues, 0.0f), 0), 8);  // it shuffles
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, 1.0f, 0.0f, SoloSpeed::kQuarter), 0), 24);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, -1.0f, 0.0f, SoloSpeed::kEighth), 0), 12);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, 1.0f, 0.0f, SoloSpeed::kTriplet), 0), 8);
  ASSERT_EQ(solo.step_ticks(control(SoloStyle::kMelodic, -1.0f, 0.0f, SoloSpeed::kSixteenth), 0), 6);
}

static void test_steps_stay_on_the_beat_whatever_the_stick_does() {
  for (int start : {0, 5, 23, 50, 91}) {
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
      SoloPlayer solo;
      SoloHarmony h = kC;
      SoloControl c = control(kStyles[seed % 4]);
      solo.set_harmony(h);
      solo.reset(seed);
      Restless stick{seed};
      int grid = 0;
      for (int at = start; at < 16 * 96;) {
        stick(at, c, h);
        solo.set_harmony(h);
        const int before = solo.step_ticks(c, static_cast<uint16_t>(at % 96));
        if (at != start) ASSERT_EQ(solo.step_ticks(c), before);
        solo.next(c, static_cast<uint16_t>(at % 96));
        // Asking after the step gives the same answer as asking before.
        ASSERT_EQ(solo.step_ticks(c, static_cast<uint16_t>(at % 96)), before);
        if (at % 24 == 0) grid = before;
        if (grid) ASSERT_EQ(before, grid);                       // one subdivision per beat
        ASSERT_LE(at % 24 + before, 24);                         // no step crosses a beat
        at += before;
      }
    }
  }
}

static void test_the_first_step_sounds_at_once() {
  for (SoloStyle style : kStyles) {
    for (float x : {-1.0f, 0.0f, 1.0f}) {
      for (int start : {0, 24, 48, 72}) {
        for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
          const std::vector<Note> line = perform(seed, 2, control(style, x), [](int, SoloControl&, SoloHarmony&) {}, start);
          ASSERT_FALSE(line.empty());
          ASSERT_EQ(line.front().at, start);
        }
      }
    }
  }
}

static int longest_silence(const std::vector<Note>& line) {
  int longest = 0;
  for (size_t i = 1; i < line.size(); ++i) {
    longest = std::max(longest, line[i].at - line[i - 1].at - std::min(line[i - 1].length, line[i].at - line[i - 1].at));
  }
  return longest;
}

static void test_phrases_breathe() {
  for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
    // Whatever the stick asks, eight bars never go by without a stop.
    for (SoloStyle style : kStyles) {
      for (float x : {0.0f, 1.0f}) {
        const std::vector<Note> line = solo_over_changes(seed, 8, control(style, x));
        int widest = 0;
        for (size_t i = 1; i < line.size(); ++i) widest = std::max(widest, line[i].at - line[i - 1].at);
        ASSERT_GE(widest, x > 0.5f ? 12 : 24);
      }
    }
    ASSERT_GE(longest_silence(solo_over_changes(seed, 8, control(SoloStyle::kBlues))), 16);
  }
}

// The motif of a phrase's first bar comes back in the next two.
static void test_motifs_return() {
  for (SoloStyle style : kStyles) {
    Tally rhythm, contour, moved;
    for (uint32_t seed = 1; seed <= 100; ++seed) {
      const std::vector<Note> line = perform(seed, 3, control(style), [](int at, SoloControl&, SoloHarmony& h) {
        h = at < 96 ? kC : at < 192 ? kF : kG;
      });
      std::vector<Note> bar[3];
      for (const Note& n : line) bar[n.at / 96].push_back(n);
      bool same_rhythm = false, same_contour = false, transposed = false;
      for (int b : {1, 2}) {
        const size_t common = std::min(bar[0].size(), bar[b].size());
        if (common < 3) continue;
        size_t onsets = 0, directions = 0;
        for (size_t i = 0; i < common; ++i) onsets += bar[0][i].tick() == bar[b][i].tick();
        for (size_t i = 1; i < common; ++i) {
          const int was = bar[0][i].note - bar[0][i - 1].note, is = bar[b][i].note - bar[b][i - 1].note;
          directions += (was > 0) == (is > 0) && (was < 0) == (is < 0);
        }
        same_rhythm |= onsets == common;
        if (directions + 1 >= (common - 1)) {
          same_contour = true;
          transposed |= bar[0][0].note != bar[b][0].note;
        }
      }
      rhythm.add(same_rhythm);
      contour.add(same_contour);
      if (same_contour) moved.add(transposed);
    }
    ASSERT_GT(rhythm.share(), 0.6);
    ASSERT_GT(contour.share(), 0.6);
    ASSERT_GT(moved.share(), 0.5);
  }
}

// ---------------------------------------------------------------------------
// Styles
// ---------------------------------------------------------------------------

struct Portrait {
  double notes, length, outside, blue, leaps, silence;
};

static Portrait portrait(SoloStyle style) {
  long notes = 0, length = 0, outside = 0, blue = 0, leaps = 0, silence = 0;
  for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
    const std::vector<Note> line = solo_over_changes(seed, 16, control(style));
    for (size_t i = 0; i < line.size(); ++i) {
      const Note& n = line[i];
      const int pc = n.note % 12;
      ++notes;
      length += n.length;
      outside += !scale_tone(n.harmony, n.note);
      blue += pc == 3 || pc == 6 || pc == 10;
      if (i) leaps += std::abs(n.note - line[i - 1].note) > 2;
      if (i) silence += std::max(0, n.at - line[i - 1].at - line[i - 1].length);
    }
  }
  const double n = static_cast<double>(notes);
  return {n / (kSeeds * 16), length / n, outside / n, blue / n, leaps / n, silence / (kSeeds * 16 * 96.0)};
}

static void test_the_styles_differ() {
  const Portrait melodic = portrait(SoloStyle::kMelodic), blues = portrait(SoloStyle::kBlues);
  const Portrait bebop = portrait(SoloStyle::kBebop), flow = portrait(SoloStyle::kFlow);

  // Melodic: long notes, nothing outside the scale.
  ASSERT_GT(melodic.length, 1.3 * blues.length);
  ASSERT_GT(melodic.length, 1.5 * bebop.length);
  ASSERT_EQ(melodic.outside, 0.0);
  // Blues: blue notes for colour, never the bulk of it; the most space.
  ASSERT_GT(blues.blue, 0.08);
  ASSERT_LT(blues.blue, 0.35);
  ASSERT_EQ(blues.outside, blues.blue);
  ASSERT_GT(blues.silence, 2 * melodic.silence);
  ASSERT_GT(blues.silence, 1.5 * bebop.silence);
  // Bebop: running eighths with chromatic notes that are not just the blue ones.
  ASSERT_GT(bebop.notes, 1.2 * melodic.notes);
  ASSERT_GT(bebop.outside, 0.04);
  ASSERT_GT(bebop.outside, bebop.blue);
  // Flow: the fullest stream, all in the scale, with the most arpeggio.
  ASSERT_GT(flow.notes, bebop.notes);
  ASSERT_LT(flow.silence, 0.05);
  ASSERT_EQ(flow.outside, 0.0);
  ASSERT_GT(flow.leaps, melodic.leaps);
}

// ---------------------------------------------------------------------------
// Dynamics
// ---------------------------------------------------------------------------

static void test_intensity_shapes_velocity_with_accents() {
  for (SoloStyle style : kStyles) {
    double mean[2] = {};
    for (int hard = 0; hard < 2; ++hard) {
      long on = 0, on_count = 0, off = 0, off_count = 0;
      for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        SoloControl c = control(style, 0.2f);
        c.intensity = static_cast<float>(hard);
        for (const Note& n : solo_over_changes(seed, 8, c)) {
          ASSERT_GE(n.velocity, 1);
          ASSERT_LE(n.velocity, 127);
          if (n.tick() % 48 == 0) { on += n.velocity; ++on_count; }
          else { off += n.velocity; ++off_count; }
        }
      }
      ASSERT_GT(on * off_count, off * on_count);
      mean[hard] = static_cast<double>(on + off) / (on_count + off_count);
    }
    ASSERT_GT(mean[1], 1.8 * mean[0]);
  }
  // The softest setting still sounds.
  SoloControl soft = control(SoloStyle::kBebop, 1.0f);
  soft.velocity = 1;
  soft.intensity = 0.0f;
  for (const Note& n : solo_over_changes(3, 8, soft)) ASSERT_GE(n.velocity, 1);
}

// ---------------------------------------------------------------------------
// Contract
// ---------------------------------------------------------------------------

static bool same_line(const std::vector<Note>& a, const std::vector<Note>& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const Note& x, const Note& y) {
    return x.at == y.at && x.note == y.note && x.velocity == y.velocity && x.length == y.length;
  });
}

static void test_the_same_seed_gives_the_same_line() {
  for (SoloStyle style : kStyles) {
    const std::vector<Note> once = perform(77, 16, control(style), Restless{5});
    ASSERT_TRUE(same_line(once, perform(77, 16, control(style), Restless{5})));
    ASSERT_FALSE(same_line(once, perform(78, 16, control(style), Restless{5})));
  }
  // reset() forgets whatever was played before.
  SoloPlayer used, fresh;
  const SoloControl c = control(SoloStyle::kBebop, 0.4f);
  used.set_harmony(kG7);
  used.reset(9);
  for (int i = 0; i < 50; ++i) used.next(c, static_cast<uint16_t>(i * 8 % 96));
  used.set_harmony(kC);
  used.reset(4);
  fresh.set_harmony(kC);
  fresh.reset(4);
  for (int i = 0; i < 200; ++i) {
    const SoloStep a = used.next(c, static_cast<uint16_t>(i * 8 % 96));
    const SoloStep b = fresh.next(c, static_cast<uint16_t>(i * 8 % 96));
    ASSERT_EQ(a.rest, b.rest);
    ASSERT_EQ(a.note, b.note);
    ASSERT_EQ(a.velocity, b.velocity);
    ASSERT_EQ(a.gate_percent, b.gate_percent);
  }
}

static void test_finish_lands_a_line_left_on_a_passing_note() {
  int landed = 0;
  for (SoloStyle style : kStyles) {
    for (uint32_t seed = 1; seed <= 100; ++seed) {
      SoloPlayer solo;
      solo.set_harmony(kC);
      solo.reset(seed);
      const SoloControl c = control(style, 0.2f);
      SoloStep last;
      for (int at = 0, left = static_cast<int>(seed % 40) + 3; left > 0; --left) {
        const int len = solo.step_ticks(c, static_cast<uint16_t>(at % 96));
        last = solo.next(c, static_cast<uint16_t>(at % 96));
        at += len;
      }
      const SoloStep end = solo.finish(c);
      if (last.rest) continue;
      ASSERT_EQ(end.rest, chord_tone(kC, last.note));
      if (end.rest) continue;
      ASSERT_TRUE(chord_tone(kC, end.note));
      ASSERT_LE(std::abs(end.note - last.note), 2);
      ASSERT_GE(end.velocity, 1);
      ASSERT_TRUE(solo.finish(c).rest);
      ++landed;
    }
  }
  ASSERT_GT(landed, 50);
}

static void test_odd_harmonies_and_inputs_are_safe() {
  SoloHarmony wild;
  wild.chord = {200, 13, 255, 7, 99, 3, 1, 250};
  wild.chord_count = 250;
  wild.scale_count = 99;
  const SoloHarmony odd[] = {
      SoloHarmony{},                                                 // nothing at all
      harmony({}, {0, 2, 4, 5, 7, 9, 11}),                           // no chord
      harmony({0, 4, 7}, {}),                                        // no scale
      harmony({}, {5}),
      harmony({6}, {}),
      harmony({0, 5, 7}),                                            // sus4
      harmony({0, 7}),                                               // power chord
      harmony({1, 5, 8}, {0, 2, 4, 7, 9}),                           // chord foreign to a pentatonic
      harmony({0, 3, 6, 9}, {0, 2, 3, 5, 6, 8, 9, 11}),              // diminished
      harmony({0, 4, 8}, {0, 2, 4, 6, 8, 10}),                       // whole tone
      harmony({0, 4, 7, 10, 2, 6, 9, 1}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}),
      wild,
  };
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  for (const SoloHarmony& h : odd) {
    for (SoloStyle style : {SoloStyle::kMelodic, SoloStyle::kBlues, SoloStyle::kBebop, SoloStyle::kFlow,
                            static_cast<SoloStyle>(200)}) {
      for (int center : {0, 72, 127, 255}) {
        for (float x : {-9.0f, 0.0f, 9.0f, nan}) {
          SoloPlayer solo;
          solo.set_harmony(h);
          solo.reset(static_cast<uint32_t>(center));
          SoloControl c = control(style, x, x);
          c.center = static_cast<uint8_t>(center);
          c.intensity = x;
          int sounded = 0, previous = -1;
          for (int at = 0; at < 3 * 96;) {
            const int len = solo.step_ticks(c, static_cast<uint16_t>(at % 96));
            ASSERT_GT(len, 0);
            const SoloStep s = solo.next(c, static_cast<uint16_t>(at % 96));
            at += len;
            if (s.rest) continue;
            ASSERT_LE(s.note, 127);
            ASSERT_GE(s.velocity, 1);
            ASSERT_GT(s.gate_percent, 0);
            if (previous >= 0) ASSERT_LE(std::abs(s.note - previous), 12);
            previous = s.note;
            ++sounded;
          }
          if (h.chord_count == 0 && h.scale_count == 0) ASSERT_EQ(sounded, 0);
          else ASSERT_GT(sounded, 1);
        }
      }
    }
  }
}

static void test_every_scale_size_keeps_the_rules() {
  const SoloHarmony scales[] = {
      harmony({0, 4, 7}, {0, 2, 4, 7, 9}),
      harmony({0, 3, 7}, {0, 3, 5, 7, 10}),
      harmony({0, 3, 7}, {0, 3, 5, 6, 7, 10}),
      harmony({0, 3, 7, 10}, {0, 2, 3, 5, 7, 8, 10}),
      harmony({0, 3, 6, 9}, {0, 2, 3, 5, 6, 8, 9, 11}),
      harmony({0, 4, 7}, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}),
  };
  for (const SoloHarmony& scale : scales) {
    for (SoloStyle style : kStyles) {
      for (uint32_t seed = 1; seed <= 10; ++seed) {
        const std::vector<Note> line =
            perform(seed, 8, control(style, 0.2f), [&](int, SoloControl&, SoloHarmony& h) { h = scale; });
        ASSERT_GT(line.size(), 20u);
        for (size_t i = 0; i < line.size(); ++i) {
          if (line[i].tick() % 48 == 0) ASSERT_TRUE(chord_tone(scale, line[i].note));
          if (style == SoloStyle::kMelodic || style == SoloStyle::kFlow) ASSERT_TRUE(scale_tone(scale, line[i].note));
          if (i && line[i].at - line[i - 1].at > 24) ASSERT_TRUE(chord_tone(scale, line[i - 1].note));
        }
      }
    }
  }
}

static void test_a_caller_off_the_grid_still_gets_notes() {
  SoloPlayer solo;
  solo.set_harmony(kC);
  solo.reset(1);
  const SoloControl c = control(SoloStyle::kBebop);
  int sounded = 0;
  for (int at = 7; at < 4 * 96; at += 12) sounded += !solo.next(c, static_cast<uint16_t>(at % 96)).rest;
  ASSERT_GT(sounded, 8);
}

static void test_trail_shows_notes_long_notes_and_rests() {
  SoloPlayer solo;
  solo.set_harmony(kC);
  solo.reset(2);
  ASSERT_EQ(solo.trail_size(), 0);
  const SoloControl c = control(SoloStyle::kMelodic, 0.0f, 0.0f, SoloSpeed::kEighth);
  std::vector<uint8_t> expected;
  int ringing = 0;
  uint8_t last = 0;
  for (int at = 0; at < 8 * 96; at += 12) {
    const SoloStep s = solo.next(c, static_cast<uint16_t>(at % 96));
    if (!s.rest) { last = s.note; ringing = 12 * s.gate_percent / 100; }
    expected.push_back(ringing > 0 ? last : 0);
    ringing -= 12;
  }
  ASSERT_EQ(solo.trail_size(), SoloPlayer::kTrail);
  for (uint8_t i = 0; i < SoloPlayer::kTrail; ++i) {
    ASSERT_EQ(solo.trail_at(i), expected[expected.size() - SoloPlayer::kTrail + i]);
  }
}

int main() {
  TEST_SUITE("SoloPlayer: harmony");
  RUN_TEST(test_strong_beats_are_chord_tones);
  RUN_TEST(test_passing_notes_always_resolve);
  RUN_TEST(test_phrases_end_on_chord_tones);
  RUN_TEST(test_a_chord_change_is_answered_with_its_guide_tone);
  RUN_TEST(test_a_ringing_note_gives_way_to_the_new_chord);
  RUN_TEST(test_the_scale_bends_to_a_borrowed_chord);
  TEST_SUITE("SoloPlayer: line");
  RUN_TEST(test_no_leap_exceeds_an_octave);
  RUN_TEST(test_lines_move_mostly_by_step);
  RUN_TEST(test_y_steers_the_register);
  RUN_TEST(test_y_is_followed_within_two_bars);
  TEST_SUITE("SoloPlayer: rhythm");
  RUN_TEST(test_x_goes_from_sparse_to_busy);
  RUN_TEST(test_x_picks_the_subdivision_when_speed_follows_the_stick);
  RUN_TEST(test_steps_stay_on_the_beat_whatever_the_stick_does);
  RUN_TEST(test_the_first_step_sounds_at_once);
  RUN_TEST(test_phrases_breathe);
  RUN_TEST(test_motifs_return);
  TEST_SUITE("SoloPlayer: styles and dynamics");
  RUN_TEST(test_the_styles_differ);
  RUN_TEST(test_intensity_shapes_velocity_with_accents);
  TEST_SUITE("SoloPlayer: contract");
  RUN_TEST(test_the_same_seed_gives_the_same_line);
  RUN_TEST(test_finish_lands_a_line_left_on_a_passing_note);
  RUN_TEST(test_odd_harmonies_and_inputs_are_safe);
  RUN_TEST(test_every_scale_size_keeps_the_rules);
  RUN_TEST(test_a_caller_off_the_grid_still_gets_notes);
  RUN_TEST(test_trail_shows_notes_long_notes_and_rests);
  test_print_result();
  return g_fail ? 1 : 0;
}
