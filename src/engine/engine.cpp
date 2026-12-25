#include "engine/engine.h"
#include "engine/music_theory.h"
#include "engine/rhythm_pattern.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <initializer_list>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"

namespace engine {

bool Engine::begin() {
  chords_.load_defaults();

  key_offsets_ = {{"C", 0},  {"C#", 1}, {"Db", 1}, {"D", 2},  {"D#", 3}, {"Eb", 3},
                  {"E", 4},  {"F", 5},  {"F#", 6}, {"Gb", 6}, {"G", 7},  {"G#", 8},
                  {"Ab", 8}, {"A", 9},  {"A#", 10}, {"Bb", 10}, {"B", 11}};

  performer_.set_strum_ms(8);
  performer_.set_humanize_ms(6);
  performer_.set_note_length_ms(240);

  rng_.seed(esp_random());
  arpeggiator_.seed(esp_random());

  return true;
}

void Engine::set_router(midi::Router* router) {
  router_ = router;
  scheduler_.start(router_, channel_);
  scheduler_.set_admission_failure_callback(&Engine::admission_failed, this);
}

// Runs on whichever task dispatched the refused notes, usually the esp_timer
// one, so it only leaves a mark: the held state may be in use right now.
void Engine::admission_failed(void* owner, app::contract::SourceId source) {
  static_cast<Engine*>(owner)->failed_sources_.fetch_or(1u << (source & 31u));
}

void Engine::collect_admission_failures() {
  const uint32_t failed = failed_sources_.exchange(0);
  // A pulse tries again at its next hit; the key under it is still down.
  if (!held_active_ || pulse_running() || !(failed & (1u << held_source_))) return;
  // Notes played since the refusal would lose the key that ends them.
  scheduler_.all_notes_off(held_source_);
  reset_held_state();
}

void Engine::set_playing(bool playing) {
  playing_ = playing;
  if (playing_) {
    last_step_ms_ = esp_timer_get_time() / 1000;
  } else {
    all_notes_off();
  }
}

void Engine::silence_all_sources() {
  for (auto source : {kChordSource, kLeadSource, kPluckSource, kSoloSource}) scheduler_.all_notes_off(source);
  held_plan_ = Plan{};
  pulse_plan_ = Plan{};
  solo_plan_.clear();
}

void Engine::all_notes_off() {
  silence_all_sources();
  reset_held_state();
  stop_pulse();
  stop_solo();
  ESP_LOGD("Engine", "All notes silenced");
}

void Engine::invalidate_source(app::contract::SourceId source) {
  scheduler_.invalidate_source(source);
  if (held_active_ && source == held_source_) reset_held_state();
  if (source == kChordSource) stop_pulse();
  if (source == kSoloSource) stop_solo();
}

uint16_t Engine::consume_clock_ticks() {
  const uint16_t ticks = pending_clock_ticks_;
  pending_clock_ticks_ = 0;
  return ticks;
}

// Settings are re-applied wholesale on every edit, so these setters are
// called constantly with the value they already hold. Only a real change may
// have side effects: clearing the remembered chord on every call made voice
// leading start over (root position) after any encoder tick.
void Engine::set_key(const std::string& key) {
  if (key == key_) return;
  key_ = key;
  clear_prev_chord();
}

void Engine::set_scale(const std::string& scale) {
  if (scale == scale_name_) return;
  scale_name_ = scale;
  clear_prev_chord();
}

void Engine::clear_prev_chord() {
  prev_chord_notes_.clear();
  struck_notes_.clear();
}

void Engine::shift_prev_chord(int8_t semitones) {
  for (auto* notes : {&prev_chord_notes_, &struck_notes_}) {
    for (auto& n : *notes) {
      int v = static_cast<int>(n) + semitones;
      n = static_cast<uint8_t>(std::clamp(v, 0, 127));
    }
  }
}

void Engine::set_bpm(float bpm) {
  const double interval_us = midi_clock_.timeline().interval_us;
  timing_.set_bpm(bpm);
  midi_clock_.set_internal_bpm(bpm);
  // Attacks planned at the old tempo would sound late, after a big jump even
  // behind the ones that follow them.
  if (router_ && midi_clock_.timeline().interval_us != interval_us) {
    take_back_plans();
    plan_again();
  }
}

void Engine::take_back_plans() {
  if (pulse_active()) {
    Planned next;
    if (take_back(kChordSource, pulse_plan_, next)) pulse_next_tick_ = static_cast<uint32_t>(next.tick);
  } else if (held_active_) {
    replan_held();
  }
  if (solo_running_) take_back_solo();
}

void Engine::plan_again() {
  const uint64_t now_ms = esp_timer_get_time() / 1000;
  service_held(now_ms);
  service_pulse(now_ms);
  service_solo(now_ms);
}

void Engine::set_bend_range(int semitones) { bend_range_semitones_ = semitones; }

void Engine::set_bend_glide_ms(int ms) { bend_glide_ms_ = ms; }

void Engine::set_channel(uint8_t channel) {
  if (channel != channel_) {
    take_back_plans();  // to play on the new channel what silencing the old one would drop
    scheduler_.all_notes_off(kPluckSource);  // strings may play on this one too
    channel_ = channel;
    scheduler_.set_channel(channel);
    plan_again();
  }
  if (!lead_channel_explicit_) move_lead(channel);
}

void Engine::set_lead_channel(uint8_t channel) {
  lead_channel_explicit_ = true;
  move_lead(channel);
}

void Engine::move_lead(uint8_t channel) {
  if (channel == lead_channel_) return;
  take_back_plans();
  for (auto source : {kLeadSource, kPluckSource, kSoloSource}) scheduler_.all_notes_off(source);
  lead_channel_ = channel;
  plan_again();
}

const Chord* Engine::find_chord(const std::string& quality) const {
  auto& list = chords_.chords();
  auto it = std::find_if(list.begin(), list.end(), [&](const Chord& c) { return c.name == quality; });
  if (it != list.end()) return &(*it);
  return nullptr;
}

const Scale* Engine::find_scale(const std::string& name) const {
  auto& list = chords_.scales();
  auto it = std::find_if(list.begin(), list.end(), [&](const Scale& s) { return s.name == name; });
  if (it != list.end()) return &(*it);
  return nullptr;
}

uint8_t Engine::resolve_root(const ProgressionStep& step) const {
  const int base = 60;  // C4
  int key_offset = 0;
  auto it = key_offsets_.find(key_);
  if (it != key_offsets_.end()) key_offset = it->second;

  const Scale* scale = find_scale(scale_name_);
  int degree_offset = 0;
  if (scale && !scale->steps.empty()) {
    const size_t idx = (step.scale_degree - 1) % scale->steps.size();
    degree_offset = scale->steps[idx];
  }

  int note = base + key_offset + degree_offset + (step.octave * 12) + step.transpose;
  note = std::clamp(note, 0, 127);
  return static_cast<uint8_t>(note);
}

Engine::ChordNotes Engine::build_chord(const ProgressionStep& step) const {
  util::FixedVec<uint8_t, kMaxChordNotes> notes;
  const Chord* chord = find_chord(step.chord_quality);
  const int root = resolve_root(step);
  if (!chord) {
    notes.push_back(root);
    return notes;
  }

  for (auto interval : chord->intervals) {
    int note = root + interval;
    notes.push_back(static_cast<uint8_t>(std::clamp(note, 0, 127)));
  }

  apply_chord_inversion(notes, step.inversion);
  return notes;
}

namespace {
// How far a chord moves from the previous one: every note's distance to its
// nearest neighbour in the other chord, counted both ways so chords of
// different sizes compare fairly.
int chord_movement(const uint8_t* a, size_t na, const uint8_t* b, size_t nb) {
  const auto one_way = [](const uint8_t* from, size_t nf, const uint8_t* to, size_t nt) {
    int total = 0;
    for (size_t i = 0; i < nf; ++i) {
      int best = 127;
      for (size_t j = 0; j < nt; ++j) best = std::min(best, std::abs(static_cast<int>(from[i]) - static_cast<int>(to[j])));
      total += best;
    }
    return total;
  };
  return one_way(a, na, b, nb) + one_way(b, nb, a, na);
}

int common_tones(const uint8_t* a, size_t na, const uint8_t* b, size_t nb) {
  int count = 0;
  for (size_t i = 0; i < na; ++i)
    for (size_t j = 0; j < nb; ++j)
      if (a[i] == b[j]) { ++count; break; }
  return count;
}
}  // namespace

// The one place a step becomes sounding notes. Three independent choices,
// applied in this order:
//
//   register   the Octave setting. It moves everything and is never
//              overridden by history.
//   inversion  which chord tone is lowest. Either the player's (keys 8/9) or,
//              when voice leading is on and no manual inversion is set, the
//              engine's: the inversion and octave placement that moves least
//              from the previous chord.
//   voicing    how the notes are spaced (Close, Drop2, ...).
//
// Voice leading only ever considers placements whose bass lies within half
// an octave of the key's tonic at the selected register, so a long
// progression cannot creep up or down the keyboard: after any number of
// chords, the tonic still sits where the Octave setting put it. A morph may
// also stay around the chord it reshapes, which can lie outside that window
// (the first chord of a passage sounds as written); it cannot creep either,
// since every morph is led from the chord as struck.
Engine::ChordNotes Engine::voice_chord(ProgressionStep step, bool morph) {
  const Chord* chord = find_chord(step.chord_quality);
  const uint8_t size = chord ? static_cast<uint8_t>(std::min<size_t>(chord->intervals.size(), kMaxChordNotes)) : 1;
  const bool led = modifier_.voice_leads() && size > 1;

  util::FixedVec<uint8_t, kMaxChordNotes> notes;
  if (!led || prev_chord_notes_.empty()) {
    // As written: the root where the register puts it, the chosen inversion
    // above it. The first chord of a voice-led passage is the reference the
    // rest is led from, so it starts in root position.
    if (led) step.inversion = 0;
    notes = build_chord(step);
    apply_voicing_spread(notes, resolve_root(step));
    sounding_inversion_ = std::min<uint8_t>(step.inversion, static_cast<uint8_t>(size - 1));
  } else {
    int key_offset = 0;
    if (auto it = key_offsets_.find(key_); it != key_offsets_.end()) key_offset = it->second;
    const int anchor = 60 + key_offset + step.octave * 12;
    const bool hold_common = modifier_.voice_leading() == VoiceLeading::kCommon;
    const int root = resolve_root(step);
    int best_score = INT_MAX;
    for (uint8_t inversion = 0; inversion < size; ++inversion) {
      ProgressionStep candidate_step = step;
      candidate_step.inversion = inversion;
      const auto close = build_chord(candidate_step);
      if (close.empty()) continue;
      for (int shift : {0, -12, 12}) {
        const int bass = static_cast<int>(*std::min_element(close.begin(), close.end())) + shift;
        const int top = static_cast<int>(*std::max_element(close.begin(), close.end())) + shift;
        const bool in_register = bass >= anchor - 6 && bass <= anchor + 6;
        if ((!in_register && !morph) || bass < 0 || top > 127) continue;
        util::FixedVec<uint8_t, kMaxChordNotes> candidate;
        for (uint8_t note : close) candidate.push_back(static_cast<uint8_t>(note + shift));
        apply_voicing_spread(candidate, static_cast<uint8_t>(std::clamp(root + shift, 0, 127)));
        std::sort(candidate.begin(), candidate.end());
        if (!in_register && std::abs(static_cast<int>(candidate[0]) - static_cast<int>(prev_chord_notes_[0])) > 6)
          continue;
        int score = chord_movement(candidate.data(), candidate.size(),
                                   prev_chord_notes_.data(), prev_chord_notes_.size());
        // Common: a note that can stay exactly where it was outweighs any
        // saving in how far the others travel.
        if (hold_common)
          score -= 48 * common_tones(candidate.data(), candidate.size(),
                                     prev_chord_notes_.data(), prev_chord_notes_.size());
        if (score < best_score) {
          best_score = score;
          notes = candidate;
          sounding_inversion_ = inversion;
        }
      }
    }
    if (notes.empty()) {  // nothing fitted the window (extreme register)
      notes = build_chord(step);
      apply_voicing_spread(notes, resolve_root(step));
      sounding_inversion_ = 0;
    }
  }

  prev_chord_notes_ = notes;
  std::sort(prev_chord_notes_.begin(), prev_chord_notes_.end());
  return notes;
}

Engine::ChordNotes Engine::strike_voicing(size_t step_index) {
  const ChordNotes notes = voice_chord(modifier_.apply(progression_.steps()[step_index]));
  struck_notes_ = prev_chord_notes_;
  struck_step_ = step_index;
  return notes;
}

Engine::ChordNotes Engine::morph_voicing(size_t step_index) {
  if (struck_notes_.empty() || struck_step_ != step_index) return strike_voicing(step_index);
  prev_chord_notes_ = struck_notes_;
  return voice_chord(modifier_.apply(progression_.steps()[step_index]), true);
}

namespace {
uint8_t drop_octave(uint8_t note) { return note >= 12 ? static_cast<uint8_t>(note - 12) : note; }
uint8_t raise_octave(uint8_t note) { return note <= 115 ? static_cast<uint8_t>(note + 12) : note; }
}  // namespace

// Voicing styles operate on the lowest four voices of the chord (the "window");
// a 5+-note chord leaves everything above that window untouched. Like the
// Close/Drop2 logic, these transforms are purely positional (bottom-to-top),
// not harmony-aware: they don't track which voice is truly "the root" once an
// inversion has rotated the chord. Root/9th derivation is the one exception,
// since it must come from the chord root and scale (`root_note`), not from a
// voice's position.
void Engine::apply_voicing_spread(ChordNotes& notes, uint8_t root_note) const {
  if (notes.size() < 2) return;
  const auto vs = modifier_.voicing_spread();
  if (vs == VoicingSpread::kDefault) return;

  std::sort(notes.begin(), notes.end());

  if (vs == VoicingSpread::kClose) {
    // All notes within 12 semitones of bass.
    const uint8_t bass = notes[0];
    for (size_t i = 1; i < notes.size(); ++i) {
      while (notes[i] > bass + 12 && notes[i] >= 12) notes[i] -= 12;
    }
    std::sort(notes.begin(), notes.end());
    return;
  }

  // Styles below apply only to the lowest four voices (or fewer, for a triad
  // or dyad); any extensions above stay exactly as built.
  const size_t k = std::min<size_t>(4, notes.size());
  if (k < 2) return;
  util::FixedVec<uint8_t, 4> w;
  for (size_t i = 0; i < k; ++i) w.push_back(notes[i]);

  switch (vs) {
    case VoicingSpread::kDrop2: {
      w[k - 2] = drop_octave(w[k - 2]);
      break;
    }
    case VoicingSpread::kDrop3: {
      // Triads have no seventh to drop below the third — fall back to Drop2.
      const size_t idx = (k >= 4) ? k - 3 : k - 2;
      w[idx] = drop_octave(w[idx]);
      break;
    }
    case VoicingSpread::kOpen: {
      for (size_t i = 0; i < k; i += 2) w[i] = drop_octave(w[i]);
      break;
    }
    case VoicingSpread::kShell: {
      // Needs a seventh to omit the fifth meaningfully; a triad is already
      // just root+third+fifth, so it's left unchanged.
      if (k >= 4) {
        w[1] = raise_octave(w[1]);  // third up an octave, above the seventh
        w.erase(w.begin() + 2);     // drop the fifth
      }
      break;
    }
    case VoicingSpread::kRootless: {
      w.erase(w.begin());  // drop the root
      if (k >= 4) {
        // Add the ninth derived from the chord root + scale — not by
        // transposing an existing voice — and only if it stays in range.
        int ninth_offset = 2;  // whole-step fallback if no scale is loaded
        if (const Scale* scale = find_scale(scale_name_); scale && !scale->steps.empty()) {
          ninth_offset = scale->steps[1 % scale->steps.size()];
        }
        const int ninth = static_cast<int>(root_note) + 12 + ninth_offset;
        // A chord that already carries its ninth (add9, 9, 13...) keeps the one it has.
        const bool present = std::find(notes.begin(), notes.end(), static_cast<uint8_t>(ninth)) != notes.end();
        if (ninth >= 0 && ninth <= 127 && !present) w.push_back(static_cast<uint8_t>(ninth));
      }
      // Triads: root omitted, third + fifth kept, no ninth added.
      break;
    }
    case VoicingSpread::kGuitar: {
      // Third (index 1) stays put; everything else drops an octave.
      for (size_t i = 0; i < k; ++i) {
        if (i != 1) w[i] = drop_octave(w[i]);
      }
      break;
    }
    default: break;
  }

  notes.erase(notes.begin(), notes.begin() + k);
  for (auto n : w) notes.push_back(n);
  std::sort(notes.begin(), notes.end());
}

void Engine::play_step(uint64_t now_ms) {
  if (!router_ || progression_.steps().empty()) return;

  // Stop currently active notes before sounding the next chord.
  scheduler_.all_notes_off();

  const auto& base_step = progression_.steps()[step_index_];

  // Apply real-time modifiers (non-destructive)
  const ProgressionStep modified_step = modifier_.apply(base_step);
  const auto notes = strike_voicing(step_index_);

  // Collect all events for this step, then schedule as a batch: two bends and
  // the notes of a chord, or of a bar of sixteenths, each with its end.
  util::FixedVec<ScheduledEvent, 2 + 2 * kMaxChordNotes> batch;

  // Emit pitch bend toward next chord if requested.
  // Pre-bend is always the full-range minimum (-8192): the semitone range is
  // programmed into the synth via RPN and does not scale the raw 14-bit value.
  // The old formula `(bend_range_semitones_ * 8192) / 2` overflowed int16_t
  // for any range > 4 and produced wrong or UB values for range 5, 7, 12.
  if (base_step.bend_into_next) {
    constexpr int16_t kFullBendDown = -8192;
    batch.push_back(
        ScheduledEvent{now_ms, 0, EventType::kPitchBend, 0, 0, kFullBendDown});
    batch.push_back(
        ScheduledEvent{now_ms + static_cast<uint64_t>(bend_glide_ms_), 0, EventType::kPitchBend, 0, 0, 0});
  }

  // Generate note events based on performance mode
  std::vector<NoteEvent> note_events;
  uint16_t note_len = performer_.note_length_ms();

  if (performance_mode_ == PerformanceMode::kArp && arpeggiator_.enabled()) {
    // render_arp embeds gate-timed note-off events (velocity == 0) in the same
    // vector.  Schedule them directly rather than wrapping everything as kNoteOn
    // and adding a second redundant note-off — that would corrupt active_notes_
    // and send doubled note-offs.
    note_events = render_arp_round(notes, now_ms, modified_step.velocity, channel_);
    for (const auto& ev : note_events) {
      if (ev.velocity > 0) {
        batch.push_back(ScheduledEvent{now_ms + ev.offset_ms, 0, EventType::kNoteOn, ev.note, ev.velocity, 0,
                                       kChordSource, channel_});
      } else {
        batch.push_back(ScheduledEvent{now_ms + ev.offset_ms, 0, EventType::kNoteOff, ev.note, 0, 0,
                                       kChordSource, channel_});
      }
    }
  } else {
    // render_step returns only note-on events; we add the note-off at note_len.
    note_events = performer_.render_step(notes, modified_step.velocity, channel_);
    for (const auto& ev : note_events) {
      batch.push_back(ScheduledEvent{now_ms + ev.offset_ms, 0, EventType::kNoteOn, ev.note, ev.velocity, 0,
                                     kChordSource, channel_});
      batch.push_back(
          ScheduledEvent{now_ms + ev.offset_ms + note_len, 0, EventType::kNoteOff, ev.note, 0, 0,
                         kChordSource, channel_});
    }
  }

  if (!scheduler_.schedule_batch(batch.data(), batch.size()))
    scheduler_.invalidate_source(kChordSource);
}

void Engine::loop() {
  const uint64_t now_us = esp_timer_get_time();
  const uint64_t now_ms = now_us / 1000;

  collect_admission_failures();
  const auto before_clock = midi_clock_.snapshot();

  // Process incoming MIDI clock ticks and compute external BPM.
  const uint16_t ticks = midi_clock_.update(now_us);
  const auto clock = midi_clock_.snapshot();
  pending_clock_ticks_ = static_cast<uint16_t>(pending_clock_ticks_ + ticks);

  // Stop silences everything that was playing and takes back what was planned.
  if ((before_clock.running && !clock.running) || (!before_clock.stopped && clock.stopped)) {
    silence_all_sources();
    if (held_one_round_) reset_held_state();  // no key waits for the next Start
  }

  // Sync effective BPM from external clock when active.
  float eff_bpm = midi_clock_.effective_bpm();
  if (eff_bpm != timing_.bpm()) timing_.set_bpm(eff_bpm);

  if (midi_clock_.timeline().epoch != clock_epoch_) clock_moved();

  // Event dispatch is handled by the MidiScheduler's esp_timer callback.
  // We only need to feed the scheduler with lookahead events.
  service_held(now_ms);
  service_pulse(now_ms);
  service_solo(now_ms);
}

uint64_t Engine::tick_ms(double tick) const {
  const double us = midi_clock_.timeline().us_at(tick);
  return us > 0.0 ? static_cast<uint64_t>((us + 500.0) / 1000.0) : 0;
}

double Engine::tick_now() const {
  return std::max(0.0, midi_clock_.timeline().tick_at(static_cast<double>(esp_timer_get_time())));
}

double Engine::plan_until() const {
  const auto timeline = midi_clock_.timeline();
  double now = timeline.tick_at(static_cast<double>(esp_timer_get_time()));
  // Only ticks received authorise attacks: a master that goes quiet is
  // followed for the length of the lookahead and no further.
  if (timeline.external) now = std::min(now, timeline.tick + 1.0);
  return now + static_cast<double>(kLookaheadMs) * 1000.0 / timeline.interval_us;
}

// Swing delays every other eighth or sixteenth: 100% by half a step (dotted),
// 67% is triplet swing. Beats and triplets stay where they are.
double Engine::swing_ticks(uint32_t step, uint16_t ticks_per_step) const {
  if (step % 2 == 0 || (ticks_per_step != 12 && ticks_per_step != 6)) return 0.0;
  return ticks_per_step * performer_.swing_percent() / 200.0;
}

void Engine::Plan::sounded_until(uint64_t now_ms) {
  while (!ahead.empty() && ahead[0].due_ms <= now_ms) {
    last_tick = ahead[0].tick;
    last_ms = ahead[0].due_ms;
    ahead.erase(ahead.begin());
  }
}

bool Engine::take_back(app::contract::SourceId source, Plan& plan, Planned& next) {
  plan.sounded_until(scheduler_.cancel_unstarted(source));
  if (plan.ahead.empty()) return false;
  next = plan.ahead[0];
  plan.ahead.clear();
  return true;
}

// A Start, a new master or a lost one: positions counted before mean nothing
// now. Whatever is playing falls in with the new beat, without replaying the
// time in between as a burst.
void Engine::clock_moved() {
  const auto timeline = midi_clock_.timeline();
  clock_epoch_ = timeline.epoch;
  // The tick that brought the news may be a loop pass old; a downbeat that is
  // only just gone is still worth playing.
  const double from = std::max(0.0, timeline.tick - kLateMs * 1000.0 / timeline.interval_us);
  if (held_active_ && router_) {
    replan_held();
    held_plan_.last_tick = -1.0;
    held_rhythm_hit_index_ = 0;
    fall_in_held(from);
  }
  if (pulse_active() && router_) {
    Planned next;
    take_back(kChordSource, pulse_plan_, next);
    pulse_plan_.last_tick = -1.0;
    pulse_next_tick_ = static_cast<uint32_t>(std::ceil(from));
  }
  if (solo_running_ && router_) {
    take_back_solo();
    solo_next_tick_ = static_cast<uint32_t>(std::ceil(from / kTicksPerSixteenth)) * kTicksPerSixteenth;
  }
}

uint16_t Engine::get_arp_ticks_per_step(ArpRate rate) {
  // MIDI clock sends 24 PPQ (pulses per quarter note).
  switch (rate) {
    case ArpRate::kQuarter:   return 24;
    case ArpRate::kEighth:    return 12;
    case ArpRate::kSixteenth: return 6;
    case ArpRate::kTriplet:   return 8;   // 24/3 = 8 ticks per triplet
    default:                  return 12;
  }
}

util::FixedVec<uint8_t, Engine::kMaxArpSeq> Engine::generate_arp_sequence(const ChordNotes& base_notes) {
  util::FixedVec<uint8_t, kMaxArpSeq> seq;
  if (base_notes.empty()) return seq;

  util::FixedVec<uint8_t, kMaxArpSeq> expanded;
  for (uint8_t oct = 0; oct < arpeggiator_.octaves(); ++oct) {
    for (size_t i = 0; i < base_notes.size(); ++i) {
      // Use int to avoid uint8_t wrap-around before the range check.
      const int t = static_cast<int>(base_notes[i]) + static_cast<int>(oct) * 12;
      if (t >= 0 && t <= 127) expanded.push_back(static_cast<uint8_t>(t));
    }
  }

  using P = ArpPattern;
  switch (arpeggiator_.pattern()) {
    case P::kUp:
      seq = expanded;
      break;
    case P::kDown:
      seq = expanded;
      std::reverse(seq.begin(), seq.end());
      break;
    case P::kUpDown:
      // [C,E,G] → [C,E,G,E] — no endpoint duplicates.
      seq = expanded;
      for (int i = static_cast<int>(expanded.size()) - 2; i > 0; --i) seq.push_back(expanded[i]);
      break;
    case P::kDownUp:
      // [C,E,G] → [G,E,C,E] — no endpoint duplicates.
      seq = expanded;
      std::reverse(seq.begin(), seq.end());
      for (size_t i = 1; i + 1 < expanded.size(); ++i) seq.push_back(expanded[i]);
      break;
    case P::kUpDownInc:
      seq = expanded;
      for (int i = static_cast<int>(expanded.size()) - 1; i >= 0; --i) seq.push_back(expanded[i]);
      break;
    case P::kRandom:
      seq = expanded;
      for (size_t i = seq.size() - 1; i > 0; --i) {
        const size_t j = rng_.below(static_cast<uint32_t>(i + 1));
        std::swap(seq[i], seq[j]);
      }
      break;
    case P::kOrder:
      seq = expanded;
      break;
  }

  return seq;
}

void Engine::service_held(uint64_t now_ms) {
  // No key holds a one-shot: when time stops passing, the rest of it is gone
  // too, or it would turn up by itself with the next clock.
  if (held_one_round_ && !midi_clock_.timeline().running) reset_held_state();
  // While a pulse runs it does the attacking; the arpeggio or rhythm waits.
  if (!held_active_ || !router_ || !clock_ready() || pulse_active()) return;
  held_plan_.sounded_until(now_ms);
  const double until = plan_until();
  const bool more = held_is_arp_ ? plan_arp(now_ms, until) : held_is_strum_rhythm_ && plan_strum(now_ms, until);
  if (held_one_round_ && !more && held_plan_.ahead.empty()) reset_held_state();
}

bool Engine::plays_pattern() const {
  if (performance_mode_ == PerformanceMode::kArp) return arpeggiator_.enabled();
  if (performance_mode_ != PerformanceMode::kStrum) return false;
  const auto* pattern = get_rhythm_pattern(performer_.strum_rhythm());
  return pattern && pattern->num_hits > 0;
}

// The round of a one-shot arpeggio at the last known tempo, for when no clock
// runs to plan it on.
std::vector<NoteEvent> Engine::render_arp_round(const ChordNotes& notes, uint64_t now_ms, uint8_t velocity,
                                                uint8_t channel) {
  const uint32_t steps = arp_round(generate_arp_sequence(notes).size());
  const float tick = 60000.0f / (std::max(1.0f, timing_.bpm()) * kTicksPerBeat);
  const auto length_ms = static_cast<uint32_t>(
      std::ceil(tick * static_cast<float>(steps * get_arp_ticks_per_step(arpeggiator_.rate()))));
  return arpeggiator_.render_arp(notes, timing_.bpm(), now_ms, length_ms, velocity, channel);
}

uint32_t Engine::arp_round(size_t sequence_length) const {
  return std::min<uint32_t>(static_cast<uint32_t>(sequence_length),
                            kTicksPerBar / get_arp_ticks_per_step(arpeggiator_.rate()));
}

bool Engine::plan_arp(uint64_t now_ms, double until) {
  if (held_arp_sequence_.empty()) return false;
  const uint16_t step = get_arp_ticks_per_step(arpeggiator_.rate());

  // The main loop stalled for longer than the lookahead: carry on where the
  // arpeggio would be by now instead of rattling through the steps missed.
  if (tick_ms(held_next_tick_ + step) < now_ms) {
    const double missed = std::ceil((tick_now() - held_next_tick_) / step);
    held_next_tick_ += missed * step;
    held_arp_index_ += static_cast<size_t>(missed);
  }

  while (held_next_tick_ <= until && !held_plan_.ahead.full()) {
    if (held_one_round_ && held_arp_index_ >= arp_round(held_arp_sequence_.size())) return false;
    const uint32_t index = static_cast<uint32_t>(held_arp_index_);
    const uint64_t beat_ms = tick_ms(held_next_tick_ + swing_ticks(index, step));
    const uint64_t next_ms = tick_ms(held_next_tick_ + step + swing_ticks(index + 1, step));
    // Humanize moves a step by an eighth of its length at most either way:
    // steps stay in order, and in rhythm. The first one is the key itself.
    const uint64_t on_ms =
        index ? beat_ms + performer_.jitter_ms(static_cast<uint32_t>((next_ms - beat_ms) / 4)) : beat_ms;
    const uint64_t off_ms = on_ms + std::max<uint64_t>(1, (next_ms - beat_ms) * arpeggiator_.gate_percent() / 100);
    const uint8_t note = held_arp_sequence_[held_arp_index_ % held_arp_sequence_.size()];
    const long in_bar = std::lround(held_next_tick_ - held_bar_tick_);
    const int beat = in_bar % kTicksPerBeat == 0 ? static_cast<int>(in_bar / kTicksPerBeat % 4) : -1;
    const uint8_t velocity = performer_.play_velocity(held_velocity_, performer_.accents(beat, in_bar / step));
    const uint32_t strike = next_strike_++;
    const ScheduledEvent events[] = {
        {on_ms, 0, EventType::kNoteOn, note, velocity, 0, held_source_, held_channel(), 0, 0, strike, true},
        {off_ms, 0, EventType::kNoteOff, note, 0, 0, held_source_, held_channel(), 0, 0, strike}};
    scheduler_.schedule_batch(events, 2);
    held_plan_.ahead.push_back({held_next_tick_, on_ms, held_arp_index_});
    held_next_tick_ += step;
    ++held_arp_index_;
  }
  return true;
}

namespace {
// The beat of the bar a strum stands for, or -1. A rhythm often leaves the beat
// itself empty; the strongest strum within a beat is the one that carries it.
int beat_carried(const RhythmPattern& pattern, size_t index) {
  const RhythmHit& hit = pattern.hits[index];
  for (size_t i = 0; i < pattern.num_hits; ++i) {
    const RhythmHit& other = pattern.hits[i];
    if (i == index || other.position / 4 != hit.position / 4) continue;
    if (other.velocity_pct > hit.velocity_pct || (other.velocity_pct == hit.velocity_pct && i < index)) return -1;
  }
  return hit.position / 4 % 4;
}
}  // namespace

bool Engine::plan_strum(uint64_t now_ms, double until) {
  const auto* pattern = get_rhythm_pattern(performer_.strum_rhythm());
  if (!pattern || pattern->num_hits == 0 || held_notes_.empty()) return false;
  const double bar_ticks = pattern->length_16ths * kTicksPerSixteenth;

  while (!held_plan_.ahead.full()) {
    if (held_one_round_ && (held_rhythm_hit_index_ >= pattern->num_hits ||
                            pattern->hits[held_rhythm_hit_index_].position * kTicksPerSixteenth >= kTicksPerBar))
      return false;
    if (held_rhythm_hit_index_ >= pattern->num_hits) {
      held_rhythm_hit_index_ = 0;
      held_next_tick_ += bar_ticks;
    }
    const size_t index = held_rhythm_hit_index_;
    const auto& hit = pattern->hits[index];
    const double tick = held_next_tick_ + hit.position * kTicksPerSixteenth;
    if (tick > until) break;
    ++held_rhythm_hit_index_;

    // Hits missed while the main loop was away stay missed. One that sounded
    // already, from the pulse or by the clock before this one, is not repeated.
    const uint64_t hit_ms = tick_ms(tick);
    if (hit_ms + kLateMs < now_ms || (held_plan_.last_ms && hit_ms < held_plan_.last_ms + kLateMs / 2)) continue;

    // These notes stop before the next hit, or where the pattern loops.
    const double next_tick = index + 1 < pattern->num_hits
        ? held_next_tick_ + pattern->hits[index + 1].position * kTicksPerSixteenth
        : held_next_tick_ + bar_ticks;
    const int accent = performer_.accents(beat_carried(*pattern, index), index) ? Performer::kAccent : 0;
    const uint8_t velocity = static_cast<uint8_t>(
        std::clamp(static_cast<int>(held_velocity_) * hit.velocity_pct / 100 + accent, 1, 127));
    HitEvents batch;
    add_hit(batch, held_notes_, velocity, held_channel(), held_source_, hit_ms, UINT64_MAX,
            performer_.note_length_ms(), tick_ms(next_tick));
    auto first = std::min_element(batch.begin(), batch.end(), [](const ScheduledEvent& a, const ScheduledEvent& b) {
      return a.due_ms < b.due_ms;
    });
    first->head = true;
    const uint64_t due_ms = first->due_ms;
    scheduler_.schedule_batch(batch.data(), batch.size());
    held_plan_.ahead.push_back({held_next_tick_, due_ms, index});
  }
  return true;
}

// Adds one attack of a chord to `batch` as the performer renders it (strum,
// roll, humanize), every voice with its own end: `length_ms` after it starts,
// but not after `end_ms`.
void Engine::add_hit(HitEvents& batch, const ChordNotes& notes, uint8_t velocity, uint8_t channel,
                     app::contract::SourceId source, uint64_t hit_ms, uint64_t max_spread_ms,
                     uint64_t length_ms, uint64_t end_ms) {
  const auto events = performer_.render_step(notes, velocity, channel);
  uint64_t spread_ms = 0;
  for (const auto& ev : events) spread_ms = std::max<uint64_t>(spread_ms, ev.offset_ms);
  const uint32_t strike = next_strike_++;
  for (const auto& ev : events) {
    const uint64_t offset = spread_ms > max_spread_ms ? ev.offset_ms * max_spread_ms / spread_ms : ev.offset_ms;
    const uint64_t on_ms = hit_ms + offset;
    // Never before the note's own start: a rolled or strummed voice can begin
    // after the next hit, and an off that precedes its on is dropped, leaving
    // that voice sounding until release.
    const uint64_t off_ms = std::max(on_ms + 1, std::min(on_ms + length_ms, end_ms));
    batch.push_back({on_ms, 0, EventType::kNoteOn, ev.note, ev.velocity, 0, source, channel, 0, 0, strike});
    batch.push_back({off_ms, 0, EventType::kNoteOff, ev.note, 0, 0, source, channel, 0, 0, strike});
  }
}

void Engine::replan_held() {
  Planned next;
  if (!take_back(held_source_, held_plan_, next)) return;
  held_next_tick_ = next.tick;
  if (held_is_arp_) held_arp_index_ = next.index;
  else held_rhythm_hit_index_ = next.index;
}

void Engine::fall_in_held(double from_tick) {
  if (held_is_arp_) {
    const uint16_t step = get_arp_ticks_per_step(arpeggiator_.rate());
    uint32_t count = static_cast<uint32_t>(std::ceil(from_tick / step));
    // Not within half a step of the last one played.
    while (tick_ms((count - 0.5) * step) < held_plan_.last_ms) ++count;
    held_next_tick_ = static_cast<double>(count) * step;
    held_bar_tick_ = 0.0;
    if ((count ^ held_arp_index_) & 1u) ++held_arp_index_;  // swing the off-beats, not the beats
  } else if (held_is_strum_rhythm_) {
    held_next_tick_ = std::floor(from_tick / kTicksPerBeat) * kTicksPerBeat;
    held_rhythm_hit_index_ = 0;
  }
}

void Engine::reset_held_state() {
  held_active_ = false;
  held_notes_.clear();
  held_plan_ = Plan{};
  held_is_arp_ = false;
  held_arp_sequence_.clear();
  held_arp_index_ = 0;
  held_is_strum_rhythm_ = false;
  held_rhythm_hit_index_ = 0;
  held_one_round_ = false;
}

void Engine::set_performance_mode(PerformanceMode mode) {
  // Same rule: re-applying the current mode must not cut a sounding chord.
  if (mode == performance_mode_) return;
  if (!pulse_active()) scheduler_.all_notes_off(kChordSource);
  release_held();
  performance_mode_ = mode;
}

void Engine::play_chord(size_t step_index) {
  if (step_index >= progression_.steps().size()) return;

  step_index_ = step_index;

  uint64_t now_ms = esp_timer_get_time() / 1000;
  play_step(now_ms);
}

void Engine::begin_held(const ChordNotes& notes, uint8_t velocity, app::contract::SourceId source,
                        bool one_round) {
  reset_held_state();
  held_active_ = true;
  held_source_ = source;
  held_velocity_ = velocity;
  held_next_tick_ = tick_now();  // the first step sounds with the key, wherever the beat is
  held_bar_tick_ = held_next_tick_;
  held_one_round_ = one_round;
  held_is_arp_ = plays_pattern() && performance_mode_ == PerformanceMode::kArp;
  held_is_strum_rhythm_ = plays_pattern() && performance_mode_ == PerformanceMode::kStrum;
  set_held_chord(notes);
}

void Engine::set_held_chord(const ChordNotes& notes) {
  held_notes_ = notes;
  if (held_is_arp_) held_arp_sequence_ = generate_arp_sequence(notes);
}

// A key is heard at once, whatever the clock does. A pattern plays its first
// step here; the others wait for their beat.
void Engine::sound_held() {
  const uint64_t started_ms = esp_timer_get_time() / 1000;
  if (held_is_arp_) {
    plan_arp(started_ms, held_next_tick_);
    return;
  }
  if (held_is_strum_rhythm_) {
    double first = held_next_tick_;
    if (!clock_follows()) {  // nor does it wait out the rest a rhythm may begin with
      const double rest = get_rhythm_pattern(performer_.strum_rhythm())->hits[0].position * kTicksPerSixteenth;
      held_next_tick_ -= rest;
      first = held_next_tick_ + rest;
    }
    plan_strum(started_ms, first);
    return;
  }
  // Schedule note-ons only; note-offs come on release.
  const auto note_events = performer_.render_step(held_notes_, held_velocity_, held_channel());
  util::FixedVec<ScheduledEvent, 32> batch;
  for (const auto& ev : note_events) {
    batch.push_back(ScheduledEvent{started_ms + ev.offset_ms, 0, EventType::kNoteOn, ev.note, ev.velocity, 0,
                                   held_source_, held_channel()});
  }
  if (!scheduler_.schedule_batch(batch.data(), batch.size())) invalidate_source(held_source_);
}

void Engine::trigger_step(size_t step_index, TriggerMode mode) {
  if (step_index >= progression_.steps().size()) return;
  const bool was_held = held_active_ && held_source_ == kChordSource;
  reset_held_state();
  step_index_ = step_index;
  held_step_index_ = step_index;
  if (!router_) return;

  const bool pulsing = pulse_running();
  // One round of a pattern is played on the clock like a held one. With an
  // external master stopped or silent there is no clock to play it on.
  const bool one_round = mode == TriggerMode::kOneShot && !pulsing && plays_pattern() && clock_follows();
  if (mode == TriggerMode::kOneShot && !pulsing && !one_round) {
    play_step(esp_timer_get_time() / 1000);
  } else {
    // Replace only the chord source. Lead/joystick owners have independent
    // lifetimes, and under a pulse the old chord rings on to the next hit.
    if (!pulsing) scheduler_.all_notes_off(kChordSource);
    // A single shot has no key whose release would end that chord.
    else if (mode == TriggerMode::kOneShot && was_held) scheduler_.cut(kChordSource, pulse_first_strike_);
    failed_sources_.fetch_and(~(1u << kChordSource));  // refusals of the chord before this one
    const auto notes = strike_voicing(step_index);
    if (mode == TriggerMode::kHeld || one_round) {
      begin_held(notes, progression_.steps()[step_index].velocity, kChordSource, one_round);
      if (!pulsing) sound_held();
    }
    if (pulsing) {
      pulse_step_index_ = step_index;
      set_pulse_chord(notes);
    }
  }
  collect_admission_failures();
}

void Engine::play_notes(const std::vector<uint8_t>& notes, uint8_t velocity,
                        TriggerMode mode) {
  if (!router_ || notes.empty()) return;

  reset_held_state();
  scheduler_.all_notes_off(kLeadSource);

  if (mode == TriggerMode::kHeld) {
    begin_held(notes, velocity, kLeadSource);
    sound_held();
    collect_admission_failures();
    return;
  }

  // OneShot mode.
  if (plays_pattern() && clock_follows()) {
    begin_held(notes, velocity, kLeadSource, true);
    sound_held();
    return;
  }
  const uint64_t now_ms = esp_timer_get_time() / 1000;
  const uint16_t note_len = performer_.note_length_ms();
  util::FixedVec<ScheduledEvent, 2 * kMaxChordNotes> batch;
  if (performance_mode_ == PerformanceMode::kArp && arpeggiator_.enabled()) {
    // render_arp embeds gate-timed note-offs (velocity==0); dispatch directly.
    for (const auto& ev : render_arp_round(notes, now_ms, velocity, lead_channel_)) {
      batch.push_back(ScheduledEvent{now_ms + ev.offset_ms, 0,
                                     ev.velocity > 0 ? EventType::kNoteOn : EventType::kNoteOff, ev.note,
                                     ev.velocity, 0, kLeadSource, lead_channel_});
    }
  } else {
    for (const auto& ev : performer_.render_step(notes, velocity, lead_channel_)) {
      batch.push_back(ScheduledEvent{now_ms + ev.offset_ms, 0, EventType::kNoteOn, ev.note, ev.velocity, 0, kLeadSource, lead_channel_});
      batch.push_back(ScheduledEvent{now_ms + ev.offset_ms + note_len, 0, EventType::kNoteOff, ev.note, 0, 0, kLeadSource, lead_channel_});
    }
  }
  if (!scheduler_.schedule_batch(batch.data(), batch.size()))
    scheduler_.invalidate_source(kLeadSource);
}

void Engine::release_held() {
  if (!held_active_) return;
  const auto source = held_source_;
  reset_held_state();
  // Under a pulse only what the key itself left ringing ends.
  if (pulse_active() && source == kChordSource) scheduler_.cut(kChordSource, pulse_first_strike_);
  else scheduler_.all_notes_off(source);
}

}  // namespace engine
