// Stub implementations of BLE MIDI and USB Device MIDI for native host tests.
// These classes have NimBLE / TinyUSB hardware dependencies that can't link
// on the host.  The stubs satisfy the linker without any real functionality.
#include "midi/ble_midi.h"
#include "midi/usb_device_midi.h"

namespace stub {
bool ble_linked = false, usb_linked = false;
}

// --- BleMidi stubs ---
namespace midi {

BleMidi::BleMidi(Router& r) : router_(r) { r.register_sink(this); }
BleMidi::~BleMidi() = default;
bool BleMidi::begin()                        { return true; }
void BleMidi::loop()                         { connected_ = enabled_ && stub::ble_linked; }
void BleMidi::enable(bool e)                 { enabled_ = e; }
void BleMidi::set_device_name(const char*)   {}
void BleMidi::start_advertising()            {}
bool BleMidi::write_message(const uint8_t*, size_t) { return true; }
int  BleMidi::gap_event_callback(struct ble_gap_event*, void*) { return 0; }
void BleMidi::nimble_host_task(void*)        {}
app::contract::TransportState BleMidi::transport_state() const {
  return enabled_ && connected_ ? app::contract::TransportState::Connected
                                : app::contract::TransportState::Disconnected;
}

// --- UsbDeviceMidi stubs ---

UsbDeviceMidi::UsbDeviceMidi(Router& r) : router_(r) { r.register_sink(this); }
bool UsbDeviceMidi::begin()                   { return true; }
void UsbDeviceMidi::loop()                    { connected_ = enabled_ && stub::usb_linked; }
void UsbDeviceMidi::enable(bool e)            { enabled_ = e; }
bool UsbDeviceMidi::link_ready() const        { return enabled_ && connected_; }
bool UsbDeviceMidi::write_message(const uint8_t*, size_t) { return true; }
app::contract::TransportState UsbDeviceMidi::transport_state() const {
  return enabled_ && connected_ ? app::contract::TransportState::Connected
                                : app::contract::TransportState::Disconnected;
}

}  // namespace midi
