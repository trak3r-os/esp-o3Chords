#pragma once

#include "app/input_context.h"
#include "app/production_ui.h"
#include "drivers/oled_ssd13xx.h"

namespace ui {

struct ProductionRenderCtx {
  const app::InputContext& input;
  const app::prod::UiState& ui;
};

bool render_boot_screen(drivers::OledSsd13xx& oled);

// A notice with nothing else on the panel, for the moments the firmware stops
// answering: restarting, firmware update mode.
bool render_notice_screen(drivers::OledSsd13xx& oled, const char* title,
                          const char* detail);

bool render_production_screen(drivers::OledSsd13xx& oled,
                              const ProductionRenderCtx& ctx);

// The screens below draw from plain data into the frame buffer, without
// clearing or flushing it, so tests and tools can show any state directly.
//
// `armed` is the chord quality the joystick has waiting for the next chord
// key, `latched` the preset that plays on by itself; "" when there is none.
void draw_play_screen(drivers::OledSsd13xx& oled, const app::contract::UiModel& model,
                      const char* armed, const char* latched);
// The 0-layer: twelve presets where their keys are, tap tempo under them.
// `tapping` while the tap key is down.
void draw_preset_layer(drivers::OledSsd13xx& oled, const app::contract::UiModel& model, bool tapping = false);
// Pops up over whatever is already drawn.
void draw_toast(drivers::OledSsd13xx& oled, const app::contract::UiToast& toast);

}  // namespace ui
