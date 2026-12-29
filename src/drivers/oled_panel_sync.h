#pragma once

#include <cstddef>
#include <cstdint>

namespace drivers {

// Works out which bytes of a paged framebuffer still have to travel to the
// panel, and in what order. Pure bookkeeping: the driver moves the bytes and
// reports back what arrived, so the picture on the panel is always known and
// a frame can be sent in as many small slices as the main loop likes.
class PanelSync {
 public:
  static constexpr uint8_t kMaxWidth = 128;
  static constexpr uint8_t kMaxPages = 8;
  // Moving the panel's write pointer costs about as much bus time as this many
  // data bytes, so changed runs closer than this are cheaper sent as one.
  static constexpr uint8_t kMergeGap = 7;

  struct Span {
    uint8_t page = 0;
    uint8_t first = 0;
    uint8_t count = 0;
    bool address = true;  // the write pointer is not already there
  };

  void begin(uint8_t width, uint8_t pages);

  // Nothing is known about the panel any more (power-up, bus error): the
  // current picture starts again and is sent whole.
  void invalidate();

  // A finished picture is waiting in the framebuffer. If the previous one is
  // still on its way, it is completed first and the new one follows. With
  // `scrub`, one page is resent even if it looks unchanged, a different one
  // each time, which repairs whatever noise on the bus wrote into the panel.
  void submit(bool scrub = false);

  bool busy() const { return busy_; }

  // The next run to send, at most `max_count` bytes. False when the panel
  // shows the framebuffer; the transfer is then over.
  bool next(const uint8_t* frame, uint8_t max_count, Span& out);
  // `span`, as returned by next(), reached the panel.
  void sent(const uint8_t* frame, const Span& span);

 private:
  void rewind();

  uint8_t width_ = kMaxWidth;
  uint8_t pages_ = kMaxPages;
  uint8_t panel_[kMaxWidth * kMaxPages] = {};  // what the panel shows, where known
  uint8_t known_ = 0;                          // one bit per page
  bool busy_ = false;
  bool resubmitted_ = false;
  uint8_t page_ = 0, column_ = 0;              // how far the current picture got
  bool pointer_known_ = false;
  uint8_t pointer_page_ = 0, pointer_column_ = 0;
  uint8_t scrub_page_ = 0;
};

}  // namespace drivers
