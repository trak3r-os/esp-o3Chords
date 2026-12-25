#include "app/joy_live.h"

#include "app/morph.h"
#include "drivers/joystick_analog.h"
#include "engine/music_theory.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace app::live {
namespace {

int8_t pushed_direction(const JoystickState& js) {
  return js.physical_dir >= 0 ? js.physical_dir : js.keypad_dir;
}

PresetId preset(const InputContext& ctx) { return ctx.app_state.config().active_preset; }

void require_recentre(JoystickState& js) {
  if (pushed_direction(js) >= 0) js.recipe_neutral_required = true;
}

// How far past the engage point the stick is, 0..1. It lets go at about half
// the travel and need not touch the rail to count as fully pushed.
float push_amount(const InputContext& ctx) {
  constexpr float kFrom = 0.5f, kTo = 0.95f;
  return std::clamp((stick_deflection(ctx) - kFrom) / (kTo - kFrom), 0.0f, 1.0f);
}

// Follows the push up at once and down only after a moment. Letting go is a
// fall too: without the delay a latched pulse or solo would keep the loudness
// of the stick's last instant before the centre.
void follow_push_level(InputContext& ctx) {
  constexpr uint32_t kHoldMs = 150;
  auto& js = ctx.js;
  if (pushed_direction(js) < 0) return;
  const float level = js.physical_dir >= 0 ? push_amount(ctx) : 1.0f;  // a key press is a full push
  if (level >= js.push_level || ctx.t - js.push_level_ms > kHoldMs) {
    js.push_level = level;
    js.push_level_ms = ctx.t;
  }
}

// Everything outside the direction that shapes the chord Pulse repeats.
uint32_t harmony_fingerprint(InputContext& ctx, size_t step) {
  const auto& m = ctx.engine.modifier();
  uint32_t h = ctx.nav.settings_revision;
  h = h * 31u + static_cast<uint32_t>(step);
  h = h * 31u + static_cast<uint8_t>(m.octave_shift());
  h = h * 31u + m.inversion_override();
  return h * 31u + (m.manual_inversion() ? 1u : 0u);
}

}  // namespace

size_t current_step(const InputContext& ctx) {
  const size_t count = ctx.engine.progression().steps().size();
  const int degree = ctx.nav.active_degree;
  return degree >= 1 && static_cast<size_t>(degree) <= count ? static_cast<size_t>(degree - 1) : 0;
}

const char* melody_scale(const InputContext& ctx) {
  return progression_mode_melody_scale(static_cast<ProgressionMode>(ctx.app_state.config().scale));
}

const char* harmony_scale(const InputContext& ctx) {
  // The blues scale is for lines: it has no room for the chords' own thirds
  // and ninths.
  return ctx.app_state.config().scale == static_cast<uint8_t>(ProgressionMode::kBlues) ? "Mixolydian"
                                                                                        : melody_scale(ctx);
}

// -- Harp ----------------------------------------------------------------------

