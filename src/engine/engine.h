#pragma once

#include "engine/arpeggiator.h"
#include "engine/chord_distance.h"
#include "engine/chords.h"
#include "engine/midi_clock.h"
#include "engine/midi_scheduler.h"
#include "engine/modifier.h"
#include "engine/performer.h"
#include "engine/progression.h"
#include "engine/pulse_player.h"
#include "engine/rng.h"
#include "engine/solo_player.h"
#include "engine/timing.h"
#include "util/fixed_vec.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "midi/router.h"

namespace engine {

enum class PerformanceMode {
  kChord,   // Immediate chord playback
  kArp,     // Arpeggiated playback
  kStrum    // Strummed playback
};

enum class TriggerMode {
  kOneShot,
  kHeld
};

class Engine {
 public:
  static constexpr app::contract::SourceId kChordSource = 1;
  static constexpr app::contract::SourceId kLeadSource = 2;
  static constexpr app::contract::SourceId kPluckSource = 3;  // pluck(): Harp strings
  static constexpr app::contract::SourceId kSoloSource = 4;   // the improviser
  bool begin();
  void loop();

  void set_router(midi::Router* router);
  void set_note_ledger(NoteLedger* ledger) { scheduler_.set_ledger(ledger); }
  void set_route_mask(uint8_t routes) { scheduler_.set_route_mask(routes); }

  void set_playing(bool playing);
  bool playing() const { return playing_; }

  void set_key(const std::string& key);
  void set_scale(const std::string& scale);
  void set_bpm(float bpm);
  void set_bend_range(int semitones);
  void set_bend_glide_ms(int ms);
  void set_channel(uint8_t channel);
  void set_lead_channel(uint8_t channel);
  int bend_range() const { return bend_range_semitones_; }
  int bend_glide_ms() const { return bend_glide_ms_; }
  uint8_t channel() const { return channel_; }
  uint8_t lead_channel() const { return lead_channel_; }

  ChordLibrary& chord_library() { return chords_; }
  Progression& progression() { return progression_; }
  Timing& timing() { return timing_; }
  Performer& performer() { return performer_; }
  ChordModifier& modifier() { return modifier_; }
  Arpeggiator& arpeggiator() { return arpeggiator_; }
  MidiClock& midi_clock() { return midi_clock_; }
  uint16_t consume_clock_ticks();

  void set_performance_mode(PerformanceMode mode);
  PerformanceMode performance_mode() const { return performance_mode_; }

  // Clear previous chord memory (resets auto-inversion voice leading)
  void clear_prev_chord();
  void shift_prev_chord(int8_t semitones);
  // The inversion the last chord actually sounded in: the manual one, or the
  // one voice leading picked.
  uint8_t sounding_inversion() const { return sounding_inversion_; }

  // Play a specific chord immediately (for manual triggering)
  void play_chord(size_t step_index);

  // Trigger a step in one-shot or held mode. An arpeggio or strum rhythm goes
  // round for as long as it is held; a one-shot plays one round of it, a bar at
  // most, and then lets go by itself.
  // While a pulse runs, the step becomes its harmony instead: the next hit
  // plays it, and nothing is struck off the beat.
  void trigger_step(size_t step_index, TriggerMode mode);
  // Ends what the key held down. Plucked strings, the solo and a pulse have
  // lives of their own and play on.
  void release_held();
  // A key holds a chord, or a one-shot's round is still being played.
  bool held_active() const { return held_active_; }
  // Chords are played as an arpeggio or in a strum rhythm: they repeat by
  // themselves, on the clock.
  bool plays_pattern() const;
  bool held_is_arp() const { return held_is_arp_; }
  bool held_is_strum_rhythm() const { return held_is_strum_rhythm_; }
  size_t held_arp_index() const { return held_arp_index_; }
  size_t held_arp_length() const { return held_arp_sequence_.size(); }

