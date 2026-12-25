// Tests: what the engine plays in time while the joystick moves - morph, harp,
// pulse, solo - and the held arpeggio and strum that share its timing.
//
// The rig runs the MIDI timer every millisecond and the main loop at an uneven
// pace, up to 100 ms apart, as a screen refresh makes it on the device. What
// it records is the wire: every Note On and Off with the time it was sent.
#include "../framework.h"
#include "engine/engine.h"
#include "esp_log.h"
#include "midi/router.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using engine::ClockMode;
using engine::ClockSource;
using engine::Engine;
using engine::TriggerMode;

struct Wire : midi::TransportSink {
  struct Msg { bool on; uint8_t ch, note, vel; uint64_t ms; };
  std::vector<Msg> msgs;
  std::map<std::pair<int, int>, int> ringing;  // (channel, note) -> attacks not ended
  int overlaps = 0;  // Note On for a note already on: a synth would lose count

  void send_note_on(uint8_t ch, uint8_t n, uint8_t v) override {
    msgs.push_back({true, ch, n, v, g_test_time_us / 1000});
    if (++ringing[{ch, n}] > 1) ++overlaps;
  }
  void send_note_off(uint8_t ch, uint8_t n, uint8_t) override {
    msgs.push_back({false, ch, n, 0, g_test_time_us / 1000});
    ringing[{ch, n}] = 0;
  }
  void send_pitch_bend(uint8_t, int16_t) override {}
  void send_control_change(uint8_t, uint8_t, uint8_t) override {}

  std::set<int> sounding(int channel) const {
    std::set<int> notes;
    for (const auto& [key, count] : ringing) if (count > 0 && key.first == channel) notes.insert(key.second);
    return notes;
  }
  bool silent() const { return std::none_of(ringing.begin(), ringing.end(), [](const auto& r) { return r.second > 0; }); }
  std::vector<Msg> ons(int channel) const {
    std::vector<Msg> out;
    for (const auto& m : msgs) if (m.on && m.ch == channel) out.push_back(m);
    return out;
  }
  // The distinct times something was struck on a channel.
  std::vector<uint64_t> attacks(int channel) const {
    std::vector<uint64_t> out;
    for (const auto& m : ons(channel)) if (out.empty() || out.back() != m.ms) out.push_back(m.ms);
    return out;
  }
};

constexpr int kChordCh = 2;
constexpr int kLeadCh = 5;

struct Rig {
  midi::Router router;
  Wire wire;
  Engine eng;
  uint64_t next_loop_us = 0;
  size_t gap = 0;
  // External master: ticks at this interval while > 0.
  double master_tick_us = 0.0;
  double next_master_us = 0.0;
  uint64_t start_us;

  explicit Rig(float bpm = 120.0f) {
    g_test_time_us = 5'000'000;
    start_us = g_test_time_us;
    router.register_sink(&wire);
    eng.begin();
    eng.set_router(&router);
    eng.set_channel(kChordCh);
    eng.set_lead_channel(kLeadCh);
    eng.set_key("C");
    eng.set_scale("Major");
    eng.set_bpm(bpm);
    eng.performer().set_humanize_ms(0);
    eng.performer().set_strum_ms(0);
    std::vector<engine::ProgressionStep> steps;
    const char* qualities[] = {"maj", "min", "min", "maj", "maj", "min", "dim"};
    for (uint8_t d = 0; d < 7; ++d) {
      engine::ProgressionStep step{};
      step.scale_degree = static_cast<uint8_t>(d + 1);
      step.chord_quality = qualities[d];
      step.velocity = 100;
      steps.push_back(step);
    }
    eng.progression().set_steps(steps);
    eng.loop();  // the clock starts here, at tick 0
  }

  uint64_t now() const { return g_test_time_us / 1000; }
  uint64_t start() const { return start_us / 1000; }

  // One main-loop pass; what a key or stick handler does comes right before.
  void loop() { eng.loop(); }

  void run(uint32_t ms) {
    static constexpr uint32_t kGaps[] = {3, 10, 90, 4, 25, 100, 2, 60, 7, 13};
    for (uint32_t i = 0; i < ms; ++i) {
      g_test_time_us += 1000;
      while (master_tick_us > 0 && next_master_us <= static_cast<double>(g_test_time_us)) {
        eng.midi_clock().feed_byte(0xF8, ClockSource::kUsb);
        next_master_us += master_tick_us;
      }
      esp_timer_fire_pending();
      if (g_test_time_us >= next_loop_us) {
        eng.loop();
        next_loop_us = g_test_time_us + kGaps[gap++ % 10] * 1000;
      }
    }
  }
  void hold(size_t step) { eng.trigger_step(step, TriggerMode::kHeld); eng.loop(); }

  void start_master(float bpm, ClockMode mode) {
    eng.midi_clock().set_mode(mode);
    master_tick_us = 60'000'000.0 / (bpm * 24.0);
    next_master_us = static_cast<double>(g_test_time_us) + master_tick_us;
    run(400);
    eng.midi_clock().feed_byte(0xFA, ClockSource::kUsb);
    start_us = static_cast<uint64_t>(next_master_us);  // the next tick is the downbeat
  }
};

using Notes = std::set<int>;

// Distance in ms from `at` to the nearest of the pattern's hits.
double off_beat_ms(uint64_t at_ms, uint64_t start_us, double bpm, const engine::PulsePattern& pattern) {
  const double tick = (at_ms * 1000.0 - start_us) / (60'000'000.0 / (bpm * 24.0));
  double best = 1e9;
  for (int cycle = static_cast<int>(tick / pattern.length) - 1; cycle <= tick / pattern.length + 1; ++cycle)
    for (int i = 0; i < pattern.num_hits; ++i)
      best = std::min(best, std::fabs(tick - (cycle * pattern.length + pattern.hits[i].tick)));
  return best * 60'000.0 / (bpm * 24.0);
}

engine::SoloHarmony harmony(std::initializer_list<int> chord,
                            std::initializer_list<int> scale = {0, 2, 4, 5, 7, 9, 11}) {
  engine::SoloHarmony h;
  for (int pc : chord) h.chord[h.chord_count++] = static_cast<uint8_t>(pc);
  for (int pc : scale) h.scale[h.scale_count++] = static_cast<uint8_t>(pc);
  return h;
}

engine::SoloControl soloing(app::SoloSpeed speed = app::SoloSpeed::kSixteenth) {
  engine::SoloControl c;
  c.active = true;
  c.x = 0.8f;  // busy
  c.intensity = 0.8f;
  c.speed = speed;
  return c;
}

// --- Morph -------------------------------------------------------------------

void morph_moves_only_the_notes_that_differ() {
  Rig r;
  r.hold(0);
  r.run(200);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
  r.wire.msgs.clear();

  r.eng.modifier().set_quality("min");
  ASSERT_TRUE(r.eng.morph_held());
  r.run(20);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 63, 67}));
  ASSERT_EQ(r.wire.msgs.size(), size_t(2));  // E off, Eb on; C and G were left alone

  r.eng.modifier().reset_quality();
  ASSERT_TRUE(r.eng.morph_held());
  r.run(20);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
  ASSERT_EQ(r.wire.msgs.size(), size_t(4));

  // Asking again with nothing changed is silent.
  ASSERT_TRUE(r.eng.morph_held());
  r.run(20);
  ASSERT_EQ(r.wire.msgs.size(), size_t(4));

  r.eng.release_held();
  ASSERT_TRUE(r.wire.silent());
}

void morph_without_a_held_chord_plays_nothing() {
  Rig r;
  r.eng.modifier().set_quality("min");
  ASSERT_FALSE(r.eng.morph_held());
  r.eng.trigger_step(0, TriggerMode::kOneShot);
  r.run(1000);
  r.wire.msgs.clear();
  r.eng.modifier().set_quality("maj7");
  ASSERT_FALSE(r.eng.morph_held());
  r.run(100);
  ASSERT_TRUE(r.wire.msgs.empty());
}

void morph_is_the_same_whatever_came_before_and_leads_back_home() {
  // The fifth degree as the first chord sounds in root position, outside the
  // register voice leading keeps later chords in. Morphs must stay with it.
  for (auto leading : {engine::VoiceLeading::kOff, engine::VoiceLeading::kSmooth, engine::VoiceLeading::kCommon}) {
    const char* qualities[] = {"min", "dom7", "sus4", "maj7", "sus2", "dim", "aug", "dom9"};
    std::map<std::string, Notes> direct;
    Notes home;
    for (const char* q : qualities) {
      Rig r;
      r.eng.modifier().set_voice_leading(leading);
      r.hold(4);
      r.run(50);
      home = r.wire.sounding(kChordCh);
      r.eng.modifier().set_quality(q);
      r.eng.morph_held();
      r.run(50);
      direct[q] = r.wire.sounding(kChordCh);
    }
    Rig r;
    r.eng.modifier().set_voice_leading(leading);
    r.hold(4);
    r.run(50);
    for (const char* q : qualities) {
      r.eng.modifier().set_quality(q);
      r.eng.morph_held();
      r.run(30);
      ASSERT_TRUE(r.wire.sounding(kChordCh) == direct[q]);
    }
    r.eng.modifier().reset_quality();
    r.eng.morph_held();
    r.run(30);
    ASSERT_TRUE(r.wire.sounding(kChordCh) == home);
    ASSERT_TRUE(home == (Notes{67, 71, 74}));
    ASSERT_TRUE(direct["min"] == (Notes{67, 70, 74}));
    ASSERT_EQ(r.wire.overlaps, 0);
  }
}

void morph_during_a_slow_strum_leaves_one_clean_chord() {
  Rig r;
  r.eng.performer().set_strum_ms(40);
  r.hold(0);
  r.run(50);  // C and E are out, G is still to come
  r.eng.modifier().set_quality("sus4");
  ASSERT_TRUE(r.eng.morph_held());
  r.run(200);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 65, 67}));
  r.eng.release_held();
  r.run(200);
  ASSERT_TRUE(r.wire.silent());
}

void morph_carries_a_running_arpeggio_into_the_new_chord() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.eng.arpeggiator().set_rate(engine::ArpRate::kSixteenth);
  r.eng.arpeggiator().set_gate_percent(90);
  r.hold(0);
  r.run(1000);
  const uint64_t at = r.now();
  r.eng.modifier().set_quality("dim");
  ASSERT_TRUE(r.eng.morph_held());
  r.run(1000);
  std::set<int> after;
  for (const auto& m : r.wire.ons(kChordCh)) if (m.ms > at) after.insert(m.note);
  ASSERT_TRUE(after == (Notes{60, 63, 66}));
  // The rhythm did not notice: a step every 125 ms from first to last.
  const auto attacks = r.wire.attacks(kChordCh);
  ASSERT_GE(attacks.size(), size_t(16));
  for (size_t i = 1; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - attacks[0], i * 125.0, 1.0);
  r.eng.release_held();
  r.run(500);
  ASSERT_TRUE(r.wire.silent());
  ASSERT_EQ(r.wire.overlaps, 0);
}