namespace {

constexpr float kRestRadius = 0.3f;     // the hand is off the strings inside this
// In axis units per ms: towards the centre faster than kReturnSpeed is the
// spring, not a thumb; slower than kStillSpeed is a stick that has arrived.
constexpr float kReturnSpeed = 4.0f, kStillSpeed = 0.5f;
constexpr uint32_t kReleasedMs = 40;    // still at the centre after springing back
constexpr uint32_t kLiftMs = 400;       // the same after moving there slowly

// The string at height `y`. Leaving the string under the stick takes a fifth
// of a string more than reaching it, so a stick resting on an edge is still.
int8_t string_at(float y, int count, int8_t cursor) {
  constexpr float kReach = 0.94f, kSlack = 0.2f;
  const float pos = std::clamp((y / kReach * 0.5f + 0.5f) * count, 0.0f, count - 0.001f);
  const int8_t index = static_cast<int8_t>(pos);
  if (cursor >= 0 && index > cursor && pos < cursor + 1 + kSlack) return cursor;
  if (cursor >= 0 && index < cursor && pos > cursor - kSlack) return cursor;
  return index;
}

void pluck_string(InputContext& ctx, const HarpStrings& strings, int index, uint8_t velocity, uint32_t gap,
                  NoteChannel channel) {
  constexpr uint32_t kMaxDelayMs = 150;
  auto& h = ctx.js.harp;
  const uint32_t ring = std::min<uint32_t>(ctx.app_state.settings().solo_note_length_ms * 4u, 60000u);
  // Strings of the previous pass may still be on their way: queue behind them
  // so a sweep always sounds in the order it was played.
  const int32_t behind = static_cast<int32_t>(h.next_pluck_ms - ctx.t);
  const uint32_t delay = std::min<uint32_t>(behind > 0 ? static_cast<uint32_t>(behind) : 0u, kMaxDelayMs);
  const uint8_t note = strings.notes[static_cast<size_t>(index)];
  ctx.engine.pluck(note, velocity, static_cast<uint16_t>(delay), static_cast<uint16_t>(ring),
                   notes_channel_for(ctx, channel));
  h.next_pluck_ms = ctx.t + delay + gap;
  h.ring_note[static_cast<size_t>(index)] = note;
  h.ring_until[static_cast<size_t>(index)] = ctx.t + delay + ring;
  ctx.js.last_note = note;
}

// Moves the hand to `target`, plucking every string on the way. A hand coming
// down on the strings starts from the middle, where the stick rests.
void move_hand(InputContext& ctx, const HarpStrings& strings, int target, uint8_t velocity, uint32_t elapsed_ms,
               NoteChannel channel) {
  constexpr uint32_t kMinGapMs = 4, kMaxGapMs = 14, kUnknownGapMs = 9;
  auto& h = ctx.js.harp;
  if (target == h.cursor) return;
  int from = h.cursor;
  const int middle_up = strings.count / 2, middle_down = (strings.count - 1) / 2;
  int step;
  if (from < 0) {
    step = target >= middle_up ? 1 : -1;
    from = step > 0 ? middle_up : middle_down;
  } else {
    step = target > from ? 1 : -1;
    from += step;
  }
  const uint32_t crossed = static_cast<uint32_t>(std::abs(target - from) + 1);
  const uint32_t gap = elapsed_ms ? std::clamp(elapsed_ms / crossed, kMinGapMs, kMaxGapMs) : kUnknownGapMs;
  for (int i = from;; i += step) {
    pluck_string(ctx, strings, i, velocity, gap, channel);
    if (i == target) break;
  }
  h.cursor = static_cast<int8_t>(target);
  h.active_ms = ctx.t;
  ctx.nav.dirty = true;
}

uint8_t harp_velocity(const InputContext& ctx, const NotesParams& p) {
  const auto& s = ctx.app_state.settings();
  if (p.velocity_mode != NoteVelocityMode::kByDistance) return s.solo_velocity;
  if (ctx.js.stick_speed < 0) return strike_velocity(ctx, p.velocity_curve);
  // Going round the rim the distance says nothing; the speed of the sweep does.
  float level = 0.3f + 0.7f * strike_strength(ctx.js.stick_speed);
  if (p.velocity_curve == 1) level *= level;
  else if (p.velocity_curve == 2) level = std::sqrt(level);
  return static_cast<uint8_t>(std::clamp((20.0f + level * 107.0f) * s.solo_velocity / 100.0f, 1.0f, 127.0f));
}

}  // namespace

HarpStrings harp_strings(InputContext& ctx, const NotesParams& p) {
  uint16_t mask = 0;
  const int key = engine::key_offset_from_str(ctx.app_state.settings().key);
  int root = key;
  const auto& steps = ctx.engine.progression().steps();
  if (p.source == NoteSource::kChordTones && !steps.empty()) {
    const auto step = ctx.engine.modifier().apply(steps[current_step(ctx)]);
    root = engine::progression_step_root_offset(ctx.app_state.settings(), step);
    if (const auto* chord = engine::chord_for_quality(ctx.engine, step.chord_quality))
      for (int8_t interval : chord->intervals) mask |= static_cast<uint16_t>(1u << ((root + interval) % 12));
  } else {
    const auto notes = notes_for_source(ctx, p.source, 4);
    if (p.source == NoteSource::kIntervals || p.source == NoteSource::kDegrees) root = notes[0] % 12;
    for (uint8_t note : notes) mask |= static_cast<uint16_t>(1u << (note % 12));
  }
  mask |= static_cast<uint16_t>(1u << root);

  int density = 0;
  for (uint16_t m = mask; m; m &= static_cast<uint16_t>(m - 1)) ++density;
  // The strings begin where the keypad's chords lie and reach three octaves
  // up, so a push from the middle always sounds above the chord. They stay
  // there when the chord changes: each string moves to the nearest note of the
  // new one. Scales, with more notes to the octave, start an octave higher to
  // cover the same middle.
  int note = 60 + key / 2 + (density >= 5 ? 12 : 0);
  note += 12 * (p.octave + ctx.js.note_octave + ctx.engine.modifier().octave_shift());
  while (note < 0) note += 12;

  HarpStrings out;
  const int top = note + 36;
  for (; note <= 120 && out.count < out.notes.size() && (note <= top || out.count < 10); ++note)
    if (mask >> (note % 12) & 1u) out.notes[out.count++] = static_cast<uint8_t>(note);
  return out;
}

