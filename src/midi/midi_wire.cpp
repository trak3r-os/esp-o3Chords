#include "midi/midi_wire.h"

namespace midi {

size_t usb_realtime(const uint8_t packet[4], uint8_t out[3]) {
  // Message bytes per Code Index Number (USB MIDI 1.0, table 4-1).
  static constexpr uint8_t kSize[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};
  const uint8_t size = kSize[packet[0] & 0x0F];
  size_t count = 0;
  for (uint8_t i = 1; i <= size; ++i)
    if (packet[i] >= 0xF8) out[count++] = packet[i];
  return count;
}

size_t ble_realtime(const uint8_t* packet, size_t size, uint8_t* out, size_t capacity) {
  if (size < 3 || !(packet[0] & 0x80)) return 0;
  size_t count = 0;
  bool after_timestamp = false;
  for (size_t i = 1; i < size && count < capacity; ++i) {
    const uint8_t b = packet[i];
    if (!(b & 0x80)) { after_timestamp = false; continue; }     // data
    if (!after_timestamp) { after_timestamp = true; continue; }  // timestamp
    after_timestamp = false;                                     // status
    if (b >= 0xF8) out[count++] = b;
  }
  return count;
}

bool find_usb_midi_port(const uint8_t* descriptor, size_t size, UsbMidiPort& out) {
  constexpr uint8_t kInterface = 0x04, kEndpoint = 0x05;
  constexpr uint8_t kAudioClass = 0x01, kMidiStreaming = 0x03, kBulk = 0x02;
  UsbMidiPort port;
  bool in_midi = false;
  for (size_t at = 0; at + 2 <= size;) {
    const uint8_t* d = descriptor + at;
    const size_t length = d[0];
    if (length < 2 || at + length > size) break;
    if (d[1] == kInterface && length >= 9) {
      if (port.ep_in) break;
      in_midi = d[3] == 0 && d[5] == kAudioClass && d[6] == kMidiStreaming;
      port = {};
      port.interface = d[2];
    } else if (in_midi && d[1] == kEndpoint && length >= 7 && (d[3] & 0x02) == kBulk) {
      // Bulk, or the interrupt endpoints a few devices use instead.
      uint8_t& slot = (d[2] & 0x80) ? port.ep_in : port.ep_out;
      if (!slot) slot = d[2];
    }
    at += length;
  }
  if (!port.ep_in) return false;
  out = port;
  return true;
}

}  // namespace midi
