#pragma once

#include "midi/router.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace midi {

// What a link that pushed back still owes the receiver.
//
// A lost note-on is just a note not heard, but a lost note-off sounds for ever
// and a lost bend or controller leaves the wrong value behind, so those are
// kept (the latest value of each) and sent as soon as the link takes data
// again. When there are too many, or the link was gone altogether and the
// receiver may still be ringing, everything is silenced instead.
class SendRecovery {
 public:
  struct Message { uint8_t bytes[3]; uint8_t size; };

  void link_lost() { count_ = 0; panic_step_ = 0; }
  void failed(const uint8_t* message, size_t size);
  bool pending() const { return panic_step_ < kPanicSteps || count_ != 0; }
  Message next() const;  // only when pending()
  void next_sent();

 private:
  static constexpr uint8_t kPanicSteps = 48;  // 3 messages on each of 16 channels
  static constexpr uint8_t kMaxOwed = 24;
  Message owed_[kMaxOwed] = {};
  uint8_t count_ = 0;
  uint8_t panic_step_ = kPanicSteps;
};

// A transport that may refuse data or lose its peer. Senders are the main
// loop, the esp_timer task and the USB host task; the lock keeps messages
// whole and in order between them.
class RecoveringSink : public TransportSink {
 public:
  void send_note_on(uint8_t channel, uint8_t note, uint8_t velocity) final;
  void send_note_off(uint8_t channel, uint8_t note, uint8_t velocity) final;
  void send_pitch_bend(uint8_t channel, int16_t value) final;
  void send_control_change(uint8_t channel, uint8_t controller, uint8_t value) final;
  void send_channel_pressure(uint8_t channel, uint8_t value) final;

  app::contract::TransportState transport_state() const override;
  app::contract::SendResult last_delivery_result() const override { return last_result_; }

 protected:
  // Whether a message can reach the peer at all, now.
  virtual bool link_ready() const = 0;
  // Moves one message, status byte first. False when the link does not take it
  // now. Called with the send lock held.
  virtual bool write_message(const uint8_t* message, size_t size) = 0;

  // The peer went away or data was lost: silence it when it can hear again.
  // Safe from any task, including a driver's callback.
  void note_link_lost() { link_lost_ = true; }
  // Sends what is owed; call from the transport's loop().
  void service_recovery();
  // Tells the peer to stop everything, before the link is closed on purpose.
  void silence_peer();

 private:
  void send(uint8_t status, uint8_t data1, uint8_t data2, size_t size);
  bool settle(int max_messages);

  std::mutex mutex_;
  SendRecovery recovery_;
  bool linked_ = false;
  std::atomic<bool> link_lost_{false};
  std::atomic<bool> recovering_{false};
  std::atomic<app::contract::SendResult> last_result_{app::contract::SendResult::Disconnected};
};

}  // namespace midi
