#pragma once

#include "midi/recovering_sink.h"
#include <atomic>
#include <stdint.h>

namespace engine { class MidiClock; }

struct ble_gap_event;

namespace midi {

class BleMidi : public RecoveringSink {
 public:
  explicit BleMidi(Router& router);
  ~BleMidi();
  bool begin();
  void loop();

  void enable(bool enabled);
  void set_device_name(const char* name);
  void set_midi_clock(engine::MidiClock* clock) { midi_clock_ = clock; }
  engine::MidiClock* midi_clock() const { return midi_clock_; }
  bool is_enabled() const { return enabled_; }
  bool is_connected() const { return connected_; }
  bool is_available() const override { return enabled_ && connected_; }
  app::contract::TransportState transport_state() const override;

  void set_own_addr_type(uint8_t type) { own_addr_type_ = type; }

  void start_advertising();  // Exposed for callbacks

 private:
  bool link_ready() const override { return initialized_ && enabled_ && connected_ && subscribed_; }
  bool write_message(const uint8_t* message, size_t size) override;
  static int gap_event_callback(struct ble_gap_event* event, void* arg);
  static void nimble_host_task(void* param);

  Router& router_;
  engine::MidiClock* midi_clock_ = nullptr;
  // Written by the NimBLE host task, read by whoever sends.
  std::atomic<bool> connected_{false};
  std::atomic<bool> subscribed_{false};
  bool enabled_ = false;
  bool initialized_ = false;
  uint8_t own_addr_type_ = 0;
  uint16_t conn_handle_ = 0;
  uint16_t midi_char_val_handle_ = 0;
  char device_name_[32] = "ChordESP32";
};

}  // namespace midi