  // Play arbitrary notes through the arp/performer/scheduler pipeline.
  // Unlike trigger_step(), accepts caller-provided MIDI notes instead of
  // looking them up from the progression.
  void play_notes(const std::vector<uint8_t>& notes, uint8_t velocity,
                  TriggerMode mode = TriggerMode::kOneShot);

  // -- Live performance (engine_live.cpp): what the joystick does to the music --

  // The notes of the chord as last voiced, ascending. Empty before the first.
  // While a chord is held this is what is sounding, morphs included.
  const util::FixedVec<uint8_t, 16>& sounding_chord() const { return prev_chord_notes_; }

  // Re-voices the held chord after a modifier change without re-striking it:
  // notes both voicings share keep ringing, the others move. A running
  // arpeggio or strum rhythm carries on in the new harmony. Returns false when
  // no chord is held.
  //
  // The chord to morph into is the held step seen through modifier(): call
  // modifier().set_quality(...) and then this; modifier().reset_quality() and
  // then this goes back. Every morph is voiced from the chord as it was
  // struck, not from the morph before it, so a direction always gives the same
  // notes and going back gives exactly the ones the key played.
  bool morph_held();

  // One plucked note that ends by itself. Plucking a note that still rings
  // re-strikes it. Any other `channel` than 0-15 is the lead channel.
  void pluck(uint8_t note, uint8_t velocity, uint16_t delay_ms, uint16_t length_ms, int channel = -1);

  // Re-attacks the chord of `step_index` in one of pulse_pattern()'s rhythms
  // until pulse_stop(). Hits lie on the clock's beat, so the first may be up
  // to a beat away; a chord already held rings until then. Calling it again
  // voices the chord anew from modifier() and changes rhythm, harmony or
  // loudness without losing the beat.
  void pulse_start(uint8_t direction, size_t step_index, uint8_t velocity);
  void pulse_stop();  // a chord still held on its key goes back to sustaining
  bool pulse_active() const { return pulse_direction_ >= 0; }
  int8_t pulse_direction() const { return pulse_direction_; }
  uint8_t pulse_tick() const { return pulse_tick_; }  // position in the pattern

  // The improviser. Call on every pass with the stick's current state;
  // control.active == false ends the solo.
  void solo_update(const SoloControl& control, const SoloHarmony& harmony);
  bool solo_active() const { return solo_control_.active; }
  // The improviser as far as it has been heard: what is planned but has not
  // sounded yet can still change.
  const SoloPlayer& solo() const { return solo_plan_.empty() ? solo_ : solo_plan_[0].before; }

  // Every note sounding now, whoever plays it, each once.
  util::FixedVec<uint8_t, 32> active_notes() { return scheduler_.active_notes(); }

  // Silence all notes immediately. Pulse, solo and held chord end with them:
  // nothing sounds again until it is played.
  void all_notes_off();
  void invalidate_source(app::contract::SourceId source);

 private:
  void play_step(uint64_t now_ms);
  void move_lead(uint8_t channel);
  void silence_all_sources();
  uint8_t resolve_root(const ProgressionStep& step) const;
  static constexpr size_t kMaxChordNotes = 16;
  static constexpr size_t kMaxArpSeq = 64;  // 8 notes * 4 oct * 2 (up-down)

  using ChordNotes = util::FixedVec<uint8_t, kMaxChordNotes>;

  ChordNotes build_chord(const ProgressionStep& step) const;
  // `morph`: another shape of the chord already struck, not the next chord.
  ChordNotes voice_chord(ProgressionStep step, bool morph = false);
  ChordNotes strike_voicing(size_t step_index);  // a new chord: led from the last one
  ChordNotes morph_voicing(size_t step_index);   // the same chord, modifiers changed
  void apply_voicing_spread(ChordNotes& notes, uint8_t root_note) const;
  util::FixedVec<uint8_t, kMaxArpSeq> generate_arp_sequence(const ChordNotes& base_notes);
  static uint16_t get_arp_ticks_per_step(ArpRate rate);
  const Chord* find_chord(const std::string& quality) const;
  const Scale* find_scale(const std::string& name) const;

