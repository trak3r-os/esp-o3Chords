#pragma once

#include "midi/recovering_sink.h"
#include <stdint.h>

namespace engine { class MidiClock; }

namespace midi {

class UsbDeviceMidi : public RecoveringSink {
 public:
  explicit UsbDeviceMidi(Router& router);
  bool begin();
  void loop();

  void enable(bool enabled);
  void set_midi_clock(engine::MidiClock* clock) { midi_clock_ = clock; }
  bool is_enabled() const { return enabled_; }
  bool is_connected() const { return connected_; }
  bool is_available() const override { return enabled_ && connected_; }
  app::contract::TransportState transport_state() const override;

 private:
  bool link_ready() const override;
  bool write_message(const uint8_t* message, size_t size) override;

  Router& router_;
  engine::MidiClock* midi_clock_ = nullptr;
  bool enabled_ = false;
  bool connected_ = false;
  bool initialized_ = false;
};

}  // namespace midi
