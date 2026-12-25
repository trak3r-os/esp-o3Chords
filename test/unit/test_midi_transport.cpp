// Tests: what USB and BLE MIDI carry, and what a receiver is left with when a
// link pushes back, drops out or the instrument behind it is unplugged.
#include "../framework.h"
#include "midi/midi_thru.h"
#include "midi/midi_wire.h"
#include "midi/recovering_sink.h"

#include <map>
#include <set>
#include <utility>
#include <vector>

using app::contract::SendResult;
using app::contract::TransportState;
using Bytes = std::vector<uint8_t>;

// ---------------------------------------------------------------------------
// Wire formats
// ---------------------------------------------------------------------------

static Bytes usb_clock_bytes(const Bytes& packets) {
  Bytes out;
  for (size_t at = 0; at + 4 <= packets.size(); at += 4) {
    uint8_t found[3];
    const size_t count = midi::usb_realtime(&packets[at], found);
    out.insert(out.end(), found, found + count);
  }
  return out;
}

static Bytes ble_clock_bytes(const Bytes& packet) {
  uint8_t found[32];
  const size_t count = midi::ble_realtime(packet.data(), packet.size(), found, sizeof(found));
  return Bytes(found, found + count);
}

static void test_usb_clock_is_read_wherever_the_host_puts_it() {
  // Its own packet on any cable, as class-compliant hosts send it.
  ASSERT_TRUE(usb_clock_bytes({0x0F, 0xF8, 0, 0, 0x3F, 0xFA, 0, 0}) == (Bytes{0xF8, 0xFA}));
  // In the middle of a SysEx.
  ASSERT_TRUE(usb_clock_bytes({0x04, 0xF0, 0x7D, 0xF8, 0x05, 0xF7, 0, 0}) == (Bytes{0xF8}));
  // Note data and leftover padding are not clock.
  ASSERT_TRUE(usb_clock_bytes({0x09, 0x90, 60, 100, 0x05, 0xF7, 0xF8, 0xF8, 0x00, 0xF8, 0, 0}).empty());
}

static void test_ble_timestamps_are_never_taken_for_clock() {
  // Header, timestamp 0xF8, note on, then running status with timestamp 0xFA.
  ASSERT_TRUE(ble_clock_bytes({0x80, 0xF8, 0x90, 60, 100, 0xFA, 64, 100}).empty());
  // The clock itself, right after a timestamp of the same value.
  ASSERT_TRUE(ble_clock_bytes({0x80, 0xF8, 0xF8}) == (Bytes{0xF8}));
  // Several messages packed into one packet.
  ASSERT_TRUE(ble_clock_bytes({0x80, 0x85, 0xF8, 0x86, 0x90, 60, 100, 0x87, 0xFC}) == (Bytes{0xF8, 0xFC}));
}

static void test_ble_clock_inside_sysex_and_across_packets() {
  // Clock between SysEx data bytes, and a SysEx that goes on in the next packet.
  ASSERT_TRUE(ble_clock_bytes({0x80, 0x81, 0xF0, 0x7D, 0x01, 0x82, 0xF8, 0x02, 0x03}) == (Bytes{0xF8}));
  ASSERT_TRUE(ble_clock_bytes({0x80, 0x04, 0x05, 0x83, 0xF8, 0x06, 0x84, 0xF7}) == (Bytes{0xF8}));
  ASSERT_TRUE(ble_clock_bytes({0x80}).empty());
  ASSERT_TRUE(ble_clock_bytes({}).empty());
  ASSERT_TRUE(ble_clock_bytes({0x10, 0x81, 0xF8}).empty());  // not a BLE MIDI header
}

static void test_ble_burst_does_not_overrun_the_buffer() {
  Bytes packet{0x80};
  for (int i = 0; i < 100; ++i) { packet.push_back(0x81); packet.push_back(0xF8); }
  uint8_t out[8] = {};
  ASSERT_EQ(midi::ble_realtime(packet.data(), packet.size(), out, 4), size_t{4});
  ASSERT_EQ(out[4], 0);
}

static void append(Bytes& to, const Bytes& more) { to.insert(to.end(), more.begin(), more.end()); }
static Bytes interface_desc(uint8_t number, uint8_t alternate, uint8_t cls, uint8_t subclass) {
  return {9, 0x04, number, alternate, 2, cls, subclass, 0, 0};
}
static Bytes endpoint_desc(uint8_t address) { return {9, 0x05, address, 0x02, 64, 0, 0, 0, 0}; }

