#include "app/morph.h"

#include "engine/music_theory.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace app::harmony {
namespace {

enum class Third : uint8_t { kMajor, kMinor, kDiminished };

bool is(const char* a, const char* b) { return std::strcmp(a, b) == 0; }

uint16_t scale_mask(const Settings& s, const char* scale) {
  const int8_t* steps = nullptr;
  size_t count = 0;
  engine::scale_steps_for_name(scale ? scale : s.scale, &steps, &count);
  const int key = engine::key_offset_from_str(s.key);
  uint16_t mask = 0;
  for (size_t i = 0; i < count; ++i) mask |= static_cast<uint16_t>(1u << ((key + steps[i]) % 12));
  return mask;
}

uint16_t chord_mask(engine::Engine& engine, int root, const char* quality) {
  uint16_t mask = 0;
  if (const auto* chord = engine::chord_for_quality(engine, quality))
    for (int8_t interval : chord->intervals) mask |= static_cast<uint16_t>(1u << ((root + interval) % 12));
  return mask;
}

uint8_t count_bits(uint16_t mask) {
  uint8_t n = 0;
  for (; mask; mask &= static_cast<uint16_t>(mask - 1)) ++n;
  return n;
}

bool scale_has(uint16_t scale, int root, int interval) { return (scale >> ((root + interval) % 12) & 1u) != 0; }

Third third_of(const engine::ProgressionStep& step, int root, uint16_t scale) {
  if (engine::quality_is_dim(step.chord_quality)) return Third::kDiminished;
  if (engine::quality_is_minor(step.chord_quality)) return Third::kMinor;
  if (std::strncmp(step.chord_quality.c_str(), "sus", 3) != 0) return Third::kMajor;
  // A suspended chord has no third of its own: take the scale's.
  if (scale_has(scale, root, 4)) return Third::kMajor;
  return scale_has(scale, root, 7) ? Third::kMinor : Third::kDiminished;
}

}  // namespace

const char* morph_quality(const Settings& s, engine::Engine& engine,
                          const engine::ProgressionStep& step, uint8_t direction, const char* scale_name) {
  const char* base = step.chord_quality.c_str();
  const int root = engine::progression_step_root_offset(s, step);
  const uint16_t scale = scale_mask(s, scale_name);
  const auto in_scale = [&](int interval) { return scale_has(scale, root, interval); };
  const Third third = third_of(step, root, scale);
  const bool major = third == Third::kMajor, minor = third == Third::kMinor;
  const bool sixth = is(base, "maj6") || is(base, "min6");
  const bool ninth = std::strstr(base, "9") && !is(base, "add9");
  const bool extended = !is(base, "add9") && std::strpbrk(base, "713") && !sixth;
  const bool seventh = extended || ninth;
  // Which seventh a major chord takes: its own, or the one in the scale.
  const bool dominant = std::strncmp(base, "dom", 3) == 0 || (!seventh && !in_scale(11));

  // First choice first; a candidate is passed over when it is the written
  // chord itself or brings in more than one note from outside the scale.
  const uint16_t own = chord_mask(engine, root, base);
  const auto pick = [&](std::initializer_list<const char*> candidates) {
    const char* best = base;
    uint8_t best_foreign = 0xFF;
    for (const char* q : candidates) {
      if (is(q, base)) continue;
      const uint8_t foreign = count_bits(chord_mask(engine, root, q) & static_cast<uint16_t>(~(scale | own)));
      if (foreign <= 1) return q;
      if (foreign < best_foreign) { best = q; best_foreign = foreign; }
    }
    return best;
  };

  switch (direction % 8) {
    case 0:  // E: suspended
      return third == Third::kDiminished ? pick({"sus4", "aug"}) : pick({"sus4", "sus2"});
    case 1:  // NE: the ninth, or one step richer when it is already there
      if (major && dominant) return seventh ? pick({"dom13", "dom9"}) : pick({"dom9", "dom13"});
      if (major) return seventh ? pick({"maj13", "maj9"}) : pick({"maj9", "maj13"});
      if (minor) return seventh ? pick({"min11", "min9"}) : pick({"min9", "min7"});
      return pick({"min7", "half-dim7", "dim7"});
    case 2:  // N: the seventh
      if (major) return dominant ? pick({"dom7", "dom9"}) : pick({"maj7", "maj9"});
      // A minor tonic whose scale has the leading note, as in harmonic minor.
      if (minor && in_scale(3) && in_scale(11) && !in_scale(10)) return pick({"min-maj7", "min7"});
      if (minor) return pick({"min7", "min9"});
      return in_scale(10) ? pick({"half-dim7", "dim7"}) : pick({"dim7", "half-dim7"});
    case 3:  // NW: colour without the seventh
      if (major) return seventh ? (dominant ? pick({"aug", "add9"}) : pick({"add9", "maj"})) : pick({"add9", "aug"});
      if (minor) return seventh ? pick({"min"}) : pick({"min11", "min9"});
      return pick({"aug", "min"});
    case 4:  // W: the sixth
      if (major) return pick({"maj6", "maj"});
      if (minor) return pick({"min6", "min"});
      return pick({"dim7", "half-dim7"});
    case 5:  // SW: diminished
      if (third == Third::kDiminished) return pick({"dim7", "dim", "half-dim7"});
      if (seventh) return minor ? pick({"half-dim7", "dim7"}) : pick({"dim7", "dim"});
      return pick({"dim", "dim7"});
    case 6:  // S: major <-> minor, keeping the extension
      if (is(base, "aug")) return "maj";
      if (major) return sixth ? "min6" : ninth ? "min9" : seventh ? "min7" : "min";
      if (minor) return sixth ? "maj6" : ninth || is(base, "min11") ? "dom9" : seventh ? "dom7" : "maj";
      return seventh ? "min7" : "min";
    default:  // SE: suspended the other way
      if (third == Third::kDiminished) return pick({"sus4", "aug"});
      return is(base, "sus2") ? pick({major ? "add9" : "min7"}) : pick({"sus2", "sus4"});
  }
}