void morph_carries_a_strum_rhythm_into_the_new_chord() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kStrum);
  r.eng.performer().set_strum_rhythm(engine::StrumRhythm::kFunk);
  r.eng.performer().set_note_length_ms(200);
  r.hold(0);
  r.run(900);
  const uint64_t at = r.now();
  r.eng.modifier().set_quality("sus2");
  ASSERT_TRUE(r.eng.morph_held());
  r.run(1100);
  std::set<int> after;
  for (const auto& m : r.wire.ons(kChordCh)) if (m.ms > at) after.insert(m.note);
  ASSERT_TRUE(after == (Notes{60, 62, 67}));
  r.eng.release_held();
  r.run(500);
  ASSERT_TRUE(r.wire.silent());
}

// --- Harp --------------------------------------------------------------------

void a_pluck_ends_by_itself_and_restrikes_while_it_rings() {
  Rig r;
  r.eng.pluck(72, 90, 0, 300);
  r.run(100);
  r.eng.pluck(72, 100, 0, 300);
  r.run(250);  // past the end of the first pluck: the second still rings
  ASSERT_TRUE(r.wire.sounding(kLeadCh) == (Notes{72}));
  r.run(100);
  ASSERT_TRUE(r.wire.silent());
  ASSERT_EQ(r.wire.ons(kLeadCh).size(), size_t(2));
  ASSERT_EQ(r.wire.overlaps, 0);
  ASSERT_EQ(r.wire.msgs.back().ms - r.start(), 400u);
}

void harp_sweeps_lose_no_string_and_no_ending() {
  Rig r;
  r.hold(0);
  r.run(100);
  static constexpr uint8_t kStrings[] = {72, 74, 76, 79, 81, 84, 86, 88, 91, 93, 96, 98};
  size_t plucked = 0;
  // Three seconds of sweeping up and down, 12 strings in 100 ms, left to ring.
  for (int sweep = 0; sweep < 30; ++sweep) {
    for (int i = 0; i < 12; ++i) {
      r.eng.pluck(kStrings[sweep % 2 ? 11 - i : i], 80, 0, 16000);
      ++plucked;
      r.run(i % 3 == 0 ? 9 : 8);
    }
  }
  ASSERT_EQ(r.wire.ons(kLeadCh).size(), plucked);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));  // untouched
  ASSERT_EQ(r.wire.sounding(kLeadCh).size(), size_t(12));
  r.run(16100);
  ASSERT_TRUE(r.wire.sounding(kLeadCh).empty());
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
  ASSERT_EQ(r.wire.overlaps, 0);
}

void a_whole_sweep_in_one_pass_is_spread_by_its_delays() {
  Rig r;
  for (int pass = 0; pass < 20; ++pass) {  // far more than a hand can do
    for (uint8_t i = 0; i < 12; ++i)
      r.eng.pluck(static_cast<uint8_t>(60 + i + pass), 80, static_cast<uint16_t>(i * 13), 12000);
    r.run(10);
  }
  r.run(400);
  ASSERT_LE(r.wire.sounding(kLeadCh).size(), size_t(16));
  ASSERT_GE(r.wire.ons(kLeadCh).size(), size_t(30));
  r.run(13000);
  ASSERT_TRUE(r.wire.silent());
}

void twelve_strings_plucked_in_one_pass_all_sound_and_all_end() {
  Rig r;
  r.hold(0);
  r.run(100);
  // As the joystick asks: staggered up to 150 ms, ringing for up to a minute.
  for (uint8_t i = 0; i < 12; ++i)
    r.eng.pluck(static_cast<uint8_t>(72 + i), 80, static_cast<uint16_t>(std::min(i * 14, 150)), static_cast<uint16_t>(60000 - i * 1000));
  r.run(200);
  ASSERT_EQ(r.wire.ons(kLeadCh).size(), size_t(12));
  ASSERT_EQ(r.wire.sounding(kLeadCh).size(), size_t(12));
  r.run(48'000);
  ASSERT_EQ(r.wire.sounding(kLeadCh).size(), size_t(12));
  r.run(12'500);
  ASSERT_TRUE(r.wire.sounding(kLeadCh).empty());
  ASSERT_EQ(std::count_if(r.wire.msgs.begin(), r.wire.msgs.end(),
                          [](const auto& m) { return !m.on && m.ch == kLeadCh; }), 12);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
}

void a_pluck_can_play_on_any_channel() {
  Rig r;
  r.eng.pluck(72, 80, 0, 500);
  r.eng.pluck(72, 80, 0, 900, kChordCh);
  r.eng.pluck(74, 80, 0, 900, 0);  // channel 1 on the wire
  r.run(20);
  ASSERT_TRUE(r.wire.sounding(kLeadCh) == (Notes{72}));
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{72}));
  ASSERT_TRUE(r.wire.sounding(0) == (Notes{74}));
  // The same string on two channels is two strings: neither cuts the other.
  r.run(600);
  ASSERT_TRUE(r.wire.sounding(kLeadCh).empty());
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{72}));
  r.run(400);
  ASSERT_TRUE(r.wire.silent());
  // Moving the chord channel leaves nothing behind on the old one.
  r.eng.pluck(72, 80, 0, 5000, kChordCh);
  r.run(20);
  r.eng.set_channel(7);
  ASSERT_TRUE(r.wire.silent());
}

void a_string_the_chord_already_holds_is_still_heard() {
  // Factory settings put chords and joystick on the same channel.
  Rig r;
  r.eng.set_lead_channel(kChordCh);
  r.hold(0);
  r.run(100);
  r.wire.msgs.clear();
  r.eng.pluck(64, 90, 0, 200);
  r.run(50);
  ASSERT_EQ(r.wire.ons(kChordCh).size(), size_t(1));
  ASSERT_EQ(r.wire.overlaps, 0);
  r.run(400);  // the string has ended; the chord has not
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
  r.eng.release_held();
  ASSERT_TRUE(r.wire.silent());
}

void harp_over_a_big_chord_fits_with_usb_and_bluetooth_connected() {
  Rig r;
  Wire second;
  struct Sink : engine::NoteLedgerSink {
    midi::Router& router;
    explicit Sink(midi::Router& to) : router(to) {}
    void note_on(uint8_t route, uint8_t c, uint8_t n, uint8_t v) override { router.route_note_on(1u << route, c, n, v); }
    void note_off(uint8_t route, uint8_t c, uint8_t n) override { router.route_note_off(1u << route, c, n, 0); }
  } sink(r.router);
  engine::NoteLedger ledger(&sink);
  r.router.register_sink(&second);
  r.eng.set_note_ledger(&ledger);
  r.eng.set_route_mask(3);
  r.eng.modifier().set_quality("dom13");
  r.hold(0);
  r.run(50);
  for (uint8_t i = 0; i < 12; ++i) r.eng.pluck(static_cast<uint8_t>(84 + i), 80, i, 3000);
  r.run(100);
  for (const Wire* w : {&r.wire, &second}) {
    ASSERT_EQ(w->sounding(kChordCh).size(), size_t(6));
    ASSERT_EQ(w->sounding(kLeadCh).size(), size_t(12));
  }
  ASSERT_EQ(r.eng.active_notes().size(), size_t(18));  // each note once, not once per transport
  r.eng.all_notes_off();
  ASSERT_TRUE(r.wire.silent());
  ASSERT_TRUE(second.silent());
}

// --- Pulse -------------------------------------------------------------------