static void test_usb_port_is_found_behind_the_audio_control_interface() {
  Bytes d{9, 0x02, 0, 0, 2, 1, 0, 0x80, 50};
  append(d, interface_desc(0, 0, 0x01, 0x01));
  append(d, interface_desc(1, 0, 0x01, 0x03));
  append(d, endpoint_desc(0x02));
  append(d, endpoint_desc(0x81));
  midi::UsbMidiPort port;
  ASSERT_TRUE(midi::find_usb_midi_port(d.data(), d.size(), port));
  ASSERT_EQ(port.interface, 1); ASSERT_EQ(port.ep_in, 0x81); ASSERT_EQ(port.ep_out, 0x02);
}

static void test_usb_port_keeps_to_one_interface_and_setting() {
  // A MIDI 2.0 instrument: same interface, second setting with other endpoints;
  // then a second port. What is claimed is interface 1, setting 0.
  Bytes d{9, 0x02, 0, 0, 3, 1, 0, 0x80, 50};
  append(d, interface_desc(1, 0, 0x01, 0x03));
  append(d, endpoint_desc(0x81));
  append(d, interface_desc(1, 1, 0x01, 0x03));
  append(d, endpoint_desc(0x82));
  append(d, endpoint_desc(0x03));
  append(d, interface_desc(2, 0, 0x01, 0x03));
  append(d, endpoint_desc(0x84));
  append(d, endpoint_desc(0x04));
  midi::UsbMidiPort port;
  ASSERT_TRUE(midi::find_usb_midi_port(d.data(), d.size(), port));
  ASSERT_EQ(port.interface, 1); ASSERT_EQ(port.ep_in, 0x81); ASSERT_EQ(port.ep_out, 0);
}

static void test_usb_descriptor_cut_short_is_not_read_past_its_end() {
  Bytes d = interface_desc(0, 0, 0x01, 0x03);
  append(d, {9, 0x05, 0x81});  // claims 9 bytes, has 3
  midi::UsbMidiPort port;
  ASSERT_FALSE(midi::find_usb_midi_port(d.data(), d.size(), port));
  const Bytes zero_length{0, 0, 0, 0};
  ASSERT_FALSE(midi::find_usb_midi_port(zero_length.data(), zero_length.size(), port));
  Bytes keyboard = interface_desc(0, 0, 0x03, 0x01);
  append(keyboard, endpoint_desc(0x81));
  ASSERT_FALSE(midi::find_usb_midi_port(keyboard.data(), keyboard.size(), port));
}

// ---------------------------------------------------------------------------
// Links that push back or drop out. The synth keeps what it was told.
// ---------------------------------------------------------------------------

struct Synth {
  std::set<std::pair<int, int>> sounding;
  std::map<int, int> bend;
  std::map<std::pair<int, int>, int> controller;
  std::map<int, int> bend_range, selected_msb, selected_lsb;
  int attacks = 0, received = 0;

  void receive(const uint8_t* m) {
    ++received;
    const int channel = m[0] & 0x0F;
    switch (m[0] & 0xF0) {
      case 0x90: sounding.insert({channel, m[1]}); ++attacks; break;
      case 0x80: sounding.erase({channel, m[1]}); break;
      case 0xE0: bend[channel] = ((m[2] << 7) | m[1]) - 8192; break;
      case 0xB0:
        if (m[1] == 120 || m[1] == 123) {
          for (auto it = sounding.begin(); it != sounding.end();)
            it = it->first == channel ? sounding.erase(it) : std::next(it);
          break;
        }
        if (m[1] == 101) selected_msb[channel] = m[2];
        if (m[1] == 100) selected_lsb[channel] = m[2];
        if (m[1] == 6 && selected_msb[channel] == 0 && selected_lsb[channel] == 0) bend_range[channel] = m[2];
        controller[{channel, m[1]}] = m[2];
        break;
      default: break;
    }
  }
};

struct Link : midi::RecoveringSink {
  Synth synth;
  bool up = true;
  int room = 1000;  // messages it takes before pushing back