uint8_t quality_tension(const Settings& s, engine::Engine& engine, const engine::ProgressionStep& step,
                        const char* quality, const char* scale_name) {
  enum Kind : uint8_t { kMaj, kDom, kMin, kSus, kDim, kAug };
  struct Entry { const char* quality; Kind kind; uint8_t richness; };
  static constexpr Entry kQualities[] = {
      {"maj", kMaj, 0}, {"maj6", kMaj, 1}, {"maj7", kMaj, 2}, {"add9", kMaj, 3}, {"maj9", kMaj, 4}, {"maj13", kMaj, 5},
      {"dom7", kDom, 1}, {"dom9", kDom, 2}, {"dom13", kDom, 3},
      {"min", kMin, 0}, {"min7", kMin, 1}, {"min9", kMin, 2}, {"min11", kMin, 3}, {"min6", kMin, 4}, {"min-maj7", kMin, 6},
      {"sus4", kSus, 0}, {"sus2", kSus, 1},
      {"dim", kDim, 0}, {"half-dim7", kDim, 1}, {"dim7", kDim, 2}, {"aug", kAug, 0}};
  // How far each kind of chord is from what the ear expects on a chord that is
  // major, dominant, minor or diminished.
  static constexpr uint8_t kDistance[4][6] = {
      //            maj dom min sus dim aug
      /* major */    {0, 45, 55, 30, 80, 70},
      /* dominant */ {10, 0, 45, 25, 65, 50},
      /* minor */    {55, 45, 0, 25, 50, 75},
      /* dim */      {70, 60, 20, 55, 0, 75}};

  const int root = engine::progression_step_root_offset(s, step);
  const uint16_t scale = scale_mask(s, scale_name);
  const Third third = third_of(step, root, scale);
  const char* base = step.chord_quality.c_str();
  const bool leading = is(base, "maj7") || is(base, "maj9") || is(base, "maj13");
  const bool dominant = third == Third::kMajor &&
                        (std::strncmp(base, "dom", 3) == 0 || (!leading && !scale_has(scale, root, 11)));
  const uint8_t function = dominant ? 1 : third == Third::kMajor ? 0 : third == Third::kMinor ? 2 : 3;

  const uint16_t mask = chord_mask(engine, root, quality);
  const uint8_t foreign = count_bits(mask & static_cast<uint16_t>(~(scale | chord_mask(engine, root, base))));
  for (const auto& q : kQualities) {
    if (!is(q.quality, quality)) continue;
    int tension = kDistance[function][q.kind] + 8 * foreign + q.richness;
    // On a dominant the major seventh takes away what makes it lead home.
    if (dominant && q.kind == kMaj && scale_has(mask, root, 11)) tension += 25;
    return static_cast<uint8_t>(tension);
  }
  return 0xFF;
}

const char* quality_label(const char* quality) {
  struct Entry { const char* quality; const char* label; };
  static constexpr Entry kLabels[] = {
      {"min7", "m7"}, {"dom7", "7"}, {"half-dim7", "m7b5"}, {"min-maj7", "mMaj7"}, {"maj6", "6"}, {"min6", "m6"},
      {"min9", "m9"}, {"dom9", "9"}, {"min11", "m11"}, {"dom13", "13"}};
  if (!quality || !quality[0]) return "--";
  for (const auto& e : kLabels) if (is(e.quality, quality)) return e.label;
  return quality;
}

void chord_label(const Settings& s, const engine::ProgressionStep& step,
                 const char* quality, char* out, size_t out_len) {
  const char* root = engine::key_str_from_offset(engine::progression_step_root_offset(s, step));
  const char* suffix = is(quality, "maj") ? "" : is(quality, "min") ? "m" : quality_label(quality);
  std::snprintf(out, out_len, "%s%s", root, suffix);
}

}  // namespace app::harmony