void every_pulse_is_on_the_beat_and_lets_go_before_the_next_hit() {
  for (uint8_t direction = 0; direction < engine::kPulsePatternCount; ++direction) {
    const auto& pattern = engine::pulse_pattern(direction);
    Rig r(97.0f);
    r.run(333);
    r.hold(0);
    r.run(170);
    r.wire.msgs.clear();
    r.eng.pulse_start(direction, 0, 100);
    ASSERT_TRUE(r.eng.pulse_active());
    r.run(8000);
    const auto attacks = r.wire.attacks(kChordCh);
    const double bars = 8000.0 / (60'000.0 / 97.0 * 4);
    ASSERT_NEAR(attacks.size(), bars * 96 / pattern.length * pattern.num_hits, 2.0);
    for (uint64_t at : attacks) ASSERT_LE(off_beat_ms(at, r.start_us, 97.0, pattern), 1.01);
    // Every note between two hits is released before the later one.
    std::map<int, uint64_t> on_at;
    for (const auto& m : r.wire.msgs) {
      if (m.on) on_at[m.note] = m.ms;
      else if (on_at.count(m.note)) ASSERT_LE(m.ms - on_at[m.note], uint64_t(pattern.gate * 60'000 / (97 * 24) + 2));
    }
    ASSERT_EQ(r.wire.overlaps, 0);
    r.eng.release_held();
    r.eng.pulse_stop();
    r.run(1000);
    ASSERT_TRUE(r.wire.silent());
  }
}

void changing_pulse_direction_keeps_the_beat() {
  Rig r;
  r.eng.pulse_start(2, 0, 100);
  for (int i = 0; i < 40; ++i) {
    const uint8_t direction = static_cast<uint8_t>(i * 3 % 8);
    r.eng.pulse_start(direction, 0, 100);
    const size_t before = r.wire.attacks(kChordCh).size();
    r.run(static_cast<uint32_t>(311 + i * 17));
    const auto attacks = r.wire.attacks(kChordCh);
    for (size_t n = before; n < attacks.size(); ++n)
      ASSERT_LE(off_beat_ms(attacks[n], r.start_us, 120.0, engine::pulse_pattern(direction)), 1.01);
  }
  const auto attacks = r.wire.attacks(kChordCh);
  ASSERT_GE(attacks.size(), size_t(80));
  for (size_t n = 1; n < attacks.size(); ++n) ASSERT_GE(attacks[n] - attacks[n - 1], 40u);  // nothing hit twice
  r.eng.pulse_stop();
  r.run(1000);
  ASSERT_TRUE(r.wire.silent());
}

void pulse_loudness_follows_the_stick_without_extra_attacks() {
  Rig r;
  r.eng.pulse_start(1, 0, 40);  // eighths
  for (int i = 0; i < 200; ++i) {
    r.eng.pulse_start(1, 0, static_cast<uint8_t>(40 + i / 3));
    r.run(20);
  }
  ASSERT_NEAR(r.wire.attacks(kChordCh).size(), 16, 1);
  const auto ons = r.wire.ons(kChordCh);
  ASSERT_LT(ons.front().vel, 50);
  ASSERT_GT(ons[ons.size() - 4].vel, 65);
}

void a_new_chord_under_a_pulse_waits_for_the_next_hit() {
  Rig r;
  r.hold(0);
  r.run(100);
  r.eng.pulse_start(2, 0, 100);  // quarters
  r.run(1650);
  const uint64_t pressed = r.now();
  r.eng.trigger_step(3, TriggerMode::kHeld);
  r.eng.pulse_start(2, 3, 100);
  r.loop();
  r.run(1000);
  for (const auto& m : r.wire.ons(kChordCh)) {
    if (m.ms <= pressed) continue;
    ASSERT_LE(off_beat_ms(m.ms, r.start_us, 120.0, engine::pulse_pattern(2)), 1.01);
    ASSERT_TRUE(m.note % 12 == 5 || m.note % 12 == 9 || m.note % 12 == 0);  // F major
  }
  ASSERT_EQ(r.wire.overlaps, 0);

  // Key up: the pulse belongs to the stick and goes on.
  r.eng.release_held();
  r.wire.msgs.clear();
  r.run(2000);
  ASSERT_NEAR(r.wire.attacks(kChordCh).size(), 4, 1);
  r.eng.pulse_stop();
  r.run(600);
  ASSERT_TRUE(r.wire.silent());
}

// A player lands on the beat, or a hair behind it, but the hit was planned
// before. The new chord takes the beat over instead of missing it.
void a_chord_just_behind_the_beat_takes_the_beat_over() {
  for (const uint16_t strum : {0, 20}) {  // ms from one note to the next
    for (const uint32_t late : {0u, 4u, 30u, 80u}) {
      Rig r;
      r.eng.performer().set_strum_ms(strum);
      r.hold(0);
      r.eng.pulse_start(2, 0, 100);  // quarters
      r.run(1500 + late);
      const uint64_t pressed = r.now();
      const uint8_t loud = r.wire.ons(kChordCh).back().vel;
      r.wire.msgs.clear();
      r.hold(3);
      r.eng.pulse_start(2, 3, 100);
      r.run(2 * strum + 100);
      ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 65, 69}));
      const auto now = r.wire.ons(kChordCh);
      ASSERT_EQ(now.size(), size_t(3));
      for (const auto& m : now) {
        ASSERT_LE(m.ms, pressed + 2 * strum + 2);
        ASSERT_NEAR(m.vel, loud, 1);
      }
      ASSERT_EQ(r.wire.overlaps, 0);
      // The beat itself has not moved.
      r.run(1200);
      const auto attacks = r.wire.ons(kChordCh);
      ASSERT_EQ(attacks.size(), size_t(9));
      ASSERT_NEAR(attacks[3].ms, r.start() + 2000, 1);
      r.eng.release_held();
      r.eng.pulse_stop();
      r.run(600);
      ASSERT_TRUE(r.wire.silent());
    }
  }
}

void a_chord_between_two_hits_does_not_sound_off_the_beat() {
  {  // well behind the beat
    Rig r;
    r.eng.pulse_start(2, 0, 100);
    r.run(1650);
    r.wire.msgs.clear();
    r.eng.pulse_start(2, 3, 100);
    r.run(300);
    ASSERT_TRUE(r.wire.ons(kChordCh).empty());
  }
  {  // sixteenths at 170 BPM, 88 ms apart: nearer to the next hit than to the last
    Rig r(170.0f);
    r.eng.pulse_start(0, 0, 100);
    int direction = -1;
    for (uint8_t d = 0; d < engine::kPulsePatternCount; ++d)
      if (std::string(engine::pulse_pattern(d).name) == "1/16") direction = d;
    ASSERT_GE(direction, 0);
    r.eng.pulse_start(static_cast<uint8_t>(direction), 0, 100);
    r.run(1000);
    while (off_beat_ms(r.now(), r.start_us, 170.0, engine::pulse_pattern(static_cast<uint8_t>(direction))) < 40) r.run(1);
    r.run(8);  // past the middle
    for (int i = 0; i < 12; ++i) {
      r.eng.pulse_start(static_cast<uint8_t>(direction), i % 2 ? 0 : 3, 100);
      r.run(353);
    }
    for (uint64_t at : r.wire.attacks(kChordCh))
      ASSERT_LE(off_beat_ms(at, r.start_us, 170.0, engine::pulse_pattern(static_cast<uint8_t>(direction))), 1.01);
  }
}

void rolling_from_key_to_key_keeps_the_beat() {
  // The old key goes up a moment before the new one goes down, or after it.
  for (const bool gap : {true, false}) {
    Rig r;
    r.hold(0);
    r.eng.pulse_start(2, 0, 100);  // quarters
    r.run(730);
    size_t held = 0;
    for (size_t step : {3, 4, 5, 0}) {
      if (gap) { r.eng.release_held(); r.run(35); }
      ASSERT_TRUE(r.eng.pulse_active());
      r.eng.trigger_step(step, TriggerMode::kHeld);
      r.eng.pulse_start(2, step, 100);
      r.run(1000);
      held = step;
    }
    ASSERT_EQ(held, size_t(0));
    const auto attacks = r.wire.attacks(kChordCh);
    for (size_t i = 2; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - attacks[i - 1], 500, 1);
    for (size_t i = 1; i < attacks.size(); ++i) ASSERT_NEAR((attacks[i] - r.start()) % 500, 0, 1);
    ASSERT_GE(attacks.size(), size_t(9));
    ASSERT_EQ(r.wire.overlaps, 0);
    r.eng.release_held();
    r.eng.pulse_stop();
    r.run(500);
    ASSERT_TRUE(r.wire.silent());
  }
}

void a_key_released_before_the_first_hit_stops_ringing() {
  Rig r;
  r.run(520);
  r.hold(0);
  r.run(30);
  r.eng.pulse_start(2, 0, 100);  // next hit 450 ms away
  r.run(50);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
  r.eng.release_held();
  ASSERT_TRUE(r.wire.silent());
  r.run(500);
  ASSERT_EQ(r.wire.attacks(kChordCh).size(), size_t(2));
}

void a_pulse_stopped_before_its_first_hit_leaves_nothing_ringing() {
  Rig r;
  r.run(520);
  r.hold(0);
  r.run(30);
  r.eng.pulse_start(2, 0, 100);  // next hit 450 ms away
  r.run(50);
  r.eng.trigger_step(3, TriggerMode::kOneShot);  // the pulse is to play this one
  r.run(50);
  r.eng.pulse_stop();
  r.run(1000);
  ASSERT_TRUE(r.wire.silent());
}

void a_held_chord_sustains_again_after_the_pulse() {
  for (uint32_t at : {1100u, 1450u}) {  // while a hit rings, and between two
    Rig r;
    r.hold(0);
    r.run(100);
    r.eng.pulse_start(2, 0, 100);
    r.run(at);
    r.eng.pulse_stop();
    ASSERT_FALSE(r.eng.pulse_active());
    r.run(20);
    ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{60, 64, 67}));
    r.wire.msgs.clear();
    r.run(3000);
    ASSERT_TRUE(r.wire.msgs.empty());
    r.eng.release_held();
    ASSERT_TRUE(r.wire.silent());
  }
}

void a_pulse_borrows_the_arpeggio_and_gives_it_back() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.hold(0);
  r.run(700);
  r.eng.pulse_start(2, 0, 100);
  r.run(2000);
  // Block chords only: three notes at every attack after the first hit.
  const auto attacks = r.wire.attacks(kChordCh);
  for (uint64_t at : attacks)
    if (at > r.start() + 1000)
      ASSERT_EQ(std::count_if(r.wire.msgs.begin(), r.wire.msgs.end(),
                              [&](const auto& m) { return m.on && m.ms == at; }), 3);
  r.eng.pulse_stop();
  r.wire.msgs.clear();
  r.run(2000);
  const auto again = r.wire.attacks(kChordCh);
  ASSERT_NEAR(again.size(), 8, 1);
  for (uint64_t at : again) ASSERT_NEAR((at - r.start()) % 250, 0, 1);
  r.eng.release_held();
  r.run(500);
  ASSERT_TRUE(r.wire.silent());
}

void a_pulse_plays_with_the_master_and_stops_with_it() {
  for (auto mode : {ClockMode::kExternal, ClockMode::kAuto}) {
    Rig r;
    r.start_master(93.0f, mode);
    r.run(150);  // the master's downbeat has come and been noticed
    r.eng.pulse_start(0, 0, 100);  // triplets
    r.run(6000);
    const auto attacks = r.wire.attacks(kChordCh);
    ASSERT_GE(attacks.size(), size_t(24));
    for (uint64_t at : attacks) ASSERT_LE(off_beat_ms(at, r.start_us, 93.0, engine::pulse_pattern(0)), 2.5);
    ASSERT_EQ(r.eng.pulse_tick(), r.eng.midi_clock().snapshot().position % 24);

    r.eng.midi_clock().feed_byte(0xFC, ClockSource::kUsb);
    r.run(120);
    ASSERT_TRUE(r.wire.silent());
    r.wire.msgs.clear();
    r.run(1500);  // the master keeps its clock running, as most do
    ASSERT_TRUE(r.wire.msgs.empty());

    // Start again: from the new downbeat.
    r.eng.midi_clock().feed_byte(0xFA, ClockSource::kUsb);
    r.start_us = static_cast<uint64_t>(r.next_master_us);
    r.run(3000);
    ASSERT_GE(r.wire.attacks(kChordCh).size(), size_t(12));
    for (uint64_t at : r.wire.attacks(kChordCh)) {
      if (at < r.start_us / 1000 + 100) continue;  // the downbeat itself may come a loop pass late
      ASSERT_LE(off_beat_ms(at, r.start_us, 93.0, engine::pulse_pattern(0)), 2.5);
    }
  }
}

void a_silent_master_is_not_followed_past_the_lookahead() {
  Rig r;
  r.start_master(120.0f, ClockMode::kExternal);
  r.eng.pulse_start(7, 0, 100);
  r.eng.solo_update(soloing(), harmony({0, 4, 7}));
  r.run(3000);
  r.master_tick_us = 0;  // the cable is pulled
  const uint64_t pulled = r.now();
  r.run(1500);
  ASSERT_LE(r.wire.attacks(kChordCh).back(), pulled + 200);
  ASSERT_LE(r.wire.attacks(kLeadCh).back(), pulled + 200);
  ASSERT_TRUE(r.wire.silent());
}