  bool link_ready() const override { return up; }
  bool write_message(const uint8_t* message, size_t) override {
    if (!up || room == 0) return false;
    --room;
    synth.receive(message);
    return true;
  }
  void loop() { service_recovery(); }
  void lose_data() { note_link_lost(); }
  void close() { silence_peer(); }
};

static void test_a_full_link_does_not_leave_a_note_ringing() {
  Link link;
  link.send_note_on(0, 60, 100);
  link.room = 0;
  link.send_note_off(0, 60, 0);
  ASSERT_EQ(link.last_delivery_result(), SendResult::Backpressure);
  ASSERT_EQ(link.transport_state(), TransportState::Recovering);
  link.room = 1000;
  link.loop();
  ASSERT_TRUE(link.synth.sounding.empty());
  ASSERT_EQ(link.transport_state(), TransportState::Connected);
}

static void test_a_dropped_bend_does_not_cut_the_chord() {
  Link link;
  for (uint8_t note : {60, 64, 67}) link.send_note_on(0, note, 100);
  link.room = 0;
  link.send_pitch_bend(0, 1000);
  link.send_pitch_bend(0, 2000);
  link.send_control_change(0, 74, 30);
  link.send_control_change(0, 74, 90);
  link.room = 1000;
  const int before = link.synth.received;
  link.loop();
  ASSERT_EQ(link.synth.sounding.size(), size_t{3});
  ASSERT_EQ(link.synth.bend[0], 2000);
  ASSERT_EQ((link.synth.controller[{0, 74}]), 90);
  ASSERT_EQ(link.synth.received - before, 2);  // only where each one ended up
}

static void test_a_late_release_does_not_cut_the_next_attack() {
  Link link;
  link.send_note_on(0, 60, 100);
  link.room = 0;
  link.send_note_off(0, 60, 0);
  link.room = 1000;
  link.send_note_on(0, 60, 100);  // before loop() had a chance
  link.loop();
  ASSERT_EQ(link.synth.sounding.count({0, 60}), size_t{1});
}

static void test_a_note_that_was_never_heard_is_not_played_late() {
  Link link;
  link.room = 0;
  link.send_note_on(0, 60, 100);
  link.room = 1000;
  link.loop();
  ASSERT_EQ(link.synth.attacks, 0);
}

static void test_too_much_owed_silences_everything() {
  Link link;
  for (int note = 40; note < 80; ++note) link.send_note_on(5, static_cast<uint8_t>(note), 100);
  link.room = 0;
  for (int note = 40; note < 80; ++note) link.send_note_off(5, static_cast<uint8_t>(note), 0);
  for (int pass = 0; pass < 10; ++pass) { link.room = 16; link.loop(); }
  ASSERT_TRUE(link.synth.sounding.empty());
  ASSERT_EQ(link.transport_state(), TransportState::Connected);
}

static void test_the_bend_range_survives_a_full_link() {
  Link link;
  link.room = 1;
  link.send_control_change(0, 101, 0);
  link.send_control_change(0, 100, 0);
  link.send_control_change(0, 6, 12);
  link.send_control_change(0, 38, 0);
  link.send_control_change(0, 101, 127);
  link.send_control_change(0, 100, 127);
  link.room = 1000;
  link.loop();
  ASSERT_EQ(link.synth.bend_range[0], 12);
  ASSERT_EQ(link.synth.selected_msb[0], 127);
}

static void test_reconnecting_silences_what_the_last_link_left() {
  Link link;
  link.send_note_on(9, 60, 100);
  link.send_pitch_bend(9, 3000);
  link.up = false;
  link.send_note_off(9, 60, 0);
  ASSERT_EQ(link.last_delivery_result(), SendResult::Disconnected);
  ASSERT_EQ(link.transport_state(), TransportState::Disconnected);
  link.up = true;
  // A FIFO of 16 messages, emptied between passes.
  for (int pass = 0; pass < 4; ++pass) { link.room = 16; link.loop(); }
  ASSERT_TRUE(link.synth.sounding.empty());
  ASSERT_EQ(link.synth.bend[9], 0);
  ASSERT_EQ(link.transport_state(), TransportState::Connected);
}

static void test_a_blink_nobody_saw_is_still_recovered_from() {
  Link link;
  link.send_note_on(0, 60, 100);
  link.lose_data();  // reported by a driver callback; the link is up again already
  ASSERT_EQ(link.transport_state(), TransportState::Recovering);
  link.loop();
  ASSERT_TRUE(link.synth.sounding.empty());
}

