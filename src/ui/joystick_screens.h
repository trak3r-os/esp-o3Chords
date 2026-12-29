#pragma once

#include "app/contracts/contracts.h"
#include "app/input_joystick.h"
#include "ui/widgets.h"

#include <cstdint>

namespace ui {

// What the joystick screens show beyond the model and the preview: the state
// of the stick itself.
struct StickView {
  int x = 0, y = 0;          // position as the presets read it, +-512, up positive
  int8_t direction = -1;     // under the stick, or the keypad acting as one
  bool keys = false;         // keys 1-9 stand in for the stick
  bool recenter = false;     // the preset waits for the stick to be let go
  uint8_t walk_index = 0;    // Lead: position in the scale strip
  uint8_t latched_mask = 0;  // Drone: directions that keep sounding
  const char* armed = "";    // Colors, Discover: quality waiting for a chord key;
                             // Voicings: the voicing in force
  int bend_tenths = 0;       // Bend: the pitch it holds, vibrato aside, in tenths of a semitone
};

// One performance screen per joystick preset. Drawn from plain data so tests
// and screen_dump can show any state without playing it.
void draw_joystick_screen(OledSsd13xx& oled, const app::contract::UiModel& model,
                          const app::JoystickPreview& preview, const StickView& stick);

}  // namespace ui
