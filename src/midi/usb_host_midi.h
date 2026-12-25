#pragma once

#include "midi/midi_thru.h"
#include "midi/recovering_sink.h"
#include <atomic>
#include <stdint.h>

namespace engine { class MidiClock; }

namespace midi {

// Internal state (heap-allocated; opaque to callers).
struct UsbHostCtx;

// USB Host MIDI transport.
//
// When enabled, the ESP32-S3 USB OTG peripheral is placed in host mode.
// This is mutually exclusive with UsbDeviceMidi (device mode).
// Use case: receive MIDI clock and notes from an external USB MIDI device
// (drum machine, external player, etc.) and optionally forward output back to it.
//
// Received clock bytes (0xF8-0xFC) are fed to MidiClock.
// Received notes/CC/bend are forwarded to the Router.
// send_*() methods forward MIDI out to the connected USB device.
class UsbHostMidi : public RecoveringSink {
 public:
  explicit UsbHostMidi(Router& router);
  ~UsbHostMidi();

  bool begin();
  void loop();
  void enable(bool enabled);

  void set_midi_clock(engine::MidiClock* c) { midi_clock_ = c; }
  engine::MidiClock* midi_clock() const { return midi_clock_; }
  MidiThru& thru() { return thru_; }

  bool is_enabled()   const { return enabled_; }
  bool is_connected() const { return connected_; }
  bool is_available() const override { return enabled_ && connected_; }

  // Called from USB task callbacks — do not call from application code.
  void on_device_ready();
  void on_device_gone();
  void on_output_lost() { note_link_lost(); }

 private:
  bool link_ready() const override { return enabled_ && connected_ && takes_midi_; }
  bool write_message(const uint8_t* message, size_t size) override;

  static void host_lib_task(void* arg);
  static void client_task(void* arg);

  Router&            router_;
  MidiThru           thru_;
  engine::MidiClock* midi_clock_  = nullptr;
  bool               enabled_     = false;
  std::atomic<bool>  connected_{false};
  std::atomic<bool>  takes_midi_{false};  // the device has an input for us
  bool               initialized_ = false;
  UsbHostCtx*        ctx_         = nullptr;
};

}  // namespace midi