// --- Solo --------------------------------------------------------------------

void solo_notes_land_on_the_grid_whatever_the_main_loop_does() {
  Rig r(104.0f);
  r.run(77);
  r.eng.solo_update(soloing(), harmony({0, 4, 7}));
  ASSERT_TRUE(r.eng.solo_active());
  for (int i = 0; i < 100; ++i) {
    r.eng.solo_update(soloing(), harmony({0, 4, 7}));
    r.run(50);
  }
  const auto ons = r.wire.ons(kLeadCh);
  ASSERT_GE(ons.size(), size_t(15));  // the player leaves about half the steps silent
  const double sixteenth = 60'000.0 / 104.0 / 4;
  for (const auto& m : ons) {
    const double steps = (m.ms - r.start_us / 1000.0) / sixteenth;
    ASSERT_NEAR(steps * sixteenth, std::round(steps) * sixteenth, 1.01);
  }
  ASSERT_TRUE(r.wire.ons(kChordCh).empty());
  ASSERT_EQ(r.wire.overlaps, 0);
  ASSERT_LE(r.wire.sounding(kLeadCh).size(), size_t(1));

  auto idle = soloing();
  idle.active = false;
  r.eng.solo_update(idle, harmony({0, 4, 7}));
  ASSERT_FALSE(r.eng.solo_active());
  r.run(4000);
  ASSERT_TRUE(r.wire.silent());
  r.wire.msgs.clear();
  for (int i = 0; i < 20; ++i) { r.eng.solo_update(idle, harmony({0, 4, 7})); r.run(50); }
  ASSERT_TRUE(r.wire.msgs.empty());
}

void a_solo_turns_with_the_chord_at_once() {
  // Two harmonies without a note in common, so one wrong note tells.
  Rig r;
  const auto c = harmony({0, 4, 7}, {0, 2, 4, 7, 9}), f_sharp = harmony({6, 10, 1}, {6, 8, 10, 1, 3});
  int checked = 0;
  for (int i = 0; i < 60; ++i) {
    const auto& h = i % 2 ? c : f_sharp;
    r.eng.solo_update(soloing(), h);
    const size_t heard = r.wire.msgs.size();
    r.run(static_cast<uint32_t>(200 + i * 7));
    for (size_t n = heard; n < r.wire.msgs.size(); ++n) {
      if (!r.wire.msgs[n].on) continue;
      const int pc = r.wire.msgs[n].note % 12;
      ASSERT_TRUE(std::count(h.scale.begin(), h.scale.begin() + h.scale_count, pc) == 1);
      ++checked;
    }
  }
  ASSERT_GT(checked, 60);
  // No step was doubled when the line was thought again.
  const auto attacks = r.wire.attacks(kLeadCh);
  for (size_t i = 1; i < attacks.size(); ++i) ASSERT_GE(attacks[i] - attacks[i - 1], 124u);
}

void a_solo_plays_bars_of_music_over_changing_chords() {
  // Every style, the stick wandering from sparse to busy, a chord a bar.
  static constexpr int kChords[][3] = {{0, 4, 7}, {9, 0, 4}, {5, 9, 0}, {7, 11, 2}};
  for (int style = 0; style < static_cast<int>(app::SoloStyle::kCount); ++style) {
    Rig r(112.0f);
    const double tick = 60'000.0 / (112.0 * 24.0);
    auto control = soloing(app::SoloSpeed::kStick);
    control.style = static_cast<app::SoloStyle>(style);
    r.run(333);
    const uint64_t bars_from = r.now();
    std::set<int> rhythm;
    while (r.now() < bars_from + 12 * 96 * tick) {
      const double bar = (r.now() - r.start()) / (96 * tick);
      const int* chord = kChords[static_cast<int>(bar) % 4];
      control.x = static_cast<float>(std::sin(bar * 1.3));
      control.y = static_cast<float>(std::cos(bar * 0.7));
      r.eng.solo_update(control, harmony({chord[0], chord[1], chord[2]}));
      r.run(10);
    }
    ASSERT_GE(r.wire.ons(kLeadCh).size(), size_t(35));
    ASSERT_TRUE(r.wire.ons(kChordCh).empty());
    ASSERT_EQ(r.wire.overlaps, 0);

    std::map<int, uint64_t> ringing;  // note -> since
    for (const auto& m : r.wire.msgs) {
      ASSERT_EQ(m.ch, kLeadCh);
      if (!m.on) { ringing.erase(m.note); continue; }
      // On the grid: a sixteenth or a triplet eighth of the beat.
      const double at = (m.ms - r.start_us / 1000.0) / tick;
      const double off = std::min(std::fabs(at - std::round(at / 6) * 6), std::fabs(at - std::round(at / 8) * 8));
      ASSERT_LE(off * tick, 1.01);
      const int in_beat = static_cast<int>(std::lround(at)) % 24;
      rhythm.insert(in_beat);
      ASSERT_LE(ringing.size(), size_t(1));  // one voice, a slide into the next note at most
      ringing[m.note] = m.ms;
    }
    ASSERT_GE(rhythm.size(), size_t(3));
    // Notes sliding into each other share a few milliseconds, no more.
    for (size_t i = 1; i < r.wire.msgs.size(); ++i) {
      const auto& off = r.wire.msgs[i];
      const auto& on = r.wire.msgs[i - 1];
      if (!off.on && on.on && off.note != on.note) ASSERT_LE(off.ms - on.ms, 11u);
    }

    control.active = false;
    r.eng.solo_update(control, harmony({0, 4, 7}));
    r.run(4000);
    ASSERT_TRUE(r.wire.silent());
    ASSERT_TRUE(r.eng.active_notes().empty());
  }
}

void a_long_solo_note_rings_through_the_silence_after_it() {
  Rig r;
  auto control = soloing(app::SoloSpeed::kStick);
  control.x = -1.0f;  // a quarter-note grid, few notes
  std::map<int, uint64_t> since;
  uint64_t longest = 0;
  for (int i = 0; i < 400; ++i) { r.eng.solo_update(control, harmony({0, 4, 7})); r.run(100); }
  for (const auto& m : r.wire.msgs) {
    if (m.on) since[m.note] = m.ms;
    else if (since.count(m.note)) longest = std::max(longest, m.ms - since[m.note]);
  }
  ASSERT_GE(longest, 900u);  // well over the 500 ms of its own step
  ASSERT_EQ(r.wire.overlaps, 0);
}

void a_solo_told_to_stop_ends_on_a_note_of_the_chord() {
  int ended_on_passing_note = 0, stops = 0;
  for (int i = 0; i < 40; ++i) {
    Rig r;
    r.eng.solo_update(soloing(), harmony({0, 4, 7}));
    r.run(static_cast<uint32_t>(2000 + i * 61));
    r.eng.solo_update({}, {});
    ASSERT_FALSE(r.eng.solo_active());
    r.run(3000);
    ASSERT_TRUE(r.wire.silent());
    const auto ons = r.wire.ons(kLeadCh);
    ASSERT_FALSE(ons.empty());
    const int pc = ons.back().note % 12;
    if (pc != 0 && pc != 4 && pc != 7) ++ended_on_passing_note;
    ++stops;
  }
  ASSERT_EQ(stops, 40);
  ASSERT_EQ(ended_on_passing_note, 0);
}

void a_solo_swings() {
  Rig r;
  r.eng.performer().set_swing_percent(67);
  r.eng.solo_update(soloing(app::SoloSpeed::kEighth), harmony({0, 4, 7}));
  r.run(6000);
  int beats = 0, offbeats = 0;
  for (uint64_t at : r.wire.attacks(kLeadCh)) {
    const int in_beat = static_cast<int>((at - r.start()) % 500);
    if (in_beat <= 1 || in_beat >= 499) ++beats;
    else { ASSERT_NEAR(in_beat, 333, 2); ++offbeats; }  // 67%: the last of three triplets
  }
  ASSERT_GE(beats, 4);
  ASSERT_GE(offbeats, 4);
}

void two_solos_are_never_the_same() {
  Rig r;
  std::vector<std::vector<int>> lines;
  for (int i = 0; i < 4; ++i) {
    r.wire.msgs.clear();
    r.eng.solo_update(soloing(), harmony({0, 4, 7}));
    r.run(4000);
    std::vector<int> line;
    for (const auto& m : r.wire.ons(kLeadCh)) line.push_back(m.note);
    line.resize(12);
    lines.push_back(line);
    r.eng.solo_update({}, {});
    r.run(1000);
  }
  ASSERT_FALSE(lines[0] == lines[1] && lines[1] == lines[2] && lines[2] == lines[3]);
}

// --- Everything ends ---------------------------------------------------------

void everything_going_stops_at_once() {
  enum { kAllOff, kStop, kLeadMove, kInvalidate };
  for (int how : {kAllOff, kStop, kLeadMove, kInvalidate}) {
    Rig r;
    r.start_master(120.0f, ClockMode::kAuto);
    r.hold(0);
    r.eng.pulse_start(7, 0, 100);
    r.eng.solo_update(soloing(), harmony({0, 4, 7}));
    for (uint8_t i = 0; i < 12; ++i) r.eng.pluck(static_cast<uint8_t>(84 + i), 80, static_cast<uint16_t>(i * 200), 8000);
    r.run(1230);
    ASSERT_FALSE(r.wire.sounding(kLeadCh).empty());
    switch (how) {
      case kAllOff: r.eng.all_notes_off(); break;
      case kStop: r.eng.midi_clock().feed_byte(0xFC, ClockSource::kUsb); r.eng.loop(); break;
      case kLeadMove: r.eng.set_lead_channel(9); break;
      case kInvalidate:
        r.eng.pulse_stop();
        r.eng.release_held();
        r.eng.solo_update({}, {});
        for (auto s : {Engine::kPluckSource, Engine::kSoloSource, Engine::kLeadSource, Engine::kChordSource})
          r.eng.invalidate_source(s);
        break;
    }
    ASSERT_TRUE(r.wire.sounding(kLeadCh).empty());
    if (how != kLeadMove) ASSERT_TRUE(r.wire.silent());
    r.wire.msgs.clear();
    r.run(1500);
    if (how == kLeadMove) {
      ASSERT_TRUE(r.wire.ons(kLeadCh).empty());
      ASSERT_FALSE(r.wire.ons(9).empty());  // the solo goes on where it now belongs
      r.eng.all_notes_off();
      ASSERT_TRUE(r.wire.silent());
    } else {
      ASSERT_TRUE(r.wire.msgs.empty());
    }
    ASSERT_EQ(r.wire.overlaps, 0);
  }
}