  // Everything that plays in time is planned a little ahead of the clock, each
  // deadline computed from the beat, and handed to the scheduler. A plan
  // remembers what has not sounded yet so a change of harmony can take it back.
  struct Planned {
    double tick = 0.0;
    uint64_t due_ms = 0;  // when its first event is sent
    size_t index = 0;     // arpeggio step or strum hit
  };
  struct Plan {
    util::FixedVec<Planned, 8> ahead;
    double last_tick = -1.0;  // the last attack that sounded
    uint64_t last_ms = 0;
    void sounded_until(uint64_t now_ms);
  };
  using HitEvents = util::FixedVec<ScheduledEvent, 2 * kMaxChordNotes + 1>;

  uint64_t tick_ms(double tick) const;    // when a clock tick falls
  double tick_now() const;                // the clock's position, with fraction
  double plan_until() const;              // how far ahead attacks may be planned
  double swing_ticks(uint32_t step, uint16_t ticks_per_step) const;
  // Drops the part of the plan that has not sounded; true when `next` was
  // filled with the first attack taken back.
  bool take_back(app::contract::SourceId source, Plan& plan, Planned& next);
  void clock_moved();                     // tick numbers started over
  void collect_admission_failures();

  // `one_round`: a one-shot of a pattern.
  void begin_held(const ChordNotes& notes, uint8_t velocity, app::contract::SourceId source,
                  bool one_round = false);
  void sound_held();  // answers the key
  void set_held_chord(const ChordNotes& notes);
  uint8_t held_channel() const { return held_source_ == kLeadSource ? lead_channel_ : channel_; }
  // Before and after a change that what is planned already does not know of.
  void take_back_plans();
  void plan_again();
  void replan_held();
  void fall_in_held(double from_tick);  // rejoin the beat at or after this tick
  // The service functions top up their plan. loop() calls them on every pass,
  // and whatever takes part of a plan back calls them at once, so nothing is
  // late however long the next pass takes.
  void service_held(uint64_t now_ms);
  // Both plan up to a tick, and return false when a one-shot has nothing left.
  bool plan_arp(uint64_t now_ms, double until);
  bool plan_strum(uint64_t now_ms, double until);
  uint32_t arp_round(size_t sequence_length) const;  // steps a one-shot plays
  std::vector<NoteEvent> render_arp_round(const ChordNotes& notes, uint64_t now_ms, uint8_t velocity,
                                          uint8_t channel);
  void add_hit(HitEvents& batch, const ChordNotes& notes, uint8_t velocity, uint8_t channel,
               app::contract::SourceId source, uint64_t hit_ms, uint64_t max_spread_ms,
               uint64_t length_ms, uint64_t end_ms);
  void reset_held_state();

  // Time is passing and the tick numbers kept here are still the clock's.
  bool clock_ready() const {
    const auto timeline = midi_clock_.timeline();
    return timeline.running && timeline.epoch == clock_epoch_;
  }
  // And it reaches the present: a master that goes quiet is soon no longer
  // followed, though it takes the clock two seconds to give it up for lost.
  bool clock_follows() const { return clock_ready() && plan_until() >= tick_now(); }
  // A pulse only takes over from the held chord while the clock runs; with an
  // external master stopped or silent, keys sustain as usual.
  bool pulse_running() const { return pulse_active() && clock_follows(); }
  struct PulseAttack { uint32_t tick; uint8_t accent; };
  static PulseAttack next_pulse_attack(const PulsePattern& pattern, uint32_t from_tick);
  void set_pulse_chord(const ChordNotes& notes);
  void repeat_pulse_hit(uint64_t now_ms);
  void add_pulse_hit(uint64_t hit_ms, uint64_t end_ms, uint8_t accent);
  void stop_pulse();
  void service_pulse(uint64_t now_ms);

  void start_solo(const SoloHarmony& harmony);
  void end_solo();
  void stop_solo();
  void take_back_solo();
  void service_solo(uint64_t now_ms);
  static void admission_failed(void* owner, app::contract::SourceId source);

