#pragma once

#include <cstddef>
#include <cstdint>

// What travels on the USB and BLE MIDI wires, free of any driver so the host
// tests can feed it the awkward cases.
namespace midi {

// System realtime bytes (0xF8-0xFF) carried by one 4-byte USB-MIDI event
// packet; returns how many of `out` were filled. They have packets of their
// own by the book, but some hosts leave them where they fell inside SysEx.
size_t usb_realtime(const uint8_t packet[4], uint8_t out[3]);

// The same for one BLE MIDI packet: a header, then repeated [timestamp,
// status, data...]. Timestamps have the top bit set and cover all of
// 0x80-0xFF, so a byte is a status only where it follows a timestamp; five
// timestamps in every 128 would otherwise read as clock or transport.
size_t ble_realtime(const uint8_t* packet, size_t size, uint8_t* out, size_t capacity);

struct UsbMidiPort {
  uint8_t interface = 0;
  uint8_t ep_in = 0;
  uint8_t ep_out = 0;  // 0: the device takes no MIDI
};

// The first MIDI Streaming interface with an input endpoint in a USB
// configuration descriptor. Alternate settings other than 0 (USB MIDI 2.0
// devices describe their packet format there) are not what gets claimed, so
// their endpoints are not taken either.
bool find_usb_midi_port(const uint8_t* descriptor, size_t size, UsbMidiPort& out);

}  // namespace midi