void nothing_ever_hangs() {
  // Every gesture in a random order at random moments. After a panic, or after
  // letting go of everything, the wire must fall silent.
  srand(7);
  for (int round = 0; round < 40; ++round) {
    Rig r(static_cast<float>(60 + rand() % 200));
    if (round % 3 == 1) r.start_master(static_cast<float>(70 + rand() % 120), round % 2 ? ClockMode::kAuto : ClockMode::kExternal);
    const double cable_us = r.master_tick_us;
    if (round % 5 == 4) r.eng.set_lead_channel(kChordCh);
    r.eng.performer().set_strum_ms(static_cast<uint16_t>(rand() % 30));
    r.eng.performer().set_swing_percent(static_cast<uint8_t>(rand() % 101));
    r.eng.performer().set_humanize_ms(static_cast<uint16_t>(rand() % 41));
    r.eng.performer().set_velocity_random(static_cast<uint8_t>(rand() % 31));
    r.eng.performer().set_accent_pattern(static_cast<uint8_t>(rand() % 4));
    for (int i = 0; i < 120; ++i) {
      switch (rand() % 17) {
        case 0: case 1: r.eng.trigger_step(static_cast<size_t>(rand() % 7), TriggerMode::kHeld); break;
        case 2: r.eng.trigger_step(static_cast<size_t>(rand() % 7), TriggerMode::kOneShot); break;
        case 3: r.eng.release_held(); break;
        case 4: case 5: r.eng.pulse_start(static_cast<uint8_t>(rand() % 8), static_cast<size_t>(rand() % 7), 90); break;
        case 6: r.eng.pulse_stop(); break;
        case 7: r.eng.modifier().set_quality(rand() % 2 ? "min7" : "sus4"); r.eng.morph_held(); break;
        case 8: r.eng.modifier().reset_quality(); r.eng.morph_held(); break;
        case 9: case 10: r.eng.solo_update(soloing(static_cast<app::SoloSpeed>(rand() % 5)), harmony({rand() % 12, 4, 7})); break;
        case 11: r.eng.solo_update({}, {}); break;
        case 12: for (int n = 0; n < 12; ++n) r.eng.pluck(static_cast<uint8_t>(60 + rand() % 40), 80, static_cast<uint16_t>(rand() % 150), static_cast<uint16_t>(rand() % 900)); break;
        case 13: {
          const auto mode = static_cast<engine::PerformanceMode>(rand() % 3);
          r.eng.arpeggiator().set_enabled(mode == engine::PerformanceMode::kArp);
          r.eng.performer().set_strum_rhythm(static_cast<engine::StrumRhythm>(rand() % 5));
          r.eng.set_performance_mode(mode);
          break;
        }
        case 14: r.eng.set_channel(rand() % 2 ? kChordCh : 9); break;
        case 15:  // the cable comes out, or goes back in
          r.master_tick_us = r.master_tick_us > 0 ? 0 : cable_us;
          r.next_master_us = static_cast<double>(g_test_time_us);
          break;
        case 16: if (cable_us > 0) r.eng.midi_clock().feed_byte(rand() % 3 ? 0xFA : 0xFC, ClockSource::kUsb); break;
      }
      r.eng.loop();
      r.run(static_cast<uint32_t>(rand() % 180));
    }
    ASSERT_EQ(r.wire.overlaps, 0);
    r.eng.modifier().reset();
    if (round % 2) {
      r.eng.all_notes_off();
      ASSERT_TRUE(r.wire.silent());
    } else {
      r.eng.release_held();
      r.eng.pulse_stop();
      r.eng.solo_update({}, {});
      r.run(6000);
      ASSERT_TRUE(r.wire.silent());
    }
    r.wire.msgs.clear();
    r.run(1000);
    ASSERT_TRUE(r.wire.msgs.empty());
    ASSERT_TRUE(r.eng.active_notes().empty());
  }
}

// --- The held arpeggio and strum ---------------------------------------------

void arpeggio_and_strum_play_on_the_chord_channel() {
  for (auto mode : {engine::PerformanceMode::kArp, engine::PerformanceMode::kStrum}) {
    Rig r;
    r.eng.set_performance_mode(mode);
    r.eng.arpeggiator().set_enabled(mode == engine::PerformanceMode::kArp);
    r.eng.performer().set_strum_rhythm(engine::StrumRhythm::kFunk);
    r.hold(0);
    r.run(1500);
    ASSERT_FALSE(r.wire.ons(kChordCh).empty());
    ASSERT_TRUE(r.wire.ons(kLeadCh).empty());
    // They are the chord's voice: a new chord key replaces them.
    r.eng.trigger_step(3, TriggerMode::kOneShot);
    r.wire.msgs.clear();
    r.run(2500);
    ASSERT_FALSE(r.eng.held_active());
    ASSERT_TRUE(r.wire.silent());
    for (const auto& m : r.wire.msgs)
      if (m.on) ASSERT_TRUE(m.note % 12 == 5 || m.note % 12 == 9 || m.note % 12 == 0);  // F major
  }
}

// --- One-shots: one round of the pattern -------------------------------------

void a_shot_of_an_arpeggio_plays_one_round() {
  struct Case { engine::ArpRate rate; engine::ArpPattern pattern; uint8_t octaves; size_t notes; double step_ms; };
  for (const Case& c : {Case{engine::ArpRate::kEighth, engine::ArpPattern::kUp, 1, 3, 250},
                        Case{engine::ArpRate::kSixteenth, engine::ArpPattern::kUpDown, 2, 10, 125},
                        Case{engine::ArpRate::kTriplet, engine::ArpPattern::kUp, 4, 12, 500.0 / 3},
                        Case{engine::ArpRate::kSixteenth, engine::ArpPattern::kUpDownInc, 4, 16, 125},  // of 24: a bar
                        Case{engine::ArpRate::kQuarter, engine::ArpPattern::kUp, 2, 4, 500}}) {          // of 6: a bar
    Rig r;
    r.run(330);
    r.eng.set_performance_mode(engine::PerformanceMode::kArp);
    r.eng.arpeggiator().set_enabled(true);
    r.eng.arpeggiator().set_rate(c.rate);
    r.eng.arpeggiator().set_pattern(c.pattern);
    r.eng.arpeggiator().set_octaves(c.octaves);
    const uint64_t pressed = r.now();
    r.eng.trigger_step(0, TriggerMode::kOneShot);
    r.loop();
    r.run(5000);
    const auto ons = r.wire.ons(kChordCh);
    ASSERT_EQ(ons.size(), c.notes);
    for (size_t i = 0; i < ons.size(); ++i) ASSERT_NEAR(ons[i].ms - pressed, i * c.step_ms, 1.01);
    ASSERT_FALSE(r.eng.held_active());
    ASSERT_TRUE(r.wire.silent());
    ASSERT_TRUE(r.wire.ons(kLeadCh).empty());
  }
}

void a_shot_of_a_strum_rhythm_plays_one_bar() {
  const std::map<engine::StrumRhythm, std::vector<int>> bars = {
      {engine::StrumRhythm::kSalsa, {2, 6, 8, 12, 14}},
      {engine::StrumRhythm::kBossaNova, {0, 3, 6, 10}},  // the first of its two bars
      {engine::StrumRhythm::kReggae, {2, 6, 10, 14}},
      {engine::StrumRhythm::kFunk, {0, 1, 3, 5, 6, 8, 9, 11, 13, 14}}};
  for (const auto& [rhythm, hits] : bars) {
    Rig r;
    r.eng.set_performance_mode(engine::PerformanceMode::kStrum);
    r.eng.performer().set_strum_rhythm(rhythm);
    r.eng.performer().set_note_length_ms(80);
    const uint64_t pressed = r.now();
    r.eng.trigger_step(0, TriggerMode::kOneShot);
    r.loop();
    r.run(6000);
    const auto attacks = r.wire.attacks(kChordCh);
    ASSERT_EQ(attacks.size(), hits.size());
    for (size_t i = 0; i < hits.size(); ++i) ASSERT_NEAR(attacks[i] - pressed, hits[i] * 125, 1);
    ASSERT_EQ(r.wire.ons(kChordCh).size(), 3 * hits.size());
    ASSERT_FALSE(r.eng.held_active());
    ASSERT_TRUE(r.wire.silent());
  }
}

void a_shot_gives_way_to_the_next_key_a_pulse_and_stop() {
  const auto arp = [](Rig& r) {
    r.eng.set_performance_mode(engine::PerformanceMode::kArp);
    r.eng.arpeggiator().set_enabled(true);
    r.eng.arpeggiator().set_octaves(4);
  };
  {  // another Shot starts its own round
    Rig r;
    arp(r);
    r.eng.trigger_step(0, TriggerMode::kOneShot);
    r.run(600);
    const uint64_t second = r.now();
    r.eng.trigger_step(3, TriggerMode::kOneShot);
    r.run(6000);
    size_t after = 0;
    for (const auto& m : r.wire.ons(kChordCh)) if (m.ms >= second) { ++after; ASSERT_TRUE(m.note % 12 == 5 || m.note % 12 == 9 || m.note % 12 == 0); }
    ASSERT_EQ(after, size_t(8));  // eighths: a bar
    ASSERT_TRUE(r.wire.silent());
  }
  {  // a pulse ends it for good
    Rig r;
    arp(r);
    r.eng.trigger_step(0, TriggerMode::kOneShot);
    r.run(600);
    r.eng.pulse_start(2, 0, 100);
    r.run(600);
    r.eng.pulse_stop();
    r.run(600);
    r.wire.msgs.clear();
    r.run(4000);
    ASSERT_TRUE(r.wire.msgs.empty());
    ASSERT_TRUE(r.wire.silent());
  }
  {  // and so does Stop: no key is waiting for the next Start
    Rig r;
    r.start_master(120.0f, ClockMode::kAuto);
    r.run(150);
    arp(r);
    r.eng.trigger_step(0, TriggerMode::kOneShot);
    r.run(600);
    r.eng.midi_clock().feed_byte(0xFC, ClockSource::kUsb);
    r.run(120);
    ASSERT_TRUE(r.wire.silent());
    r.wire.msgs.clear();
    r.eng.midi_clock().feed_byte(0xFA, ClockSource::kUsb);
    r.run(3000);
    ASSERT_TRUE(r.wire.msgs.empty());
  }
  {  // and a clock that is taken away: the rest must not turn up with the next one
    Rig r;
    arp(r);
    r.eng.trigger_step(0, TriggerMode::kOneShot);
    r.run(600);
    r.eng.midi_clock().set_mode(ClockMode::kExternal);
    r.run(1000);
    ASSERT_FALSE(r.eng.held_active());
    ASSERT_TRUE(r.wire.silent());
    r.wire.msgs.clear();
    r.start_master(120.0f, ClockMode::kExternal);
    r.run(3000);
    ASSERT_TRUE(r.wire.ons(kChordCh).empty());
  }
}