static void test_the_first_connection_starts_with_the_music() {
  Link link;
  link.up = false;
  link.loop();
  link.up = true;
  link.send_note_on(0, 60, 100);
  ASSERT_EQ(link.synth.received, 1);
  ASSERT_EQ(link.synth.sounding.size(), size_t{1});
}

static void test_closing_on_purpose_silences_the_receiver() {
  Link link;
  link.send_note_on(15, 60, 100);
  link.close();
  ASSERT_TRUE(link.synth.sounding.empty());
}

// ---------------------------------------------------------------------------
// An instrument on the USB host port, passed on to the other outputs
// ---------------------------------------------------------------------------

struct ThruRig {
  midi::Router router;
  Link source, output;
  midi::MidiThru thru{router, &source};
  ThruRig() { router.register_sink(&source); router.register_sink(&output); }
};

static void test_unplugging_a_keyboard_releases_its_keys() {
  ThruRig rig;
  rig.output.send_note_on(0, 72, 100);  // the player's own
  rig.thru.message(0x90, 60, 100);
  rig.thru.message(0x95, 127, 100);
  rig.thru.message(0xB0, 64, 127);
  rig.thru.message(0xE5, 0, 96);
  ASSERT_EQ(rig.output.synth.sounding.size(), size_t{3});
  rig.thru.source_gone();
  ASSERT_EQ(rig.output.synth.sounding.size(), size_t{1});
  ASSERT_EQ(rig.output.synth.sounding.count({0, 72}), size_t{1});
  ASSERT_EQ((rig.output.synth.controller[{0, 64}]), 0);
  ASSERT_EQ(rig.output.synth.bend[5], 0);
  ASSERT_EQ(rig.source.synth.received, 0);  // nothing is echoed back
}

static void test_released_keys_are_not_released_again() {
  ThruRig rig;
  rig.thru.message(0x90, 60, 100);
  rig.thru.message(0x90, 60, 0);  // a release, the way many keyboards send it
  ASSERT_TRUE(rig.output.synth.sounding.empty());
  const int before = rig.output.synth.received;
  rig.thru.source_gone();
  ASSERT_EQ(rig.output.synth.received, before);
}

static void test_garbage_is_not_passed_on() {
  ThruRig rig;
  rig.thru.message(0x90, 0xF8, 100);
  rig.thru.message(0xF0, 0x7D, 0x01);
  ASSERT_EQ(rig.output.synth.received, 0);
}

int main() {
  TEST_SUITE("MIDI transports");
  RUN_TEST(test_usb_clock_is_read_wherever_the_host_puts_it);
  RUN_TEST(test_ble_timestamps_are_never_taken_for_clock);
  RUN_TEST(test_ble_clock_inside_sysex_and_across_packets);
  RUN_TEST(test_ble_burst_does_not_overrun_the_buffer);
  RUN_TEST(test_usb_port_is_found_behind_the_audio_control_interface);
  RUN_TEST(test_usb_port_keeps_to_one_interface_and_setting);
  RUN_TEST(test_usb_descriptor_cut_short_is_not_read_past_its_end);
  RUN_TEST(test_a_full_link_does_not_leave_a_note_ringing);
  RUN_TEST(test_a_dropped_bend_does_not_cut_the_chord);
  RUN_TEST(test_a_late_release_does_not_cut_the_next_attack);
  RUN_TEST(test_a_note_that_was_never_heard_is_not_played_late);
  RUN_TEST(test_too_much_owed_silences_everything);
  RUN_TEST(test_the_bend_range_survives_a_full_link);
  RUN_TEST(test_reconnecting_silences_what_the_last_link_left);
  RUN_TEST(test_a_blink_nobody_saw_is_still_recovered_from);
  RUN_TEST(test_the_first_connection_starts_with_the_music);
  RUN_TEST(test_closing_on_purpose_silences_the_receiver);
  RUN_TEST(test_unplugging_a_keyboard_releases_its_keys);
  RUN_TEST(test_released_keys_are_not_released_again);
  RUN_TEST(test_garbage_is_not_passed_on);
  test_print_result();
  return g_fail ? 1 : 0;
}