// Letting go of the stick must not play the strum backwards. While it springs
// back the strings stay silent; if it then comes out on the other side it was
// a sweep across the middle after all, and everything skipped is played.
void harp_sweep(InputContext& ctx, const NotesParams& p) {
  auto& js = ctx.js;
  auto& h = js.harp;
  float x, y;
  stick_position(ctx, x, y);
  const bool resting = stick_deflection(ctx) < kRestRadius;
  if (h.wait_rest) {
    if (!resting) return;
    h.wait_rest = false;
  }
  // A key acting as the stick holds the hand where it strummed to; the stick
  // at rest must not pull it back over the strings.
  if (resting && (h.cursor < 0 || js.keypad_dir >= 0)) return;

  const bool springing = js.stick_speed >= 0 && js.stick_outward < -kReturnSpeed;
  if (h.cursor >= 0 && !h.returning && springing) {
    h.returning = true;
    h.through_rest = false;
    h.active_ms = ctx.t;
  }
  if (resting) {
    if ((h.returning && !h.through_rest) || js.stick_speed > kStillSpeed) h.active_ms = ctx.t;
    if (h.returning) h.through_rest = true;
    if (ctx.t - h.active_ms >= (h.returning ? kReleasedMs : kLiftMs)) {
      h.cursor = -1;
      h.returning = false;
      return;
    }
    if (h.returning) return;
  } else if (h.returning) {
    if (!h.through_rest && springing) return;
    if (h.through_rest) {
      const auto strings = harp_strings(ctx, p);
      const bool from_upper_half = h.cursor * 2 >= strings.count;
      if (std::fabs(y) < kRestRadius * 0.7f || from_upper_half == (y > 0)) h.cursor = -1;
    }
    h.returning = false;
  }

  const auto strings = harp_strings(ctx, p);
  if (!strings.count) return;
  if (h.cursor >= strings.count) h.cursor = static_cast<int8_t>(strings.count - 1);
  move_hand(ctx, strings, string_at(y, strings.count, h.cursor), harp_velocity(ctx, p), js.motion_elapsed, p.channel);
}

void harp_key(InputContext& ctx, const NotesParams& p, int8_t dir) {
  if (dir < 0) { ctx.js.harp.cursor = -1; return; }
  const auto strings = harp_strings(ctx, p);
  if (!strings.count) return;
  const int target = dir >= 1 && dir <= 3 ? strings.count - 1 : dir >= 5 ? 0 : strings.count / 2;
  move_hand(ctx, strings, target, ctx.app_state.settings().solo_velocity, 0, p.channel);
}

// -- Morph, Pulse, Solo ----------------------------------------------------------

int8_t direction_in_force(const InputContext& ctx) {
  const int8_t pushed = pushed_direction(ctx.js);
  if (ctx.js.recipe_neutral_required) return -1;
  if (pushed >= 0) return ctx.js.latch_cancelled ? -1 : pushed;
  return ctx.app_state.config().joy_families.chord.latch ? ctx.js.latched_dir : -1;
}

void direction_changed(InputContext& ctx, int8_t dir, int8_t prev) {
  auto& js = ctx.js;
  const auto& families = ctx.app_state.config().joy_families;
  const bool pushed_from_centre = dir >= 0 && prev < 0;
  if (pushed_from_centre) {
    js.push_level = 0.0f;
    // A flick is over before the stick shows its full distance: start from how
    // hard it was thrown.
    if (js.stick_speed >= 0) { js.push_level = strike_strength(js.stick_speed); js.push_level_ms = ctx.t; }
  }
  if (preset(ctx) == PresetId::kSolo) {
    // Latched, a push steers the running solo and a quick flick ends it.
    constexpr uint32_t kFlickMs = 250;
    if (pushed_from_centre) {
      js.solo_flick_stops = js.solo_running;
      js.solo_push_ms = ctx.t;
      js.solo_running = families.solo.latch;
    } else if (dir < 0 && js.solo_flick_stops && ctx.t - js.solo_push_ms < kFlickMs) {
      js.solo_running = false;
    }
    return;
  }
  if (dir < 0) js.latch_cancelled = false;
  else if (pushed_from_centre && families.chord.latch && dir == js.latched_dir) {
    js.latched_dir = -1;
    js.latch_cancelled = true;
  }
}