void a_shot_without_a_clock_still_plays_its_round() {
  // External clock chosen, nothing connected.
  Rig r;
  r.eng.midi_clock().set_mode(ClockMode::kExternal);
  r.run(200);
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.eng.arpeggiator().set_octaves(4);
  r.eng.arpeggiator().set_rate(engine::ArpRate::kSixteenth);
  r.eng.modifier().set_quality("maj7");  // 16 notes: a bar
  r.eng.trigger_step(0, TriggerMode::kOneShot);
  r.run(4000);
  ASSERT_EQ(r.wire.ons(kChordCh).size(), size_t(16));
  ASSERT_TRUE(r.wire.silent());
}

// --- Feel: accents, humanize, random loudness --------------------------------

// Velocities as a word: X accented, . plain.
std::string accents_of(const std::vector<Wire::Msg>& ons, int plain) {
  std::string out;
  for (const auto& m : ons) out += m.vel == plain + 15 ? 'X' : m.vel == plain ? '.' : '?';
  return out;
}

void arpeggio_accents_fall_on_the_beat() {
  const char* want[] = {"................", "X...............", "....X.......X...", "X...X...X...X..."};
  for (uint8_t accent = 0; accent <= 3; ++accent) {
    Rig r;
    r.run(135);  // the bar begins with the key, wherever the clock is
    r.eng.set_performance_mode(engine::PerformanceMode::kArp);
    r.eng.arpeggiator().set_enabled(true);
    r.eng.arpeggiator().set_rate(engine::ArpRate::kSixteenth);
    r.eng.performer().set_accent_pattern(accent);
    r.hold(0);
    r.run(4500);
    const std::string got = accents_of(r.wire.ons(kChordCh), 100);
    ASSERT_GE(got.size(), size_t(32));
    ASSERT_STREQ(got.substr(0, 32).c_str(), (std::string(want[accent]) + want[accent]).c_str());
  }
}

void strum_rhythm_accents_fall_on_the_strongest_strum_of_the_beat() {
  using engine::StrumRhythm;
  struct Case { StrumRhythm rhythm; uint8_t accent; std::vector<int> positions; };
  for (const Case& c : {Case{StrumRhythm::kReggae, 1, {2}}, Case{StrumRhythm::kReggae, 2, {6, 14}},
                        Case{StrumRhythm::kSalsa, 1, {2}}, Case{StrumRhythm::kSalsa, 2, {6, 14}},
                        Case{StrumRhythm::kFunk, 1, {0}}, Case{StrumRhythm::kFunk, 2, {6, 14}},  // not the ghost notes
                        Case{StrumRhythm::kFunk, 3, {0, 6, 13}}}) {
    Rig plain, accented;
    for (Rig* r : {&plain, &accented}) {
      r->eng.set_performance_mode(engine::PerformanceMode::kStrum);
      r->eng.performer().set_strum_rhythm(c.rhythm);
      r->eng.performer().set_note_length_ms(60);
      if (r == &accented) r->eng.performer().set_accent_pattern(c.accent);
      g_test_time_us = 5'000'000;
      r->hold(0);
      r->run(1950);
    }
    const auto a = plain.wire.ons(kChordCh), b = accented.wire.ons(kChordCh);
    ASSERT_EQ(a.size(), b.size());
    std::set<int> louder;
    for (size_t i = 0; i < a.size(); ++i) {
      const int position = static_cast<int>((b[i].ms - 5000 + 60) / 125);
      if (b[i].vel != a[i].vel) { ASSERT_EQ(b[i].vel, a[i].vel + 15); louder.insert(position); }
      else ASSERT_FALSE(louder.count(position));  // the whole strum, not one of its strings
    }
    ASSERT_TRUE(louder == (std::set<int>(c.positions.begin(), c.positions.end())));
  }
}

void a_humanized_arpeggio_breathes_but_keeps_time() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.eng.arpeggiator().set_rate(engine::ArpRate::kSixteenth);
  r.eng.arpeggiator().set_gate_percent(100);
  r.eng.performer().set_humanize_ms(40);
  r.eng.performer().set_velocity_random(20);
  const uint64_t pressed = r.now();
  r.hold(0);
  r.run(20000);
  const auto ons = r.wire.ons(kChordCh);
  ASSERT_NEAR(ons.size(), 160, 2);
  double earliest = 0, latest = 0;
  int softest = 127, loudest = 0;
  static constexpr int kNotes[] = {60, 64, 67};
  for (size_t i = 0; i < ons.size(); ++i) {
    const double off = static_cast<double>(ons[i].ms) - pressed - i * 125.0;
    ASSERT_LE(std::fabs(off), 16.5);  // an eighth of a step, on the grid to the end
    ASSERT_EQ(ons[i].note, kNotes[i % 3]);
    earliest = std::min(earliest, off); latest = std::max(latest, off);
    softest = std::min<int>(softest, ons[i].vel); loudest = std::max<int>(loudest, ons[i].vel);
  }
  ASSERT_LE(earliest, -5.0); ASSERT_GE(latest, 5.0);
  ASSERT_GE(softest, 80); ASSERT_LE(softest, 90);
  ASSERT_LE(loudest, 120); ASSERT_GE(loudest, 110);
  ASSERT_EQ(r.wire.overlaps, 0);
  r.eng.release_held();
  ASSERT_TRUE(r.wire.silent());
}

void a_humanized_pulse_stays_on_the_beat() {
  for (uint8_t direction : {2, 7}) {  // quarters and sixteenths
    Rig r;
    r.eng.performer().set_humanize_ms(40);
    r.eng.performer().set_velocity_random(10);
    r.eng.pulse_start(direction, 0, 90);
    r.run(7900);
    const auto& pattern = engine::pulse_pattern(direction);
    const auto ons = r.wire.ons(kChordCh);
    ASSERT_GE(ons.size(), size_t(45));
    std::map<long, std::set<uint64_t>> hits;
    std::map<long, int> on_time;
    std::set<int> levels;
    const double step = 500.0 / pattern.num_hits;
    for (const auto& m : ons) {
      const double at = static_cast<double>(m.ms) - r.start();
      const long hit = static_cast<long>(at / step + 0.01);
      const double late = at - hit * step;
      ASSERT_GE(late, -1.01);  // the beat is where a hit begins: a voice may lag, never run ahead
      ASSERT_LE(late, 21.0);
      const int nominal = 90 * pattern.hits[hit % pattern.num_hits].accent / 100;
      ASSERT_LE(std::abs(m.vel - nominal), 10);
      levels.insert(m.vel - nominal);
      hits[hit].insert(m.ms);
      ++on_time[hit];
    }
    for (const auto& [hit, voices] : on_time) ASSERT_EQ(voices, 3);
    ASSERT_GE(levels.size(), size_t(10));
    ASSERT_EQ(r.wire.overlaps, 0);
    r.eng.pulse_stop();
    r.run(500);
    ASSERT_TRUE(r.wire.silent());
  }
}

void a_held_arpeggio_swings() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.eng.arpeggiator().set_rate(engine::ArpRate::kEighth);
  r.eng.arpeggiator().set_gate_percent(100);
  r.eng.performer().set_swing_percent(50);
  const uint64_t pressed = r.now();
  r.hold(0);
  r.run(4000);
  const auto attacks = r.wire.attacks(kChordCh);
  ASSERT_GE(attacks.size(), size_t(15));
  for (size_t i = 0; i < attacks.size(); ++i)
    ASSERT_NEAR(attacks[i] - pressed, i * 250.0 + (i % 2 ? 62.5 : 0.0), 1.0);
  ASSERT_LE(r.wire.sounding(kChordCh).size(), size_t(1));  // the long steps do not run into the short ones
}

void arpeggio_steps_are_even_while_the_screen_redraws() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.eng.arpeggiator().set_rate(engine::ArpRate::kSixteenth);
  const uint64_t pressed = r.now();
  r.hold(0);
  r.run(5000);
  const auto attacks = r.wire.attacks(kChordCh);
  ASSERT_GE(attacks.size(), size_t(39));
  for (size_t i = 0; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - pressed, i * 125.0, 1.0);
}

void a_held_strum_does_not_drift_from_the_beat() {
  // 130 BPM: a sixteenth is 115.38 ms, which used to be counted as 115.
  Rig r(130.0f);
  r.eng.set_performance_mode(engine::PerformanceMode::kStrum);
  r.eng.performer().set_strum_rhythm(engine::StrumRhythm::kReggae);
  const uint64_t pressed = r.now();
  r.hold(0);
  r.run(40'000);
  const auto attacks = r.wire.attacks(kChordCh);
  const double sixteenth = 60'000.0 / 130.0 / 4;
  ASSERT_GE(attacks.size(), size_t(80));
  for (size_t i = 0; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - pressed, (2 + 4 * i) * sixteenth, 1.01);
}

void a_tempo_change_moves_a_held_arpeggio_with_it() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.hold(0);
  r.run(2000);
  r.eng.set_bpm(60.0f);
  const size_t before = r.wire.attacks(kChordCh).size();
  r.run(5000);
  const auto attacks = r.wire.attacks(kChordCh);
  ASSERT_NEAR(attacks.size() - before, 10, 1);
  for (size_t i = before + 2; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - attacks[i - 1], 500, 1.01);
}

void an_arpeggio_stays_with_an_external_master_for_minutes() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.start_master(121.7f, ClockMode::kExternal);
  r.run(20);
  r.hold(0);
  r.run(120'000);
  const auto attacks = r.wire.attacks(kChordCh);
  const double eighth = 60'000.0 / 121.7 / 2;
  const double first = static_cast<double>(attacks[1]);
  ASSERT_GE(attacks.size(), size_t(480));
  for (size_t i = 1; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - first, (i - 1) * eighth, 3.0);
}

