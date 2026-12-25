#pragma once

#include <algorithm>
#include <cstdint>

namespace app {

// When to write the settings to flash.
//
// A flash write stops both cores for milliseconds, tens of them when a sector
// has to be erased, and every note due meanwhile is late. So it waits until the
// player has stopped editing and nothing has sounded for a moment; a drone or a
// running arpeggio cannot put it off for ever, or a power cut would lose the
// whole evening's edits.
class Autosave {
 public:
  static constexpr uint32_t kIdleMs = 1000;      // after the last edit
  static constexpr uint32_t kQuietMs = 400;      // longer than the gaps of an arpeggio
  static constexpr uint32_t kMaxWaitMs = 30000;  // for silence, once editing stopped
  static constexpr uint32_t kMaxRetryMs = 60000;

  // Call on every pass; true when it is time to save.
  bool due(uint32_t now, bool unsaved, uint32_t last_edit_ms, bool sounding) {
    if (sounding || !started_) last_sound_ms_ = now;
    started_ = true;
    if (!unsaved) return false;
    const uint32_t idle = now - last_edit_ms;
    if (idle < kIdleMs) return false;
    if (failures_ && now - last_failure_ms_ < retry_ms()) return false;
    return now - last_sound_ms_ >= kQuietMs || idle >= kIdleMs + kMaxWaitMs;
  }

  void saved() { failures_ = 0; }
  void failed(uint32_t now) {
    last_failure_ms_ = now;
    if (failures_ < 0xFF) ++failures_;
  }
  // Failing repeatedly: worth telling the player.
  bool failing() const { return failures_ >= 3; }

 private:
  // Each failed write wears the flash and stalls the player again.
  uint32_t retry_ms() const { return std::min<uint32_t>(1000u << std::min<uint8_t>(failures_, 6), kMaxRetryMs); }

  uint32_t last_sound_ms_ = 0;
  uint32_t last_failure_ms_ = 0;
  uint8_t failures_ = 0;
  bool started_ = false;
};

}  // namespace app
