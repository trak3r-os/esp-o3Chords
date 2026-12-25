#pragma once

#include "app/types.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace app {

struct ModifierKeys {
  bool star_held = false;     // * key (idx 12) currently held
  bool hash_held = false;     // # key (idx 14) currently held
  bool star_used = false;     // * was consumed by a combo (suppress tap)
  bool hash_used = false;     // # was consumed by a combo (suppress tap)
  bool zero_held = false;     // 0 key (idx 13) currently held
  bool zero_used = false;     // 0 was consumed by a combo (suppress tap)
};

struct UiNavState {
  bool dirty = true;
  bool settings_dirty = false;
  uint32_t last_settings_change = 0;
  uint32_t settings_revision = 0;
  uint32_t last_ui = 0;
  int active_degree = -1;
  bool holding = false;
  ProgressionMode prog_mode = ProgressionMode::kMajor;
  KeyNavMode key_nav_mode = KeyNavMode::kSemitone;
  uint32_t toast_until = 0;          // 0 = nothing showing; see show_toast()
  char toast_text[24] = {};          // what changed, or its new value
  char toast_title[24] = {};         // the small line above it
  bool chord_context = true;
  uint32_t chord_flash_until = 0;
  uint32_t repeat_next_ms = 0;      // next auto-retrigger time (REPE mode)
  // Accelerating param repeat (0+8, 0+9, joystick L/R in menu mode)
  int8_t param_repeat_dir = 0;      // 0=off, 1=up, -1=down
  uint32_t param_repeat_start = 0;  // when repeat began (for acceleration)
  uint32_t param_repeat_next = 0;   // next fire time
  ModifierKeys mod;
  // Double-click detection for * key
  uint32_t star_last_tap_ms = 0;       // timestamp of last * tap
  bool star_pending_single = false;     // deferred single-click waiting for timeout
  // Long-press detection for * key
  uint32_t star_press_ms = 0;          // timestamp when * was pressed down
};

constexpr uint32_t kToastMs = 900;
constexpr size_t kToastChars = 18;  // what fits across the card

// A short confirmation over whatever screen is open, for changes that would
// otherwise leave no trace. The newest one replaces the last; none takes input.
inline void show_toast(UiNavState& nav, uint32_t now, const char* title, const char* value) {
  std::snprintf(nav.toast_title, sizeof(nav.toast_title), "%.23s", title);
  std::snprintf(nav.toast_text, sizeof(nav.toast_text), "%.18s", value);
  nav.toast_until = now + kToastMs;
  if (nav.toast_until == 0) nav.toast_until = 1;
  nav.dirty = true;
}

}  // namespace app