void a_stopped_master_stops_the_held_strum() {
  Rig r;
  r.eng.set_performance_mode(engine::PerformanceMode::kStrum);
  r.eng.performer().set_strum_rhythm(engine::StrumRhythm::kFunk);
  r.start_master(120.0f, ClockMode::kAuto);
  r.hold(0);
  r.run(1000);
  r.eng.midi_clock().feed_byte(0xFC, ClockSource::kUsb);
  r.run(110);
  ASSERT_TRUE(r.wire.silent());
  r.wire.msgs.clear();
  r.run(1500);
  ASSERT_TRUE(r.wire.msgs.empty());
}

void releasing_a_key_does_not_fill_the_log() {
  Rig r;
  r.hold(0);
  r.run(50);
  const int before = stub::log_info_count;
  r.eng.release_held();
  r.eng.all_notes_off();
  ASSERT_EQ(stub::log_info_count, before);
}

void random_arpeggios_differ_from_boot_to_boot() {
  // rand() starts the same after every boot. What differs is esp_random(),
  // which the engine may only use to seed itself.
  std::set<std::vector<int>> orders;
  for (unsigned boot = 1; boot <= 6; ++boot) {
    srand(boot * 7919);  // the hardware generator, different each time
    Rig r;
    srand(1);            // the C library's, the same each time
    r.eng.modifier().set_quality("dom9");
    r.eng.set_performance_mode(engine::PerformanceMode::kArp);
    r.eng.arpeggiator().set_enabled(true);
    r.eng.arpeggiator().set_octaves(2);
    r.eng.arpeggiator().set_rate(engine::ArpRate::kSixteenth);
    r.eng.arpeggiator().set_pattern(engine::ArpPattern::kRandom);
    r.hold(0);
    r.run(1300);
    std::vector<int> order;
    for (const auto& m : r.wire.ons(kChordCh)) order.push_back(m.note);
    order.resize(10);
    orders.insert(order);
  }
  ASSERT_GE(orders.size(), size_t(5));
}

void refused_notes_are_dealt_with_by_the_main_loop() {
  // The ledger can refuse a chord on the timer task, in the middle of the main
  // loop using the held state. Only the main loop may change it.
  Rig r;
  engine::NoteLedger ledger;
  r.eng.set_note_ledger(&ledger);
  r.eng.performer().set_strum_ms(50);
  r.hold(0);
  app::contract::VoiceToken token;
  while (ledger.acquire({999, 0, 9, static_cast<uint8_t>(ledger.active_tokens()), 100, 1}, token)) {}
  g_test_time_us += 60'000;
  esp_timer_fire_pending();  // the strum's second note finds no room
  ASSERT_TRUE(r.eng.held_active());
  r.eng.loop();
  ASSERT_FALSE(r.eng.held_active());
}

// --- The clock ---------------------------------------------------------------

void tempo_is_right_when_ticks_come_in_bluetooth_bundles() {
  for (double bundle_ms : {7.5, 15.0, 30.0}) {
    engine::MidiClock clock;
    clock.set_mode(ClockMode::kAuto);
    g_test_time_us = 1'000'000;
    clock.update(g_test_time_us);
    const double tick_us = 60'000'000.0 / (120.0 * 24.0);
    int sent = 0;
    double earliest = 1e9, latest = 0;
    for (int ms = 0; ms < 20'000; ms += 3) {
      g_test_time_us = 1'000'000 + ms * 1000;
      const double delivered_us = std::floor(ms / bundle_ms) * bundle_ms * 1000.0;
      while (sent * tick_us <= delivered_us) { clock.feed_byte(0xF8, ClockSource::kBle); ++sent; }
      clock.update(g_test_time_us);
      if (ms < 3000) continue;
      ASSERT_NEAR(clock.effective_bpm(), 120.0, 1.0);
      // Single ticks come anything up to a bundle late; the beat runs a steady
      // distance behind the master.
      const auto t = clock.timeline();
      const double late_ms = (t.tick_us - 1'000'000 - (t.tick - 1) * tick_us) / 1000.0;
      earliest = std::min(earliest, late_ms);
      latest = std::max(latest, late_ms);
    }
    ASSERT_LE(latest, bundle_ms);
    ASSERT_LE(latest - earliest, 3.0);
  }
}

void the_first_tick_after_start_is_the_downbeat() {
  Rig r;
  r.start_master(120.0f, ClockMode::kAuto);
  while (static_cast<double>(g_test_time_us) < r.start_us) { r.run(1); }
  r.eng.loop();
  ASSERT_EQ(r.eng.midi_clock().snapshot().position, 0u);
  r.run(2100);
  r.eng.loop();
  ASSERT_NEAR(r.eng.midi_clock().snapshot().position, 2100 / 20.8333, 1.5);
  // Ticks sent while stopped are not part of the song.
  r.eng.midi_clock().feed_byte(0xFC, ClockSource::kUsb);
  r.eng.loop();
  const auto stopped_at = r.eng.midi_clock().snapshot().position;
  r.run(1000);
  ASSERT_EQ(r.eng.midi_clock().snapshot().position, stopped_at);
}

// --- Found in review ----------------------------------------------------------

void hold_arpeggio(Rig& r, engine::ArpRate rate = engine::ArpRate::kSixteenth) {
  r.eng.set_performance_mode(engine::PerformanceMode::kArp);
  r.eng.arpeggiator().set_enabled(true);
  r.eng.arpeggiator().set_rate(rate);
  r.hold(0);
}

// Tapping a tempo can multiply it in one go.
void a_jump_in_tempo_keeps_the_steps_in_order() {
  for (int at = 900; at < 1150; at += 7) {
    Rig r(60);
    hold_arpeggio(r);
    r.run(static_cast<uint32_t>(at));
    r.eng.set_bpm(240);
    r.run(1000);
    const auto ons = r.wire.ons(kChordCh);
    for (size_t i = 0; i < ons.size(); ++i) {
      static constexpr int kUp[] = {60, 64, 67};
      ASSERT_EQ(int(ons[i].note), kUp[i % 3]);
    }
    const auto attacks = r.wire.attacks(kChordCh);
    for (size_t i = attacks.size() - 8; i < attacks.size(); ++i) ASSERT_NEAR(attacks[i] - attacks[i - 1], 62.5, 1.0);
  }
}

void a_morph_right_after_a_tempo_jump_leaves_no_note_behind() {
  for (int at = 900; at < 1150; at += 7) {
    for (int morph = 5; morph < 150; morph += 12) {
      Rig r(60);
      hold_arpeggio(r);
      r.run(static_cast<uint32_t>(at));
      r.eng.set_bpm(300);
      r.run(static_cast<uint32_t>(morph));
      r.eng.modifier().set_quality("dim");
      r.eng.morph_held();
      r.run(400);
      ASSERT_EQ(r.wire.sounding(kChordCh).count(64), size_t(0));
      ASSERT_EQ(r.wire.sounding(kChordCh).count(67), size_t(0));
    }
  }
}

// The key went down in Hold; Trigger says Shot since.
void a_single_shot_under_a_pulse_ends_the_chord_held_before_it() {
  Rig r;
  r.run(20);
  r.hold(0);
  r.eng.pulse_start(2, 0, 90);
  r.run(20);  // the first hit is still far away
  r.eng.trigger_step(1, TriggerMode::kOneShot);
  r.run(20);
  r.eng.pulse_stop();
  r.run(3000);
  ASSERT_TRUE(r.wire.silent());
}

void ending_a_pulse_does_not_strike_its_beat_twice() {
  for (uint32_t after = 2; after < 60; after += 9) {
    Rig r;
    r.eng.set_performance_mode(engine::PerformanceMode::kStrum);
    r.eng.performer().set_strum_rhythm(engine::StrumRhythm::kFunk);
    r.hold(0);
    r.run(300);
    r.eng.pulse_start(2, 0, 90);  // quarters
    r.run(1700 + after);          // the hit at 2000 ms has just sounded
    r.eng.pulse_stop();
    r.run(1000);
    const auto attacks = r.wire.attacks(kChordCh);
    for (size_t i = 1; i < attacks.size(); ++i) ASSERT_GE(attacks[i] - attacks[i - 1], 100u);
    ASSERT_GE(attacks.back() - r.start(), 2700u);  // and the rhythm is back
  }
}

void a_refusal_of_the_last_chord_does_not_cost_the_next_its_key() {
  Rig r;
  hold_arpeggio(r);
  r.eng.set_route_mask(0);  // no receiver: the steps planned now are refused by the timer
  r.eng.loop();
  g_test_time_us += 200'000;
  esp_timer_fire_pending();
  r.eng.loop();
  g_test_time_us += 200'000;
  esp_timer_fire_pending();
  r.eng.set_route_mask(1);
  r.eng.set_performance_mode(engine::PerformanceMode::kChord);
  r.eng.trigger_step(1, TriggerMode::kHeld);
  ASSERT_TRUE(r.eng.held_active());
  r.run(100);
  ASSERT_TRUE(r.wire.sounding(kChordCh) == (Notes{62, 65, 69}));
  r.eng.release_held();
  r.run(100);
  ASSERT_TRUE(r.wire.silent());
}

void hold_strum_rhythm(Rig& r, int rhythm) {
  r.eng.set_performance_mode(engine::PerformanceMode::kStrum);
  r.eng.performer().set_strum_rhythm(static_cast<engine::StrumRhythm>(rhythm));
  r.hold(0);
}

// The first note or strum answers the key; only what follows needs a beat.
void a_key_pressed_while_the_master_is_silent_answers_and_goes_on_with_it() {
  for (int rhythm = 0; rhythm <= 4; ++rhythm) {  // 0: an arpeggio
    Rig r;
    r.start_master(120, ClockMode::kAuto);
    r.run(2000);
    const double tick_us = r.master_tick_us;
    r.master_tick_us = 0;
    r.run(1000);
    const uint64_t pressed = r.now();
    if (rhythm) hold_strum_rhythm(r, rhythm);
    else hold_arpeggio(r, engine::ArpRate::kEighth);
    r.run(300);
    ASSERT_EQ(r.wire.attacks(kChordCh).size(), size_t(1));
    ASSERT_LE(r.wire.attacks(kChordCh)[0] - pressed, 1u);
    ASSERT_EQ(r.wire.ons(kChordCh).size(), size_t(rhythm ? 3 : 1));
    r.wire.msgs.clear();
    r.master_tick_us = tick_us;
    r.next_master_us = static_cast<double>(g_test_time_us);
    const uint64_t back = r.now();
    r.run(3000);
    const auto attacks = r.wire.attacks(kChordCh);
    ASSERT_GE(attacks.size(), size_t(5));
    ASSERT_LE(attacks[0] - back, 360u);  // a step, and a slow pass of the loop
    r.eng.release_held();
    r.run(100);
    ASSERT_TRUE(r.wire.silent());
    ASSERT_EQ(r.wire.overlaps, 0);
  }
}