  midi::Router* router_ = nullptr;
  MidiScheduler scheduler_;
  bool playing_ = false;
  size_t step_index_ = 0;
  uint64_t last_step_ms_ = 0;
  int bend_range_semitones_ = 12;
  int bend_glide_ms_ = 120;
  std::string key_ = "C";
  std::string scale_name_ = "Major";
  std::unordered_map<std::string, int> key_offsets_;
  uint8_t channel_ = 0;
  uint8_t lead_channel_ = 0;
  bool lead_channel_explicit_ = false;

  ChordLibrary chords_;
  Progression progression_;
  Timing timing_;
  Performer performer_;
  ChordModifier modifier_;
  Arpeggiator arpeggiator_;
  MidiClock midi_clock_;
  PerformanceMode performance_mode_ = PerformanceMode::kChord;

  // Held note state
  bool held_active_ = false;
  app::contract::SourceId held_source_ = kChordSource;  // kLeadSource for play_notes()
  size_t held_step_index_ = 0;
  ChordNotes held_notes_;
  uint8_t held_velocity_ = 100;
  Plan held_plan_;
  double held_next_tick_ = 0.0;   // next arpeggio step before swing, or this strum bar
  double held_bar_tick_ = 0.0;    // a bar of the arpeggio began here: with its key, or on the clock's
  bool held_one_round_ = false;   // a one-shot: ends by itself
  bool held_is_arp_ = false;
  util::FixedVec<uint8_t, kMaxArpSeq> held_arp_sequence_;
  size_t held_arp_index_ = 0;     // steps since the key went down
  bool held_is_strum_rhythm_ = false;
  size_t held_rhythm_hit_index_ = 0;  // Next hit to play in pattern

  // Previous chord notes for auto-inversion voice leading (sorted ascending)
  ChordNotes prev_chord_notes_;
  // The last chord as it was struck (sorted ascending): what morphs start from.
  ChordNotes struck_notes_;
  size_t struck_step_ = 0;
  uint8_t sounding_inversion_ = 0;
  Rng rng_;

  // Live performance state (engine_live.cpp)
  int8_t pulse_direction_ = -1;
  uint8_t pulse_tick_ = 0;
  uint8_t pulse_velocity_ = 100;
  size_t pulse_step_index_ = 0;
  ChordNotes pulse_notes_;
  Plan pulse_plan_;
  uint32_t pulse_next_tick_ = 0;     // no hit before this one
  uint32_t pulse_first_strike_ = 0;  // anything older belongs to the held chord

  SoloPlayer solo_;
  SoloControl solo_control_{};
  // Each planned step keeps the player as it was before inventing it, so the
  // line can be thought again from there when the harmony moves.
  struct SoloPlan { uint32_t tick = 0; uint64_t due_ms = 0; SoloPlayer before; };
  util::FixedVec<SoloPlan, 6> solo_plan_;
  uint32_t solo_next_tick_ = 0;
  bool solo_running_ = false;
  bool solo_ending_ = false;  // told to stop: one last step resolves the line

  uint32_t next_strike_ = 1;  // ids for ScheduledEvent::strike
  // Set from the esp_timer task when the ledger refuses a source's notes;
  // the main loop, which owns all the state above, acts on it.
  std::atomic<uint32_t> failed_sources_{0};

  // How far ahead attacks are planned. A screen refresh can keep the main loop
  // away for about 100 ms; as long as this is longer, it is inaudible.
  static constexpr uint64_t kLookaheadMs = 150;
  static constexpr uint64_t kLateMs = 60;  // an attack missed by more than this stays missed
  static constexpr uint64_t kLateChordMs = 90;  // a chord this far behind a pulse hit was meant for it
  static constexpr uint16_t kTicksPerBeat = 24;
  static constexpr uint16_t kTicksPerSixteenth = 6;
  static constexpr uint16_t kTicksPerBar = 96;
  uint32_t clock_epoch_ = 0;
  uint16_t pending_clock_ticks_ = 0;
};

}  // namespace engine