namespace {

void service_morph(InputContext& ctx) {
  auto& js = ctx.js;
  auto& modifier = ctx.engine.modifier();
  const auto& steps = ctx.engine.progression().steps();
  const int8_t dir = direction_in_force(ctx);
  if (dir >= 0 && !steps.empty()) {
    const char* quality = harmony::morph_quality(ctx.app_state.settings(), ctx.engine,
                                                 steps[current_step(ctx)], static_cast<uint8_t>(dir), harmony_scale(ctx));
    if (js.morph_applied && std::strcmp(modifier.quality_name(), quality) == 0) return;
    modifier.set_quality(quality);
    js.morph_applied = true;
  } else if (js.morph_applied) {
    modifier.reset_quality();
    js.morph_applied = false;
  } else {
    return;
  }
  if (ctx.engine.held_active()) ctx.engine.morph_held();
  ctx.nav.dirty = true;
}

void service_pulse(InputContext& ctx) {
  auto& js = ctx.js;
  const int8_t dir = direction_in_force(ctx);
  if (dir < 0) {
    if (js.pulse_running) { ctx.engine.pulse_stop(); ctx.nav.dirty = true; }
    js.pulse_running = false;
    return;
  }
  const size_t step = current_step(ctx);
  const uint32_t harmony = harmony_fingerprint(ctx, step);
  const float loudness = 0.5f + 0.5f * js.push_level;
  const auto velocity = static_cast<uint8_t>(
      std::clamp(std::lround(ctx.app_state.settings().velocity * loudness), 1L, 127L));
  if (js.pulse_running && ctx.engine.pulse_active() && ctx.engine.pulse_direction() == dir &&
      js.pulse_harmony == harmony && std::abs(js.pulse_velocity - velocity) < 3) return;
  ctx.engine.pulse_start(static_cast<uint8_t>(dir), step, velocity);
  js.pulse_running = true;
  js.pulse_harmony = harmony;
  js.pulse_velocity = velocity;
  ctx.nav.dirty = true;
}

void service_solo(InputContext& ctx, const SoloParams& p) {
  auto& js = ctx.js;
  const int8_t pushed = pushed_direction(js);
  if (!p.latch) js.solo_running = false;
  js.latch_active = js.solo_running;

  engine::SoloControl control;
  control.active = pushed >= 0 || js.solo_running;
  if (js.physical_dir >= 0 || js.keypad_dir < 0) {
    stick_position(ctx, control.x, control.y);
  } else {
    static constexpr float kX[8] = {1, 0.7f, 0, -0.7f, -1, -0.7f, 0, 0.7f};
    static constexpr float kY[8] = {0, 0.7f, 1, 0.7f, 0, -0.7f, -1, -0.7f};
    control.x = kX[js.keypad_dir];
    control.y = kY[js.keypad_dir];
  }
  const auto& s = ctx.app_state.settings();
  // The lightest push still has to be heard over the chord.
  control.intensity = 0.4f + 0.6f * std::clamp(js.push_level, 0.0f, 1.0f);
  control.style = p.style;
  control.speed = p.speed;
  control.velocity = s.solo_velocity;
  // The line lives above the chords. It may be led down among them, but not as
  // far up: an octave above its centre is where most sounds get thin.
  if (control.y > 0) control.y *= 0.7f;
  control.center = static_cast<uint8_t>(79 + 12 * std::clamp<int>(p.octave, -2, 2));
  if (control.active != ctx.engine.solo_active()) ctx.nav.dirty = true;
  ctx.engine.solo_update(control, solo_harmony(ctx));
}

}  // namespace

engine::SoloHarmony solo_harmony(InputContext& ctx) {
  engine::SoloHarmony out;
  const auto& s = ctx.app_state.settings();
  const int8_t* scale = nullptr;
  size_t scale_size = 0;
  engine::scale_steps_for_name(melody_scale(ctx), &scale, &scale_size);
  const int key = engine::key_offset_from_str(s.key);
  for (size_t i = 0; i < scale_size && out.scale_count < out.scale.size(); ++i)
    out.scale[out.scale_count++] = static_cast<uint8_t>((key + scale[i]) % 12);

  const auto& steps = ctx.engine.progression().steps();
  if (steps.empty()) return out;
  const auto step = ctx.engine.modifier().apply(steps[current_step(ctx)]);
  const int root = engine::progression_step_root_offset(s, step);
  out.chord[out.chord_count++] = static_cast<uint8_t>(root);
  if (const auto* chord = engine::chord_for_quality(ctx.engine, step.chord_quality)) {
    for (int8_t interval : chord->intervals) {
      const auto pc = static_cast<uint8_t>((root + interval) % 12);
      const auto end = out.chord.begin() + out.chord_count;
      if (out.chord_count < out.chord.size() && std::find(out.chord.begin(), end, pc) == end)
        out.chord[out.chord_count++] = pc;
    }
  }
  return out;
}