// With no master at all the answer is everything: it ends by itself, once.
void a_key_is_answered_without_any_clock() {
  for (int rhythm = 0; rhythm <= 4; ++rhythm) {
    Rig r;
    r.eng.midi_clock().set_mode(ClockMode::kExternal);
    r.run(200);
    const uint64_t pressed = r.now();
    if (rhythm) hold_strum_rhythm(r, rhythm);
    else hold_arpeggio(r, engine::ArpRate::kEighth);
    r.run(3000);
    ASSERT_EQ(r.wire.attacks(kChordCh).size(), size_t(1));
    ASSERT_LE(r.wire.attacks(kChordCh)[0] - pressed, 1u);
    ASSERT_TRUE(r.wire.silent());
    ASSERT_TRUE(r.eng.held_active());

    // The same for the next key, and when a master is there but stopped.
    r.wire.msgs.clear();
    r.master_tick_us = 60'000'000.0 / (120 * 24.0);
    r.next_master_us = static_cast<double>(g_test_time_us);
    r.run(1000);
    ASSERT_TRUE(r.wire.msgs.empty());
    r.hold(3);
    r.run(1000);
    ASSERT_EQ(r.wire.attacks(kChordCh).size(), size_t(1));
    r.wire.msgs.clear();

    // Its Start brings the rest.
    r.eng.midi_clock().feed_byte(0xFA, ClockSource::kUsb);
    r.run(3000);
    ASSERT_GE(r.wire.attacks(kChordCh).size(), size_t(5));
    r.eng.release_held();
    r.run(100);
    ASSERT_TRUE(r.wire.silent());
  }
}

// A pulse has no beat to strike the new chord on, so the key does it, and the
// pulse takes over again when the master returns.
void a_key_under_a_pulse_is_heard_while_the_master_is_silent() {
  for (const auto mode : {TriggerMode::kHeld, TriggerMode::kOneShot}) {
    Rig r;
    r.start_master(120, ClockMode::kAuto);
    r.run(150);
    r.hold(0);
    r.eng.pulse_start(2, 0, 100);
    r.run(2000);
    const double tick_us = r.master_tick_us;
    r.master_tick_us = 0;
    r.run(1000);
    ASSERT_TRUE(r.wire.silent());
    r.wire.msgs.clear();
    r.eng.trigger_step(3, mode);
    r.eng.pulse_start(2, 3, 100);  // the stick handler follows the key
    r.run(100);
    ASSERT_EQ(r.wire.ons(kChordCh).size(), size_t(3));
    ASSERT_EQ(r.wire.attacks(kChordCh).size(), size_t(1));
    const auto played = r.wire.sounding(kChordCh);
    ASSERT_EQ(played.size(), size_t(3));
    r.wire.msgs.clear();
    r.master_tick_us = tick_us;
    r.next_master_us = static_cast<double>(g_test_time_us);
    r.run(2000);
    ASSERT_GE(r.wire.attacks(kChordCh).size(), size_t(3));
    for (const auto& m : r.wire.ons(kChordCh)) ASSERT_TRUE(played.count(m.note));
    r.eng.pulse_stop();
    r.eng.release_held();
    r.run(1000);
    ASSERT_TRUE(r.wire.silent());
    ASSERT_EQ(r.wire.overlaps, 0);
  }
}

// The beats after a change of channel come when they would have come without it.
void a_change_of_channel_costs_no_beat() {
  const auto play = [](Rig& r, int what) {
    if (what == 0) hold_arpeggio(r, engine::ArpRate::kEighth);
    else if (what == 1) r.eng.pulse_start(0, 0, 100);
    else r.eng.solo_update(soloing(), harmony({0, 4, 7}));
  };
  for (int what = 0; what < 3; ++what) {
    const int old_channel = what == 2 ? kLeadCh : kChordCh;
    for (int moment = 0; moment < 10; ++moment) {
      std::vector<uint64_t> times[2];
      for (const bool change : {false, true}) {
        srand(7);
        Rig r;
        play(r, what);
        r.run(1000 + 25 * moment);
        const uint64_t changed = r.now();
        if (change && what == 2) r.eng.set_lead_channel(9);
        else if (change) r.eng.set_channel(9);
        if (change) ASSERT_TRUE(r.wire.sounding(old_channel).empty());
        r.run(2000);
        times[change] = r.wire.attacks(old_channel);
        const auto after = r.wire.attacks(9);
        if (change) ASSERT_TRUE(times[1].empty() || times[1].back() <= changed);
        times[change].insert(times[change].end(), after.begin(), after.end());
      }
      ASSERT_GE(times[0].size(), size_t(4));
      ASSERT_TRUE(times[0] == times[1]);
    }
  }
}

}  // namespace

int main() {
  TEST_SUITE("Morph");
  RUN_TEST(morph_moves_only_the_notes_that_differ);
  RUN_TEST(morph_without_a_held_chord_plays_nothing);
  RUN_TEST(morph_is_the_same_whatever_came_before_and_leads_back_home);
  RUN_TEST(morph_during_a_slow_strum_leaves_one_clean_chord);
  RUN_TEST(morph_carries_a_running_arpeggio_into_the_new_chord);
  RUN_TEST(morph_carries_a_strum_rhythm_into_the_new_chord);

  TEST_SUITE("Harp");
  RUN_TEST(a_pluck_ends_by_itself_and_restrikes_while_it_rings);
  RUN_TEST(harp_sweeps_lose_no_string_and_no_ending);
  RUN_TEST(a_whole_sweep_in_one_pass_is_spread_by_its_delays);
  RUN_TEST(twelve_strings_plucked_in_one_pass_all_sound_and_all_end);
  RUN_TEST(a_pluck_can_play_on_any_channel);
  RUN_TEST(a_string_the_chord_already_holds_is_still_heard);
  RUN_TEST(harp_over_a_big_chord_fits_with_usb_and_bluetooth_connected);

  TEST_SUITE("Pulse");
  RUN_TEST(every_pulse_is_on_the_beat_and_lets_go_before_the_next_hit);
  RUN_TEST(changing_pulse_direction_keeps_the_beat);
  RUN_TEST(pulse_loudness_follows_the_stick_without_extra_attacks);
  RUN_TEST(a_new_chord_under_a_pulse_waits_for_the_next_hit);
  RUN_TEST(a_chord_just_behind_the_beat_takes_the_beat_over);
  RUN_TEST(a_chord_between_two_hits_does_not_sound_off_the_beat);
  RUN_TEST(rolling_from_key_to_key_keeps_the_beat);
  RUN_TEST(a_key_released_before_the_first_hit_stops_ringing);
  RUN_TEST(a_pulse_stopped_before_its_first_hit_leaves_nothing_ringing);
  RUN_TEST(a_held_chord_sustains_again_after_the_pulse);
  RUN_TEST(a_pulse_borrows_the_arpeggio_and_gives_it_back);
  RUN_TEST(a_pulse_plays_with_the_master_and_stops_with_it);
  RUN_TEST(a_silent_master_is_not_followed_past_the_lookahead);

  TEST_SUITE("Solo");
  RUN_TEST(solo_notes_land_on_the_grid_whatever_the_main_loop_does);
  RUN_TEST(a_solo_turns_with_the_chord_at_once);
  RUN_TEST(a_solo_plays_bars_of_music_over_changing_chords);
  RUN_TEST(a_long_solo_note_rings_through_the_silence_after_it);
  RUN_TEST(a_solo_told_to_stop_ends_on_a_note_of_the_chord);
  RUN_TEST(a_solo_swings);
  RUN_TEST(two_solos_are_never_the_same);

  TEST_SUITE("Everything ends");
  RUN_TEST(everything_going_stops_at_once);
  RUN_TEST(nothing_ever_hangs);

  TEST_SUITE("Held arpeggio and strum");
  RUN_TEST(arpeggio_and_strum_play_on_the_chord_channel);
  RUN_TEST(a_shot_of_an_arpeggio_plays_one_round);
  RUN_TEST(a_shot_of_a_strum_rhythm_plays_one_bar);
  RUN_TEST(a_shot_gives_way_to_the_next_key_a_pulse_and_stop);
  RUN_TEST(a_shot_without_a_clock_still_plays_its_round);
  RUN_TEST(arpeggio_accents_fall_on_the_beat);
  RUN_TEST(strum_rhythm_accents_fall_on_the_strongest_strum_of_the_beat);
  RUN_TEST(a_humanized_arpeggio_breathes_but_keeps_time);
  RUN_TEST(a_humanized_pulse_stays_on_the_beat);
  RUN_TEST(a_held_arpeggio_swings);
  RUN_TEST(arpeggio_steps_are_even_while_the_screen_redraws);
  RUN_TEST(a_held_strum_does_not_drift_from_the_beat);
  RUN_TEST(a_tempo_change_moves_a_held_arpeggio_with_it);
  RUN_TEST(an_arpeggio_stays_with_an_external_master_for_minutes);
  RUN_TEST(a_stopped_master_stops_the_held_strum);
  RUN_TEST(releasing_a_key_does_not_fill_the_log);
  RUN_TEST(random_arpeggios_differ_from_boot_to_boot);
  RUN_TEST(refused_notes_are_dealt_with_by_the_main_loop);

  TEST_SUITE("Clock");
  RUN_TEST(tempo_is_right_when_ticks_come_in_bluetooth_bundles);
  RUN_TEST(the_first_tick_after_start_is_the_downbeat);

  TEST_SUITE("Found in review");
  RUN_TEST(a_jump_in_tempo_keeps_the_steps_in_order);
  RUN_TEST(a_morph_right_after_a_tempo_jump_leaves_no_note_behind);
  RUN_TEST(a_single_shot_under_a_pulse_ends_the_chord_held_before_it);
  RUN_TEST(ending_a_pulse_does_not_strike_its_beat_twice);
  RUN_TEST(a_refusal_of_the_last_chord_does_not_cost_the_next_its_key);
  RUN_TEST(a_key_pressed_while_the_master_is_silent_answers_and_goes_on_with_it);
  RUN_TEST(a_key_is_answered_without_any_clock);
  RUN_TEST(a_key_under_a_pulse_is_heard_while_the_master_is_silent);
  RUN_TEST(a_change_of_channel_costs_no_beat);

  test_print_result();
  return g_fail ? 1 : 0;
}
