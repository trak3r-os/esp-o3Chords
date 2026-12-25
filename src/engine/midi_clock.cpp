#include "engine/midi_clock.h"

#include "esp_log.h"
#include "esp_timer.h"
#include <algorithm>

static const char* TAG = "MidiClock";

namespace engine {

void MidiClock::feed_byte(uint8_t status_byte, ClockSource source) {
  switch (status_byte) {
    case 0xF8:  // Timing Clock
      // The first source to reach the clock owns it until timeout or mode
      // change. This prevents USB and BLE from producing a blended tempo.
      {
        uint8_t owner = pending_source_.load(std::memory_order_relaxed);
        if (owner != 0 && owner != static_cast<uint8_t>(source)) return;
        if (owner == 0 && !pending_source_.compare_exchange_strong(
                owner, static_cast<uint8_t>(source), std::memory_order_relaxed)) return;
      }
      // The time goes first: update() must never count a tick and still read
      // the time of the one before.
      latest_tick_us_.store(static_cast<uint64_t>(esp_timer_get_time()),
                            std::memory_order_relaxed);
      fed_ticks_.fetch_add(1, std::memory_order_release);
      pending_source_.store(static_cast<uint8_t>(source),
                            std::memory_order_relaxed);
      break;
    case 0xFA:  // Start
    case 0xFB:  // Continue
    case 0xFC:  // Stop
      {
        uint8_t owner = pending_source_.load(std::memory_order_relaxed);
        if (owner != 0 && owner != static_cast<uint8_t>(source)) return;
        if (owner == 0 && !pending_source_.compare_exchange_strong(
                owner, static_cast<uint8_t>(source), std::memory_order_relaxed)) return;
      }
      // Ticks not counted yet came before the Start and are not part of the
      // song it begins.
      if (status_byte == 0xFA)
        start_mark_.store(fed_ticks_.load(std::memory_order_relaxed), std::memory_order_relaxed);
      else
        pause_mark_.store(fed_ticks_.load(std::memory_order_relaxed), std::memory_order_relaxed);
      pending_transport_source_.store(static_cast<uint8_t>(source), std::memory_order_relaxed);
      pending_transport_.store(status_byte, std::memory_order_release);
      break;
    default:
      break;
  }
}

void MidiClock::set_mode(ClockMode mode) {
  if (mode_ == mode) return;
  mode_ = mode;
  // Reset internal tick generator on mode change.
  last_update_us_ = kNever;
  internal_tick_remainder_ = 0.0;
  seen_ticks_ = fed_ticks_.load(std::memory_order_relaxed);
  pending_source_.store(0, std::memory_order_relaxed);
  pending_transport_.store(0, std::memory_order_relaxed);
  pending_transport_source_.store(0, std::memory_order_relaxed);
  transport_stop_seen_ = false;
  downbeat_pending_ = resume_pending_ = false;
  arrival_count_ = 0;
  ++epoch_;
  if (mode == ClockMode::kInternal) {
    synced_ = false;
    active_source_ = ClockSource::kNone;
    ESP_LOGI(TAG, "Clock mode: Internal");
  } else if (mode == ClockMode::kAuto) {
    ESP_LOGI(TAG, "Clock mode: Auto");
  } else {
    ESP_LOGI(TAG, "Clock mode: External");
  }
}

uint16_t MidiClock::update(uint64_t now_us) {
  // --- External clock processing (for Auto and External modes) ---
  if (mode_ != ClockMode::kInternal) {
    // Process transport commands
    uint8_t cmd = pending_transport_.exchange(0, std::memory_order_acquire);
    const uint8_t cmd_source = pending_transport_source_.exchange(0, std::memory_order_relaxed);
    const uint8_t owner = pending_source_.load(std::memory_order_relaxed);
    if (cmd != 0 && cmd_source != 0 && owner != 0 && cmd_source != owner) cmd = 0;
    if (cmd != 0) {
      last_activity_us_ = now_us;
      // BLE delivers ticks and commands together. The ticks before a Stop still
      // belong to the song, those before a Continue do not.
      const uint32_t before_pause = pause_mark_.load(std::memory_order_relaxed) - seen_ticks_;
      switch (cmd) {
        case 0xFA:  // Start
          transport_state_ = TransportState::kPlaying;
          transport_stop_seen_ = false;
          // Most masters keep their tempo and restart their beat, so the line
          // starts over and the tempo stays until the new one is long enough.
          arrival_count_ = 0;
          downbeat_pending_ = true;
          resume_pending_ = true;
          ESP_LOGI(TAG, "Transport: Start");
          break;
        case 0xFB:  // Continue
          if (transport_stop_seen_) position_ -= before_pause;
          transport_state_ = TransportState::kPlaying;
          transport_stop_seen_ = false;
          arrival_count_ = 0;
          resume_pending_ = true;
          ESP_LOGI(TAG, "Transport: Continue");
          break;
        case 0xFC:  // Stop
          if (!transport_stop_seen_) position_ += before_pause;
          transport_state_ = TransportState::kStopped;
          transport_stop_seen_ = true;
          ESP_LOGI(TAG, "Transport: Stop");
          break;
      }
    }

    // Process accumulated external ticks
    const uint32_t fed = fed_ticks_.load(std::memory_order_acquire);
    const uint32_t ticks = fed - seen_ticks_;
    seen_ticks_ = fed;
    const uint64_t tick_us = latest_tick_us_.load(std::memory_order_relaxed);
    const uint8_t src = pending_source_.load(std::memory_order_relaxed);

    if (ticks > 0 && tick_us > 0) {
      const auto incoming_source = static_cast<ClockSource>(src);
      if (active_source_ != ClockSource::kNone && active_source_ != incoming_source) {
        // A new transport must relock from its own timing; never combine the
        // accumulated interval or position of two physical sources.
        synced_ = false;
        avg_interval_us_ = 0.0f;
        arrival_count_ = 0;
        position_ = 0;
        ++epoch_;
      }
      active_source_ = incoming_source;
      const bool was_synced = synced_;

      // Position counts accepted external clock ticks, including the ticks
      // spent acquiring the first lock. Tempo estimation must not reset it.
      // Masters keep the clock running while stopped; those ticks set the
      // tempo but are not part of the song.
      const uint32_t since_start = fed - start_mark_.load(std::memory_order_relaxed);
      if (downbeat_pending_ && since_start > 0) {
        position_ = since_start - 1;
        downbeat_pending_ = false;
      } else if (!transport_stop_seen_) {
        position_ += ticks;
      }
      if (resume_pending_ && !downbeat_pending_) {
        resume_pending_ = false;
        if (synced_) ++epoch_;
      }

      // A pause longer than the slowest tempo's tick breaks the line.
      if (arrival_count_ > 0 && tick_us - last_tick_processed_us_ > uint64_t{kMaxIntervalUs} * ticks) {
        arrival_count_ = 0;
        // After a real gap, a place in time worked out during it lies far ahead.
        if (synced_ && tick_us - last_tick_processed_us_ > uint64_t{2 * kMaxIntervalUs} * ticks) ++epoch_;
      }
      add_arrival(fed, tick_us);
      last_tick_processed_us_ = tick_us;
      fit_arrivals();
      if (synced_ && !was_synced) ++epoch_;
    }

    // Timeout check
    const uint64_t last_realtime_us = std::max(last_tick_processed_us_, last_activity_us_);
    // A tick stamped by a transport task after this pass sampled `now_us` is
    // newer than now; unsigned subtraction would turn that into a huge age
    // and declare a live clock lost.
    if (last_realtime_us > 0 && now_us > last_realtime_us &&
        (now_us - last_realtime_us) > kSyncTimeoutUs) {
      ESP_LOGI(TAG, "External clock lost, reverting to internal");
      synced_ = false;
      active_source_ = ClockSource::kNone;
      arrival_count_ = 0;
      avg_interval_us_ = 0.0f;
      position_ = 0;
      pending_source_.store(0, std::memory_order_relaxed);
      transport_state_ = TransportState::kStopped;
      // A dropout is not a Stop: a clock-only source that comes back must be
      // able to drive ticks again without ever sending Start.
      transport_stop_seen_ = false;
      downbeat_pending_ = resume_pending_ = false;
      ++epoch_;
      // Both timestamps cleared, so this fires once per loss, not every pass.
      last_activity_us_ = 0;
      last_tick_processed_us_ = 0;
    }

    // If synced to external clock, return real tick count.
    if (synced_) {
      last_update_us_ = now_us;
      return transport_stop_seen_ ? 0 : static_cast<uint16_t>(ticks);
    }

    // External mode is a hard sync boundary: without a lock it must not
    // invent attacks from the internal clock. Auto mode may fall back.
    if (mode_ == ClockMode::kExternal) {
      last_update_us_ = now_us;
      internal_tick_remainder_ = 0.0;
      return 0;
    }
  }

  // --- Internal PPQ tick generation (kInternal, or Auto/External without sync) ---
  // Synthesize 24-PPQ ticks from elapsed time and internal BPM.
  if (now_us < last_update_us_) {  // the first time, too
    last_update_us_ = now_us;
    internal_tick_remainder_ = 0.0;
    ++epoch_;
    return 0;
  }

  uint64_t elapsed_us = now_us - last_update_us_;
  last_update_us_ = now_us;

  const double tick_interval_us = internal_interval_us();
  double total = internal_tick_remainder_ + static_cast<double>(elapsed_us);
  uint16_t gen_ticks = static_cast<uint16_t>(total / tick_interval_us);
  internal_tick_remainder_ = total - (gen_ticks * tick_interval_us);

  internal_position_ += gen_ticks;
  return gen_ticks;
}

void MidiClock::add_arrival(uint32_t tick, uint64_t us) {
  arrivals_[arrival_head_] = {tick, us};
  arrival_head_ = static_cast<uint8_t>((arrival_head_ + 1) % kFitTicks);
  if (arrival_count_ < kFitTicks) ++arrival_count_;
}

void MidiClock::fit_arrivals() {
  const auto nth_newest = [this](uint8_t back) -> const Arrival& {
    return arrivals_[(arrival_head_ + kFitTicks - 1 - back) % kFitTicks];
  };
  // Measured back from the newest arrival, which keeps the numbers small
  // enough for single precision.
  const Arrival& newest = nth_newest(0);
  float n = 0, sum_t = 0, sum_u = 0;
  uint32_t span = 0;
  uint8_t used = 0;
  for (; used < arrival_count_; ++used) {
    const uint32_t back = newest.tick - nth_newest(used).tick;
    if (back > kFitTicks) break;
    span = back;
    n += 1.0f;
    sum_t -= static_cast<float>(back);
    sum_u -= static_cast<float>(newest.us - nth_newest(used).us);
  }
  const float mean_t = sum_t / n, mean_u = sum_u / n;
  float cov = 0, var = 0;
  for (uint8_t i = 0; i < used; ++i) {
    const float t = -static_cast<float>(newest.tick - nth_newest(i).tick) - mean_t;
    const float u = -static_cast<float>(newest.us - nth_newest(i).us) - mean_u;
    cov += t * u;
    var += t * t;
  }
  // After a Start the new line is short for a moment; until it is as good as
  // the tempo already known, only the beat follows it.
  if (var > 0.0f && (!synced_ || span >= std::min(fit_span_, kFitTrustTicks))) {
    const float interval = cov / var;
    if (interval >= kMinIntervalUs && interval <= kMaxIntervalUs) {
      avg_interval_us_ = interval;
      fit_span_ = span;
      external_bpm_ = 60'000'000.0f / (interval * 24.0f);
      if (!synced_) ESP_LOGI(TAG, "Synced to external clock: %.1f BPM", external_bpm_);
      synced_ = true;
    }
  }
  beat_us_ = static_cast<double>(newest.us) + mean_u - avg_interval_us_ * mean_t;
}

double MidiClock::internal_interval_us() const {
  return 60'000'000.0 / (std::max(1.0, static_cast<double>(internal_bpm_)) * 24.0);
}

void MidiClock::set_internal_bpm(float bpm) {
  if (bpm == internal_bpm_) return;
  const double before = internal_interval_us();
  internal_bpm_ = bpm;
  // The part of a tick already elapsed keeps its share of the new tick length;
  // otherwise turning the tempo up could skip a tick.
  internal_tick_remainder_ *= internal_interval_us() / before;
}

float MidiClock::effective_bpm() const {
  if (mode_ == ClockMode::kInternal) {
    return internal_bpm_;
  }
  return synced_ ? external_bpm_ : internal_bpm_;
}

MidiClock::Snapshot MidiClock::snapshot() const {
  Snapshot result;
  result.mode = mode_;
  result.source = (mode_ == ClockMode::kInternal)
                      ? ClockSource::kNone : active_source_;
  if (mode_ != ClockMode::kInternal && !synced_ && mode_ == ClockMode::kAuto)
    result.source = ClockSource::kNone;
  result.running = transport_state_ == TransportState::kPlaying;
  result.tempo = effective_bpm();
  result.position = timeline().tick;
  result.locked = synced_;
  result.stopped = transport_stop_seen_;
  return result;
}

MidiClock::Timeline MidiClock::timeline() const {
  Timeline result;
  result.epoch = epoch_;
  if (mode_ == ClockMode::kExternal || on_external()) {
    result.external = true;
    result.running = synced_ && !transport_stop_seen_ && !resume_pending_ &&
                     (mode_ != ClockMode::kExternal || transport_state_ == TransportState::kPlaying);
    result.tick = position_;
    result.tick_us = beat_us_;
    result.interval_us = avg_interval_us_ > 0.0f ? avg_interval_us_ : internal_interval_us();
    return result;
  }
  result.running = last_update_us_ != kNever;
  result.tick = internal_position_;
  if (result.running) result.tick_us = static_cast<double>(last_update_us_) - internal_tick_remainder_;
  result.interval_us = internal_interval_us();
  return result;
}

}  // namespace engine
