// Engine's live-performance half: what the joystick does to the music while it
// plays - morphing the held chord, pulsing it, plucking strings, improvising.
#include "engine/engine.h"

#include <algorithm>
#include <cmath>

#include "esp_random.h"
#include "esp_timer.h"

namespace engine {
namespace {

bool same_notes(const util::FixedVec<uint8_t, 16>& a, const util::FixedVec<uint8_t, 16>& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

// The queue has room for the chord and the solo beside this many plucks still
// to sound or to end; more than that in the air is a blur anyway.
constexpr size_t kMaxPluckEvents = 64;
constexpr uint16_t kMinPluckMs = 10;

// How long a solo note may overlap the one after it. Enough for a synth to
// slide between them, too short to hear as two notes.
constexpr uint64_t kLegatoMs = 10;

}  // namespace

// --- Morph ------------------------------------------------------------------

bool Engine::morph_held() {
  if (!router_ || !held_active_ || held_source_ != kChordSource || held_step_index_ >= progression_.steps().size())
    return false;
  const ChordNotes notes = morph_voicing(held_step_index_);
  if (same_notes(notes, held_notes_)) return true;
  set_held_chord(notes);
  if (pulse_active() && pulse_step_index_ == held_step_index_) set_pulse_chord(notes);
  if (pulse_running()) return true;  // the next hit brings it
  // Steps already planned are played again from the new notes; the one that is
  // sounding ends by itself.
  if (held_is_arp_ || held_is_strum_rhythm_) {
    replan_held();
    service_held(esp_timer_get_time() / 1000);
  } else {
    scheduler_.sustain(kChordSource, channel_, notes.data(), notes.size(), held_velocity_);
  }
  return true;
}

// --- Harp -------------------------------------------------------------------

void Engine::pluck(uint8_t note, uint8_t velocity, uint16_t delay_ms, uint16_t length_ms, int channel) {
  if (!router_ || note > 127 || scheduler_.queued(kPluckSource) >= kMaxPluckEvents) return;
  const uint64_t on_ms = esp_timer_get_time() / 1000 + delay_ms;
  const uint64_t off_ms = on_ms + std::max(length_ms, kMinPluckMs);
  const uint32_t strike = next_strike_++;
  const uint8_t on_channel = channel >= 0 && channel < 16 ? static_cast<uint8_t>(channel) : lead_channel_;
  const ScheduledEvent events[] = {
      {on_ms, 0, EventType::kNoteOn, note, std::clamp<uint8_t>(velocity, 1, 127), 0, kPluckSource, on_channel,
       0, 0, strike, true},
      {off_ms, 0, EventType::kNoteOff, note, 0, 0, kPluckSource, on_channel, 0, 0, strike}};
  scheduler_.schedule_batch(events, 2);
}

// --- Pulse ------------------------------------------------------------------

void Engine::pulse_start(uint8_t direction, size_t step_index, uint8_t velocity) {
  if (!router_ || step_index >= progression_.steps().size()) return;
  const auto new_direction = static_cast<int8_t>(direction % kPulsePatternCount);
  const bool starting = !pulse_active();
  pulse_velocity_ = velocity;
  pulse_step_index_ = step_index;
  const ChordNotes notes = morph_voicing(step_index);
  if (held_active_ && held_source_ == kChordSource && held_step_index_ == step_index &&
      !same_notes(notes, held_notes_))
    set_held_chord(notes);

  if (starting) {
    replan_held();  // an arpeggio stops here; its last note ends by itself
    if (held_one_round_) reset_held_state();  // and a one-shot for good
    pulse_plan_ = Plan{};
    pulse_first_strike_ = next_strike_;
  }
  if (new_direction != pulse_direction_) {
    Planned unused;
    take_back(kChordSource, pulse_plan_, unused);
    pulse_direction_ = new_direction;
    // From here on, a hit that is just passing included, but never the tick
    // the old rhythm has already played.
    pulse_next_tick_ = static_cast<uint32_t>(
        std::max(std::ceil(tick_now() - 0.25), pulse_plan_.last_tick + 1.0));
  }
  set_pulse_chord(notes);
}

void Engine::set_pulse_chord(const ChordNotes& notes) {
  const uint64_t now_ms = esp_timer_get_time() / 1000;
  if (!same_notes(notes, pulse_notes_)) {
    pulse_notes_ = notes;
    Planned next;
    if (take_back(kChordSource, pulse_plan_, next)) pulse_next_tick_ = static_cast<uint32_t>(next.tick);
    if (clock_ready()) repeat_pulse_hit(now_ms);
  }
  service_pulse(now_ms);
}

// A chord played on the beat arrives a moment after the hit planned for it has
// begun with the old chord. That hit is struck again with the new one; a chord
// that comes later than that, or nearer to the next hit, waits for the next.
void Engine::repeat_pulse_hit(uint64_t now_ms) {
  if (pulse_plan_.last_tick < 0 || now_ms > pulse_plan_.last_ms + kLateChordMs) return;
  const PulsePattern& pattern = pulse_pattern(static_cast<uint8_t>(pulse_direction_));
  const auto last = static_cast<uint32_t>(pulse_plan_.last_tick);
  const PulseAttack hit = next_pulse_attack(pattern, last);
  if (hit.tick != last) return;  // another rhythm played it
  if (2 * now_ms > pulse_plan_.last_ms + tick_ms(next_pulse_attack(pattern, last + 1).tick)) return;
  add_pulse_hit(now_ms, tick_ms(last + pattern.gate), hit.accent);
}

// The first hit at or after a tick. Patterns repeat from tick 0 of the clock,
// which is what keeps every one of them on the beat.
Engine::PulseAttack Engine::next_pulse_attack(const PulsePattern& pattern, uint32_t from_tick) {
  const uint32_t cycle = from_tick - from_tick % pattern.length;
  for (uint8_t i = 0; i < pattern.num_hits; ++i)
    if (cycle + pattern.hits[i].tick >= from_tick) return {cycle + pattern.hits[i].tick, pattern.hits[i].accent};
  return {cycle + pattern.length + pattern.hits[0].tick, pattern.hits[0].accent};
}

void Engine::add_pulse_hit(uint64_t hit_ms, uint64_t end_ms, uint8_t accent) {
  if (pulse_notes_.empty() || end_ms <= hit_ms) return;
  const uint64_t gate_ms = end_ms - hit_ms;
  // The cut ends the sustained chord the pulse takes over from, and whatever
  // a slow strum left ringing.
  HitEvents batch;
  batch.push_back({hit_ms, 0, EventType::kCut, 0, 0, 0, kChordSource, channel_, 0, 0, next_strike_, true});
  add_hit(batch, pulse_notes_, static_cast<uint8_t>(std::clamp(pulse_velocity_ * accent / 100, 1, 127)), channel_,
          kChordSource, hit_ms, gate_ms / 2, gate_ms, end_ms);
  scheduler_.schedule_batch(batch.data(), batch.size());
}

void Engine::pulse_stop() {
  if (!pulse_active()) return;
  Planned unused;
  take_back(kChordSource, pulse_plan_, unused);
  // The beat the pulse has just played is not the strum's to play again.
  if (held_is_strum_rhythm_) held_plan_.last_ms = pulse_plan_.last_ms;
  stop_pulse();
  if (!held_active_ || held_source_ != kChordSource) return;  // the last hit ends by itself
  if (held_is_arp_ || held_is_strum_rhythm_) {
    fall_in_held(tick_now());
    service_held(esp_timer_get_time() / 1000);
  } else {
    scheduler_.sustain(kChordSource, channel_, held_notes_.data(), held_notes_.size(), held_velocity_);
  }
}

void Engine::stop_pulse() {
  pulse_direction_ = -1;
  pulse_tick_ = 0;
  pulse_plan_ = Plan{};
}

void Engine::service_pulse(uint64_t now_ms) {
  const auto timeline = midi_clock_.timeline();
  if (!pulse_active() || !router_ || !clock_ready()) return;
  const PulsePattern& pattern = pulse_pattern(static_cast<uint8_t>(pulse_direction_));
  pulse_tick_ = static_cast<uint8_t>(timeline.tick % pattern.length);
  pulse_plan_.sounded_until(now_ms);
  if (pulse_notes_.empty()) return;

  const double until = plan_until();
  if (pulse_next_tick_ + kTicksPerBar < timeline.tick) pulse_next_tick_ = timeline.tick;
  while (!pulse_plan_.ahead.full()) {
    const PulseAttack hit = next_pulse_attack(pattern, pulse_next_tick_);
    if (hit.tick > until) break;
    pulse_next_tick_ = hit.tick + 1;

    const uint64_t hit_ms = tick_ms(hit.tick);
    // Missed, or played already under the numbers of the clock before this one.
    if (hit_ms + kLateMs < now_ms || hit_ms < pulse_plan_.last_ms + kLateMs / 2) continue;
    add_pulse_hit(hit_ms, tick_ms(hit.tick + pattern.gate), hit.accent);
    pulse_plan_.ahead.push_back({static_cast<double>(hit.tick), hit_ms, 0});
  }
}

// --- Solo -------------------------------------------------------------------

void Engine::solo_update(const SoloControl& control, const SoloHarmony& harmony) {
  if (!control.active) {
    // The last active values stay: they are how hard the closing note is played.
    if (!solo_control_.active) return;
    solo_control_.active = false;
    end_solo();
    service_solo(esp_timer_get_time() / 1000);
    return;
  }
  const bool starting = !solo_control_.active;
  solo_control_ = control;
  if (starting) {
    start_solo(harmony);
  } else if (harmony != solo_.harmony()) {
    // Notes thought up over the old chord and not heard yet are thought again.
    take_back_solo();
    solo_.set_harmony(harmony);
  }
  service_solo(esp_timer_get_time() / 1000);
}

void Engine::start_solo(const SoloHarmony& harmony) {
  if (!router_) return;
  take_back_solo();
  solo_.reset(rng_.next());
  solo_.set_harmony(harmony);
  solo_running_ = true;
  solo_ending_ = false;
  solo_next_tick_ = static_cast<uint32_t>(std::ceil(tick_now() / kTicksPerSixteenth)) * kTicksPerSixteenth;
}

void Engine::end_solo() {
  if (!solo_running_) return;
  take_back_solo();
  solo_ending_ = true;
}

void Engine::stop_solo() {
  solo_control_.active = false;
  solo_running_ = false;
  solo_ending_ = false;
  solo_plan_.clear();
}

void Engine::take_back_solo() {
  const uint64_t sounded_ms = scheduler_.cancel_unstarted(kSoloSource);
  for (const auto& planned : solo_plan_) {
    if (planned.due_ms <= sounded_ms) continue;
    solo_ = planned.before;
    solo_next_tick_ = planned.tick;
    break;
  }
  solo_plan_.clear();
}

void Engine::service_solo(uint64_t now_ms) {
  if (!solo_running_) return;
  if (!clock_ready()) {
    if (solo_ending_ && !midi_clock_.timeline().running) stop_solo();  // no beat left to end it on
    return;
  }
  while (!solo_plan_.empty() && solo_plan_[0].due_ms <= now_ms) solo_plan_.erase(solo_plan_.begin());

  if (tick_ms(solo_next_tick_) + kLateMs < now_ms)
    solo_next_tick_ = static_cast<uint32_t>(std::ceil(tick_now() / kTicksPerSixteenth)) * kTicksPerSixteenth;

  const double until = plan_until();
  while (solo_running_ && solo_next_tick_ <= until && !solo_plan_.full()) {
    const uint32_t tick = solo_next_tick_;
    const auto tick_in_bar = static_cast<uint16_t>(tick % kTicksPerBar);
    solo_plan_.push_back({tick, tick_ms(tick), solo_});
    // Asked anew for every step: the player shortens one that starts between
    // two grid lines, after a change of speed or a restart of the clock.
    const auto length = std::max<uint16_t>(1, solo_.step_ticks(solo_control_, tick_in_bar));
    const SoloStep step = solo_ending_ ? solo_.finish(solo_control_) : solo_.next(solo_control_, tick_in_bar);
    solo_next_tick_ = tick + length;

    const bool on_grid = tick % length == 0;
    const double late = on_grid ? swing_ticks(tick / length, length) : 0.0;
    const double next_late = on_grid ? swing_ticks(tick / length + 1, length) : 0.0;
    const double start = tick + late;
    const uint64_t on_ms = tick_ms(start);
    const uint32_t strike = next_strike_++;
    if (!step.rest && step.note <= 127) {
      // Up to 100% the gate fills the time to the next step, wherever swing
      // puts that; beyond it the note rings on through the steps after.
      const uint32_t gate = step.gate_percent;
      const double end = start + (length - late + next_late) * std::min<uint32_t>(gate, 100) / 100.0 +
                         length * (gate > 100 ? gate - 100 : 0) / 100.0;
      const uint64_t off_ms = std::max(on_ms + kMinPluckMs, tick_ms(end));
      const ScheduledEvent events[] = {
          {on_ms, 0, EventType::kNoteOn, step.note, std::clamp<uint8_t>(step.velocity, 1, 127), 0, kSoloSource,
           lead_channel_, 0, 0, strike, true},
          // One voice: whatever rang before gives way.
          {on_ms + kLegatoMs, 0, EventType::kCut, 0, 0, 0, kSoloSource, lead_channel_, 0, 0, strike},
          {off_ms, 0, EventType::kNoteOff, step.note, 0, 0, kSoloSource, lead_channel_, 0, 0, strike}};
      scheduler_.schedule_batch(events, 3);
      solo_plan_.back().due_ms = on_ms;
    } else if (solo_ending_) {
      scheduler_.schedule({on_ms, 0, EventType::kCut, 0, 0, 0, kSoloSource, lead_channel_, 0, 0, strike, true});
    }
    if (solo_ending_) stop_solo();
  }
}

}  // namespace engine
