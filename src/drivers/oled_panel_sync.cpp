#include "drivers/oled_panel_sync.h"

#include <algorithm>
#include <cstring>

namespace drivers {

void PanelSync::begin(uint8_t width, uint8_t pages) {
  width_ = std::min(width, kMaxWidth);
  pages_ = std::min(pages, kMaxPages);
  scrub_page_ = 0;
  busy_ = false;
  invalidate();
}

void PanelSync::rewind() {
  page_ = column_ = 0;
  resubmitted_ = false;
  pointer_known_ = false;
}

void PanelSync::invalidate() {
  known_ = 0;
  rewind();
}

void PanelSync::submit(bool scrub) {
  if (busy_) {
    resubmitted_ = true;
    return;
  }
  busy_ = true;
  rewind();
  if (scrub) {
    known_ &= static_cast<uint8_t>(~(1u << scrub_page_));
    scrub_page_ = static_cast<uint8_t>((scrub_page_ + 1) % pages_);
  }
}

bool PanelSync::next(const uint8_t* frame, uint8_t max_count, Span& out) {
  if (!busy_ || max_count == 0) return false;
  for (;;) {
    for (; page_ < pages_; ++page_, column_ = 0) {
      const uint8_t* want = frame + page_ * width_;
      const uint8_t* have = panel_ + page_ * width_;
      uint8_t first = column_, end = width_;
      if (known_ & (1u << page_)) {
        while (first < width_ && want[first] == have[first]) ++first;
        if (first == width_) continue;
        end = static_cast<uint8_t>(first + 1);
        for (uint8_t c = end; c < width_ && c - end <= kMergeGap; ++c)
          if (want[c] != have[c]) end = static_cast<uint8_t>(c + 1);
      }
      out.page = page_;
      out.first = first;
      out.count = std::min<uint8_t>(static_cast<uint8_t>(end - first), max_count);
      out.address = !(pointer_known_ && pointer_page_ == page_ && pointer_column_ == first);
      return true;
    }
    if (!resubmitted_) break;
    rewind();
  }
  busy_ = false;
  return false;
}

void PanelSync::sent(const uint8_t* frame, const Span& span) {
  const size_t at = static_cast<size_t>(span.page) * width_ + span.first;
  std::memcpy(panel_ + at, frame + at, span.count);
  page_ = span.page;
  column_ = static_cast<uint8_t>(span.first + span.count);
  // An unknown page is always sent from its first column to its last.
  if (column_ >= width_) known_ |= static_cast<uint8_t>(1u << span.page);
  pointer_known_ = column_ < width_;
  pointer_page_ = page_;
  pointer_column_ = column_;
}

}  // namespace drivers
