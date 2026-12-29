#pragma once

#include <atomic>
#include <cstdint>

namespace engine {

enum class ClockMode : uint8_t {
  kInternal = 0,  // Ignore external clock
  kAuto = 1,      // Use external when present, fallback to internal
  kExternal = 2,  // External only (falls back gracefully if no clock)
};

enum class ClockSource : uint8_t {
  kNone = 0,
  kUsb = 1,
  kBle = 2,
};

enum class TransportState : uint8_t {
  kStopped = 0,
  kPlaying = 1,
};

class MidiClock {
 public:
  // Called from any task (USB loop or BLE NimBLE task).
  // Thread-safe: uses atomics only.
  void feed_byte(uint8_t status_byte, ClockSource source);

  // Called from main loop only (~every 10ms).
  // Returns number of MIDI clock ticks processed this call (for tick-driven scheduling).
  uint16_t update(uint64_t now_us);

  void set_mode(ClockMode mode);
  ClockMode mode() const { return mode_; }

  void set_internal_bpm(float bpm);

  // Returns external BPM when synced, internal BPM otherwise.
  float effective_bpm() const;

  bool is_synced() const { return synced_; }
  ClockSource active_source() const { return active_source_; }
  TransportState transport_state() const { return transport_state_; }

  // A stable projection consumed by musical producers.  Producers must use
  // this state rather than deriving tempo or source ownership themselves.
  struct Snapshot {
    ClockMode mode = ClockMode::kInternal;
    ClockSource source = ClockSource::kNone;
    bool running = false;
    float tempo = 120.0f;
    // Ticks into the song. After a Start the first tick received is tick 0,
    // so multiples of 24 are the master's beats. Frozen while stopped.
    uint32_t position = 0;
    bool locked = false;
    bool stopped = false;  // the external master sent Stop
  };
  Snapshot snapshot() const;

  // Where the beat lies in wall-clock time. Whatever plays in time computes
  // each deadline from here, so nothing drifts away from the clock and a
  // deadline does not depend on when the main loop got round to it.
  struct Timeline {
    // Changes whenever tick numbers start over or change owner, and when a
    // master that fell silent goes on: tick numbers kept from another epoch
    // mean nothing.
    uint32_t epoch = 0;
    bool running = false;  // time is passing: internal clock, or a master that plays
    bool external = false;
    uint32_t tick = 0;     // the last tick that has passed (Snapshot::position)
    double tick_us = 0.0;  // when it passed
    double interval_us = 60'000'000.0 / (120.0 * 24.0);
    double tick_at(double us) const { return tick + (us - tick_us) / interval_us; }
    double us_at(double at_tick) const { return tick_us + (at_tick - tick) * interval_us; }
  };
  Timeline timeline() const;

 private:
  // Tempo and beat come from the straight line through the arrival times of
  // the last two beats' worth of ticks. BLE delivers ticks in bundles, one per
  // connection event; averaging the interval of each bundle weighs a bundle of
  // one like a bundle of three and settles on the wrong tempo.
  static constexpr uint8_t kFitTicks = 48;
  static constexpr uint32_t kFitTrustTicks = 12;  // span at which a line is good enough to keep
  static constexpr uint64_t kSyncTimeoutUs = 2'000'000;
  static constexpr uint32_t kMinIntervalUs = 5'000;   // ~500 BPM max
  static constexpr uint32_t kMaxIntervalUs = 125'000;  // ~20 BPM min

  ClockMode mode_ = ClockMode::kInternal;
  float internal_bpm_ = 120.0f;

  // Atomic exchange with transport tasks
  std::atomic<uint32_t> fed_ticks_{0};   // every tick ever accepted; wraps
  std::atomic<uint32_t> start_mark_{0};  // fed_ticks_ when the last Start came
  std::atomic<uint32_t> pause_mark_{0};  // and when the last Stop or Continue did
  std::atomic<uint64_t> latest_tick_us_{0};
  std::atomic<uint8_t> pending_transport_{0};  // 0 or 0xFA/0xFB/0xFC
  std::atomic<uint8_t> pending_transport_source_{0};
  std::atomic<uint8_t> pending_source_{0};

  // Main-task-only state
  bool synced_ = false;
  ClockSource active_source_ = ClockSource::kNone;
  TransportState transport_state_ = TransportState::kStopped;
  bool transport_stop_seen_ = false;
  float external_bpm_ = 0.0f;
  float avg_interval_us_ = 0.0f;
  uint64_t last_tick_processed_us_ = 0;
  uint64_t last_activity_us_ = 0;
  uint32_t position_ = 0;
  uint32_t seen_ticks_ = 0;        // fed_ticks_ already counted
  bool downbeat_pending_ = false;  // Start seen: the next tick is tick 0
  bool resume_pending_ = false;    // Start or Continue seen, its first tick not yet
  double beat_us_ = 0.0;           // when tick position_ passed, off the fitted line
  uint32_t epoch_ = 1;

  struct Arrival { uint32_t tick; uint64_t us; };  // tick in fed_ticks_ numbering
  Arrival arrivals_[kFitTicks]{};
  uint8_t arrival_count_ = 0;
  uint8_t arrival_head_ = 0;  // where the next one goes
  uint32_t fit_span_ = 0;     // ticks spanned by the line avg_interval_us_ came from
  void add_arrival(uint32_t tick, uint64_t us);
  void fit_arrivals();

  // Internal PPQ tick generation (used when no external clock is active)
  static constexpr uint64_t kNever = UINT64_MAX;
  uint64_t last_update_us_ = kNever;
  double internal_tick_remainder_ = 0.0;
  uint32_t internal_position_ = 0;
  bool on_external() const { return synced_ && mode_ != ClockMode::kInternal; }
  double internal_interval_us() const;
};

}  // namespace engine
