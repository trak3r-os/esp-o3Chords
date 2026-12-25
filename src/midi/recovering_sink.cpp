#include "midi/recovering_sink.h"

#include <cstring>

namespace midi {

using app::contract::SendResult;
using app::contract::TransportState;

void SendRecovery::failed(const uint8_t* message, size_t size) {
  const uint8_t type = message[0] & 0xF0;
  if (type == 0x90 && message[2] != 0) return;
  // Silencing every channel covers any single release.
  if ((type == 0x80 || type == 0x90) && panic_step_ < kPanicSteps) return;
  const bool by_number = type == 0x80 || type == 0x90 || type == 0xB0;
  // Data entry and parameter numbers (6, 38, 96-101) only mean something in
  // the order they were sent.
  const uint8_t number = message[1];
  const bool sequence = type == 0xB0 && (number == 6 || number == 38 || (number >= 96 && number <= 101));
  for (uint8_t i = 0; i < count_ && !sequence; ++i) {
    if (owed_[i].bytes[0] == message[0] && (!by_number || owed_[i].bytes[1] == message[1])) {
      std::memcpy(owed_[i].bytes, message, size);
      return;
    }
  }
  if (count_ == kMaxOwed) {
    link_lost();
    return;
  }
  owed_[count_].size = static_cast<uint8_t>(size);
  std::memcpy(owed_[count_++].bytes, message, size);
}

SendRecovery::Message SendRecovery::next() const {
  if (panic_step_ >= kPanicSteps) return owed_[0];
  const uint8_t channel = panic_step_ / 3;
  switch (panic_step_ % 3) {
    case 0:  return {{static_cast<uint8_t>(0xB0 | channel), 123, 0}, 3};  // all notes off
    case 1:  return {{static_cast<uint8_t>(0xB0 | channel), 120, 0}, 3};  // all sound off
    default: return {{static_cast<uint8_t>(0xE0 | channel), 0, 64}, 3};   // bend centred
  }
}

void SendRecovery::next_sent() {
  if (panic_step_ < kPanicSteps) {
    ++panic_step_;
  } else if (count_) {
    --count_;
    std::memmove(owed_, owed_ + 1, count_ * sizeof(owed_[0]));
  }
}

// Brings the peer up to date as far as the link allows. False while anything
// is still owed. Caller holds mutex_.
bool RecoveringSink::settle(int max_messages) {
  const bool ready = link_ready();
  if (link_lost_.exchange(false) || (linked_ && !ready)) recovery_.link_lost();
  linked_ = ready;
  while (ready && recovery_.pending() && max_messages-- > 0) {
    const auto message = recovery_.next();
    if (!write_message(message.bytes, message.size)) break;
    recovery_.next_sent();
  }
  recovering_ = recovery_.pending();
  return !recovering_;
}

void RecoveringSink::service_recovery() {
  std::lock_guard<std::mutex> lock(mutex_);
  settle(48);
}

void RecoveringSink::silence_peer() {
  std::lock_guard<std::mutex> lock(mutex_);
  recovery_.link_lost();
  settle(48);
}

void RecoveringSink::send(uint8_t status, uint8_t data1, uint8_t data2, size_t size) {
  const uint8_t message[3] = {status, data1, data2};
  std::lock_guard<std::mutex> lock(mutex_);
  // What is owed goes first: a release sent after the same note's next attack
  // would cut it. Only a few at a time, as this may be the timer task.
  const bool settled = settle(4);
  if (!linked_) {
    last_result_ = SendResult::Disconnected;
    return;
  }
  if (settled && write_message(message, size)) {
    last_result_ = SendResult::Accepted;
    return;
  }
  recovery_.failed(message, size);
  recovering_ = recovery_.pending();
  last_result_ = SendResult::Backpressure;
}

TransportState RecoveringSink::transport_state() const {
  if (!link_ready()) return TransportState::Disconnected;
  return recovering_ || link_lost_ ? TransportState::Recovering : TransportState::Connected;
}

void RecoveringSink::send_note_on(uint8_t channel, uint8_t note, uint8_t velocity) {
  send(static_cast<uint8_t>(0x90 | (channel & 0x0F)), note & 0x7F, velocity & 0x7F, 3);
}

void RecoveringSink::send_note_off(uint8_t channel, uint8_t note, uint8_t velocity) {
  send(static_cast<uint8_t>(0x80 | (channel & 0x0F)), note & 0x7F, velocity & 0x7F, 3);
}

void RecoveringSink::send_pitch_bend(uint8_t channel, int16_t value) {
  // Signed to 14-bit unsigned, centre 8192.
  const uint16_t bend = static_cast<uint16_t>(value + 8192) & 0x3FFF;
  send(static_cast<uint8_t>(0xE0 | (channel & 0x0F)), bend & 0x7F, static_cast<uint8_t>(bend >> 7), 3);
}

void RecoveringSink::send_control_change(uint8_t channel, uint8_t controller, uint8_t value) {
  send(static_cast<uint8_t>(0xB0 | (channel & 0x0F)), controller & 0x7F, value & 0x7F, 3);
}

void RecoveringSink::send_channel_pressure(uint8_t channel, uint8_t value) {
  send(static_cast<uint8_t>(0xD0 | (channel & 0x0F)), value & 0x7F, 0, 2);
}

}  // namespace midi