void service(InputContext& ctx) {
  auto& js = ctx.js;
  const auto id = preset(ctx);
  if (id == PresetId::kSolo) {
    follow_push_level(ctx);
    service_solo(ctx, ctx.app_state.config().joy_families.solo);
    return;
  }
  if (id != PresetId::kMorph && id != PresetId::kPulse) return;
  // Reading the latch here, not on the push, makes switching it on keep what
  // is being pushed and switching it off let go at once.
  if (!ctx.app_state.config().joy_families.chord.latch) js.latched_dir = -1;
  else if (pushed_direction(js) >= 0 && !js.latch_cancelled) js.latched_dir = pushed_direction(js);
  js.latch_active = js.latched_dir >= 0;
  if (id == PresetId::kMorph) { service_morph(ctx); return; }
  follow_push_level(ctx);
  service_pulse(ctx);
}

void before_chord(InputContext& ctx, size_t step_index) {
  if (preset(ctx) != PresetId::kMorph) return;
  const int8_t dir = direction_in_force(ctx);
  const auto& steps = ctx.engine.progression().steps();
  if (dir < 0 || step_index >= steps.size()) return;
  ctx.engine.modifier().set_quality(harmony::morph_quality(
      ctx.app_state.settings(), ctx.engine, steps[step_index], static_cast<uint8_t>(dir), harmony_scale(ctx)));
  ctx.js.morph_applied = true;
}

void stop(InputContext& ctx) {
  auto& js = ctx.js;
  js.latch_active = js.latch_cancelled = js.solo_running = js.solo_flick_stops = false;
  js.latched_dir = -1;
  if (js.pulse_running || ctx.engine.pulse_active()) ctx.engine.pulse_stop();
  js.pulse_running = false;
  if (ctx.engine.solo_active()) ctx.engine.solo_update({}, ctx.engine.solo().harmony());
  ctx.engine.invalidate_source(engine::Engine::kPluckSource);
  ctx.engine.invalidate_source(engine::Engine::kSoloSource);
  if (js.morph_applied) {
    ctx.engine.modifier().reset_quality();
    js.morph_applied = false;
    if (ctx.engine.held_active()) ctx.engine.morph_held();
  }
  js.harp = HarpState{};
  js.harp.wait_rest = stick_deflection(ctx) >= kRestRadius;
  js.push_level = 0.0f;
  require_recentre(js);
}

void clock_stopped(InputContext& ctx) {
  auto& js = ctx.js;
  const bool pulsing = js.pulse_running || ctx.engine.pulse_active();
  if (!pulsing && !ctx.engine.solo_active()) return;
  if (pulsing) {
    // The key may still be down, but Stop silenced its chord: ending the pulse
    // must not bring it back.
    ctx.engine.release_held();
    ctx.engine.pulse_stop();
  }
  if (ctx.engine.solo_active()) ctx.engine.solo_update({}, ctx.engine.solo().harmony());
  js.pulse_running = js.solo_running = js.solo_flick_stops = js.latch_active = false;
  js.latched_dir = -1;
  require_recentre(js);
  ctx.nav.dirty = true;
}

// -- Screen --------------------------------------------------------------------

void preview(InputContext& ctx, JoystickPreview& out) {
  const auto& cfg = ctx.app_state.config();
  const auto& js = ctx.js;
  const auto put = [](char* dst, size_t n, const char* v) { std::snprintf(dst, n, "%s", v); };
  out.available = true;
  out.latched = js.latch_active;

  if (cfg.active_preset == PresetId::kSolo) {
    static constexpr const char* kStyles[] = {"Melodic", "Blues", "Bebop", "Flow"};
    static constexpr const char* kSpeeds[] = {"Stick", "1/4", "1/8", "1/8T", "1/16"};
    const auto& p = cfg.joy_families.solo;
    put(out.solo_style, sizeof(out.solo_style), kStyles[std::min<size_t>(static_cast<size_t>(p.style), 3)]);
    put(out.solo_speed, sizeof(out.solo_speed), kSpeeds[std::min<size_t>(static_cast<size_t>(p.speed), 4)]);
    const auto& solo = ctx.engine.solo();
    const auto count = std::min<size_t>(solo.trail_size(), sizeof(out.solo_trail));
    out.solo_trail_count = static_cast<uint8_t>(count);
    put(out.current, sizeof(out.current), "--");
    for (size_t i = 0; i < count; ++i) {
      out.solo_trail[i] = solo.trail_at(static_cast<uint8_t>(solo.trail_size() - count + i));
      if (out.solo_trail[i]) engine::midi_note_label(out.solo_trail[i], out.current, sizeof(out.current));
    }
    put(out.x_name, sizeof(out.x_name), "Busy");
    put(out.y_name, sizeof(out.y_name), "Height");
    float x, y;
    stick_position(ctx, x, y);
    std::snprintf(out.x_value, sizeof(out.x_value), "%+d", static_cast<int>(std::lround(x * 100)));
    std::snprintf(out.y_value, sizeof(out.y_value), "%+d", static_cast<int>(std::lround(y * 100)));
    out.velocity = ctx.app_state.settings().solo_velocity;
    return;
  }

  if (cfg.active_preset == PresetId::kMorph || cfg.active_preset == PresetId::kPulse) {
    const bool morph = cfg.active_preset == PresetId::kMorph;
    out.active_dir = direction_in_force(ctx);
    const auto& s = ctx.app_state.settings();
    const auto& steps = ctx.engine.progression().steps();
    put(out.x_name, sizeof(out.x_name), morph ? "Morph" : "Pulse");
    put(out.y_name, sizeof(out.y_name), morph ? "Morph" : "Pulse");
    for (uint8_t d = 0; d < 8; ++d) {
      const char* label = !morph ? engine::pulse_pattern(d).name : steps.empty() ? "--"
          : harmony::quality_label(harmony::morph_quality(s, ctx.engine, steps[current_step(ctx)], d, harmony_scale(ctx)));
      put(out.compass[d], sizeof(out.compass[d]), label);
    }
    put(out.current, sizeof(out.current), out.active_dir >= 0 ? out.compass[out.active_dir] : "--");
    put(out.up, sizeof(out.up), out.compass[2]);
    put(out.down, sizeof(out.down), out.compass[6]);
    put(out.left, sizeof(out.left), out.compass[4]);
    put(out.right, sizeof(out.right), out.compass[0]);
    put(out.x_value, sizeof(out.x_value), out.current);
    put(out.y_value, sizeof(out.y_value), out.current);
    out.pulse_tick = ctx.engine.pulse_tick();
    out.velocity = js.pulse_running ? js.pulse_velocity : s.velocity;
    if (morph && !steps.empty()) {
      const auto& step = steps[current_step(ctx)];
      const char* written = step.chord_quality.c_str();
      harmony::chord_label(s, step, written, out.morph_from, sizeof(out.morph_from));
      harmony::chord_label(s, step, out.active_dir < 0 ? written
          : harmony::morph_quality(s, ctx.engine, step, static_cast<uint8_t>(out.active_dir), harmony_scale(ctx)),
          out.morph_to, sizeof(out.morph_to));
    }
    return;
  }

  // Harp
  const auto strings = harp_strings(ctx, cfg.joy_families.notes);
  out.harp_count = strings.count;
  out.harp_cursor = static_cast<int8_t>(std::min<int>(js.harp.cursor, strings.count - 1));
  for (uint8_t i = 0; i < strings.count; ++i) {
    out.harp_notes[i] = strings.notes[i];
    for (uint8_t j = 0; j < HarpState::kStrings; ++j)
      if (js.harp.ring_note[j] == strings.notes[i] && static_cast<int32_t>(js.harp.ring_until[j] - ctx.t) > 0)
        out.harp_ringing |= static_cast<uint16_t>(1u << i);
  }
  put(out.x_name, sizeof(out.x_name), "String");
  put(out.y_name, sizeof(out.y_name), "String");
  if (out.harp_cursor >= 0)
    engine::midi_note_label(out.harp_notes[static_cast<size_t>(out.harp_cursor)], out.current, sizeof(out.current));
  else
    put(out.current, sizeof(out.current), "--");
  out.velocity = ctx.app_state.settings().solo_velocity;
}

}  // namespace app::live
