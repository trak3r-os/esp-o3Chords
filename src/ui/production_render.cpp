#include "ui/production_render.h"
#include "app/config_codec.h"
#include "app/input_joystick.h"
#include "app/modulation_recipe.h"
#include "app/parameters.h"
#include "app/version.h"
#include "engine/music_theory.h"
#include "ui/display_names.h"
#include "ui/joystick_screens.h"
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ui {
namespace {
using app::contract::ConfirmationAction;
using app::contract::NavigationMode;
using app::contract::ParameterFilter;
using app::contract::ParamId;
using app::contract::UiModel;

const char* menu_title(ParameterFilter filter) {
  switch (filter) {
    case ParameterFilter::Chord: return "Chords";
    case ParameterFilter::Joystick: return "Joystick";
    case ParameterFilter::System: return "System";
  }
  return "";
}

// The part of the menu a row belongs to, named in the header while the row is
// selected.
const char* section_title(const UiModel& m, ParamId id, ConfirmationAction action) {
  switch (action) {
    case ConfirmationAction::Panic: return "MIDI";
    case ConfirmationAction::Calibrate: return "Controls";
    case ConfirmationAction::None: break;
    default: return "Device";
  }
  if (m.navigation.filter == ParameterFilter::Joystick)
    return app::kPresets[static_cast<size_t>(m.config.active_preset)].name;
  switch (id) {
    case ParamId::Key: case ParamId::Scale: return "Tonality";
    case ParamId::Articulation: case ParamId::PlayTrigger: case ParamId::Duration: case ParamId::Velocity: return "Playing";
    case ParamId::ArpRate: case ParamId::ArpPattern: case ParamId::ArpOctaves: case ParamId::ArpGate: return "Arpeggio";
    case ParamId::StrumFeel: case ParamId::StrumRhythm: return "Strum";
    case ParamId::Voicing: case ParamId::VoiceLeading: return "Voicing";
    case ParamId::Roll: case ParamId::RollDir: return "Roll";
    case ParamId::Swing: case ParamId::Humanize: case ParamId::Accent: case ParamId::VelocityRandom: return "Feel";
    case ParamId::Bpm: case ParamId::ClockSource: return "Timing";
    case ParamId::ChordChannel: case ParamId::LeadChannel: return "MIDI";
    case ParamId::UsbRole: case ParamId::BleEnabled: return "Connection";
    default: return "Controls";
  }
}

// -- PLAY -----------------------------------------------------------------------

// Whether nothing receives the notes.
bool unheard(const UiModel& m) { return !m.usb.connected && !m.ble.connected; }

// An icon per linked transport; with none, a crossed plug. Who is waiting and
// who retries is in the System menu.
void transport_icons(OledSsd13xx& oled, const UiModel& m) {
  static constexpr uint8_t kUsb[5] = {0x0C, 0x1F, 0x7C, 0x1F, 0x0C};
  static constexpr uint8_t kBle[5] = {0x14, 0x08, 0x7F, 0x2A, 0x14};
  if (m.usb.connected) icon(oled, 115, 0, kUsb, 5);
  if (m.ble.connected) icon(oled, 123, 0, kBle, 5);
  if (!unheard(m)) return;
  icon(oled, 115, 0, kUsb, 5);
  oled.text(122, 1, "x", Font::kTiny);
}

// 0 stands for the clock that is awaited and has not sent a beat.
void tempo_text(const UiModel& m, char* out, size_t size) {
  if (m.tempo) std::snprintf(out, size, "%u", m.tempo);
  else std::snprintf(out, size, "--");
}

// Four dots, the current beat a square that is tallest while it lands.
void beat_dots(OledSsd13xx& oled, int x, int y, const UiModel& m) {
  for (int i = 0; i < 4; ++i) {
    if (i != m.beat % 4) oled.rect(x + i * 5 + 1, y + 2, 2, 2);
    else if (m.beat_tick < 12) oled.rect(x + i * 5, y, 4, 5);
    else oled.rect(x + i * 5, y + 1, 4, 3);
  }
}

void draw_play_header(OledSsd13xx& oled, const UiModel& m, const char* armed, const char* latched) {
  constexpr int kEnd = 74;
  chord(oled, 1, 0, m.config.key_name, Font::kBody);
  const int scale_x = 1 + chord_width(m.config.key_name, Font::kBody) + 4;
  int right = kEnd;
  const auto tag = [&](const char* text) {
    right -= chip_width(text, Font::kTiny);
    chip(oled, right, 0, text, ChipStyle::kFilled, Font::kTiny);
    right -= 3;
  };
  // What a latch keeps playing with the stick at rest, and which preset does.
  if (latched[0]) tag(latched);
  if (armed[0]) {
    // A colour the joystick has waiting recolours every chord key until it is
    // cleared, so it is named here, before the scale if both do not fit.
    char colour[16] = "+";
    quality_text(armed, Font::kTiny, colour + 1, sizeof(colour) - 1);
    tag(colour);
  }
  const char* scale = m.config.scale_name;
  const char* second = std::strchr(scale, ' ');
  char initialed[24];
  if (second && text_width(scale, Font::kTiny) > right - scale_x) {  // "N.Minor" rather than "Natural Mi"
    std::snprintf(initialed, sizeof(initialed), "%c.%s", scale[0], second + 1);
    scale = initialed;
  }
  if (right - scale_x > 10) text_fit(oled, scale_x, 1, right - scale_x, scale, Font::kTiny);
  char tempo[8];
  tempo_text(m, tempo, sizeof(tempo));
  text_right(oled, 111, 1, tempo, Font::kTiny);
  beat_dots(oled, 78, 1, m);
  transport_icons(oled, m);
}

// A 7x7 arrow; directions count anticlockwise from 0 = right.
void arrow(OledSsd13xx& oled, int cx, int cy, int direction) {
  static constexpr int8_t kX[8] = {1, 1, 0, -1, -1, -1, 0, 1}, kY[8] = {0, -1, -1, -1, 0, 1, 1, 1};
  const int dx = kX[direction], dy = kY[direction], tip_x = cx + dx * 3, tip_y = cy + dy * 3;
  oled.line(cx - dx * 3, cy - dy * 3, tip_x, tip_y);
  if (dx && dy) {
    oled.line(tip_x, tip_y, tip_x - dx * 4, tip_y);
    oled.line(tip_x, tip_y, tip_x, tip_y - dy * 4);
  } else {
    oled.line(tip_x, tip_y, tip_x - (dx ? dx : 1) * 3, tip_y - (dy ? dy : 1) * 3);
    oled.line(tip_x, tip_y, tip_x - (dx ? dx : -1) * 3, tip_y - (dy ? dy : -1) * 3);
  }
}

// The keypad as it lies under the hand, each key with what it does. The nine
// that make music are large; the ones around them stay small.
void draw_keypad_map(OledSsd13xx& oled, const UiModel& m) {
  constexpr int kPitch = 34, kRow = 10, kTop = 11, kSide = 101, kBottom = 43;
  const auto key = [&](int x, int y, char name) {
    const char text[2] = {name, '\0'};
    oled.text(x + 1, y, text, Font::kTiny);
  };
  const auto& preset = app::kPresets[static_cast<size_t>(m.config.active_preset)];
  const bool as_stick = m.config.joystick.keypad_as_joy;
  // Bend and Macro follow a position, which no key has.
  const bool idle_keys = as_stick && preset.family == app::JoyFamily::kCont;
  if (idle_keys) {
    char needs[24];
    std::snprintf(needs, sizeof(needs), "%s needs the stick", preset.name);
    text_center(oled, kSide / 2, kTop + 6, "1-9 do nothing", Font::kBody);
    text_center(oled, kSide / 2, kTop + 17, needs, Font::kTiny);
  }
  for (int i = 0; i < 9 && !idle_keys; ++i) {
    const int x = (i % 3) * kPitch, y = kTop + (i / 3) * kRow;
    key(x, y, static_cast<char>('1' + i));
    if (as_stick) {
      if (kKeyCompass[i] >= 0) arrow(oled, x + 14, y + 3, kKeyCompass[i]);
      else disc(oled, x + 14, y + 3, 1);
    } else if (i >= 7) {
      oled.text(x + 6, y + 2, i == 7 ? "Inv-" : "Inv+", Font::kTiny);
    } else if (chord_width(m.pad_symbols[i], Font::kBody) <= kPitch - 8) {
      chord(oled, x + 6, y, m.pad_symbols[i], Font::kBody);
    } else {
      chord(oled, x + 6, y + 2, m.pad_symbols[i], Font::kTiny);
    }
  }
  static constexpr const char* kSideKeys[4] = {"Key+", "Key-", "Oct+", "Oct-"};
  for (int i = 0; i < 4; ++i) {
    const int y = i < 3 ? kTop + i * kRow + 2 : kBottom + 3;
    key(kSide + 2, y, static_cast<char>('A' + i));
    oled.text(kSide + 9, y, kSideKeys[i], Font::kTiny);
  }
  dotted_vline(oled, kSide, kTop, kBottom + 10);
  dotted_hline(oled, 0, kSide, kBottom - 3);
  // What a tap does over what holding does.
  key(-1, kBottom, '*');
  oled.text(7, kBottom, "Hold", Font::kTiny);
  oled.text(7, kBottom + 6, "Panic", Font::kTiny);
  key(kPitch, kBottom, '0');
  oled.text(kPitch + 6, kBottom, "Stick", Font::kTiny);
  oled.text(kPitch + 6, kBottom + 6, "Hold Presets", Font::kTiny);
  key(2 * kPitch + 4, kBottom, '#');
  oled.text(2 * kPitch + 12, kBottom, "Menu", Font::kTiny);
}

void draw_play_chord(OledSsd13xx& oled, const UiModel& m) {
  // Degree on the right, the name in what is left. Under the degree, the
  // register when a key has moved it, otherwise the notes.
  char degree[16], info[32] = {};
  degree_text(m.active_chord_degree, degree, sizeof(degree));
  // The model writes both diminished sevenths "o7".
  if (char* sign = std::strchr(degree, drivers::fb::kGlyphDegree); sign && std::strstr(m.active_chord_symbol, "m7b5"))
    *sign = drivers::fb::kGlyphHalfDim;
  const Font degree_font = text_width(degree, Font::kTitle) <= 44 ? Font::kTitle : Font::kBody;
  const int used = chord_fit(oled, 1, 33, kScreenWidth - text_width(degree, degree_font) - 8,
                             m.active_chord_symbol, Font::kHero);
  text_right(oled, 127, 12, degree, degree_font);
  const bool shifted = std::strcmp(m.octave_name, "NORMAL") != 0, inverted = std::strcmp(m.inversion_name, "AUTO") != 0;
  if (shifted)
    std::snprintf(info, sizeof(info), "Oct %c%c", m.octave_name[0] == 'U' ? '+' : '-',
                  m.octave_name[std::strlen(m.octave_name) - 1]);
  if (inverted) {
    const size_t n = std::strlen(info);
    std::snprintf(info + n, sizeof(info) - n, "%s%s%s", shifted ? "  " : "", m.inversion_name,
                  m.inversion_name[0] == 'R' ? "" : " Inv");
  }
  if (!info[0]) std::snprintf(info, sizeof(info), "%s", m.active_chord_notes);
  if (text_width(info, Font::kTiny) + used + 8 < kScreenWidth) text_right(oled, 127, 28, info, Font::kTiny);
}

// -- Menus ----------------------------------------------------------------------

// What an action row does, in place of the model's label and value.
const char* action_label(ConfirmationAction action) {
  switch (action) {
    case ConfirmationAction::Panic: return "Stop all notes";
    case ConfirmationAction::Reset: return "Restore defaults";
    case ConfirmationAction::Reboot: return "Restart";
    case ConfirmationAction::Dfu: return "Update firmware";
    case ConfirmationAction::Info: return "About";
    case ConfirmationAction::Calibrate: return "Calibrate stick";
    case ConfirmationAction::None: break;
  }
  return "";
}

const char* link_word(const app::contract::TransportStatus& t) {
  return t.recovering ? "retrying" : t.connected ? "linked" : "waiting";
}

void draw_menu(OledSsd13xx& oled, const UiModel& m) {
  constexpr int kRows = 6, kListWidth = 122;
  const bool system = m.navigation.filter == ParameterFilter::System;
  int selected = 0;
  for (int i = 0; i < m.row_count; ++i) if (m.rows[i].selected) selected = i;
  const auto& current = m.rows[selected];
  // Settings that are not being saved matter more than a pending restart,
  // which matters more than where in the menu this is.
  const char* status = system && m.storage_blocked ? "Not saved" : system && m.restart_required ? "Restart needed" : nullptr;
  header(oled, menu_title(m.navigation.filter), status ? status : section_title(m, current.parameter, current.action));
  const int start = std::clamp(selected - 2, 0, std::max(0, m.row_count - kRows));
  static constexpr char kOpens[] = {drivers::fb::kGlyphRight, '\0'};
  for (int i = start; i < m.row_count && i < start + kRows; ++i) {
    const auto& row = m.rows[i];
    const int y = kBodyTop + (i - start) * kBarHeight;
    if (row.action != ConfirmationAction::None) {
      value_bar(oled, y, action_label(row.action), kOpens, row.selected, kListWidth);
      continue;
    }
    char value[28];
    // The link belongs to the role the port still has, not to one that waits
    // for a restart.
    if (row.parameter == ParamId::UsbRole && m.usb.enabled && !m.restart_required)
      std::snprintf(value, sizeof(value), "%.12s, %s", row.value, link_word(m.usb));
    else if (row.parameter == ParamId::BleEnabled && m.ble.enabled)
      std::snprintf(value, sizeof(value), "On, %s", link_word(m.ble));
    else std::snprintf(value, sizeof(value), "%s", display_value(m.config, row.parameter, row.value));
    value_bar(oled, y, display_label(row.parameter, row.label), value,
              row.selected, kListWidth);
  }
  scrollbar(oled, kBodyTop, kRows * kBarHeight, start, kRows, m.row_count);
}

// The value `steps` away from the current one, as text; false when the range
// ends before it.
bool neighbour(const app::contract::Config& config, ParamId id, int steps, char* out, size_t size) {
  auto other = config;
  char label[24];
  const auto before = app::parameters::read(other, id).value;
  if (!app::parameters::mutate(other, id, steps)) return false;
  if (app::parameters::read(other, id).value == before) return false;
  app::config::sync_names(other);
  char value[24];
  if (!app::parameters::format(other, id, label, sizeof(label), value, sizeof(value))) return false;
  std::snprintf(out, size, "%s", display_value(other, id, value));
  return true;
}

// Length of the number a value starts with, 0 when it is a name.
size_t number_length(const char* value) {
  size_t n = value[0] == '+' || value[0] == '-' ? 1 : 0;
  const size_t sign = n;
  while (value[n] >= '0' && value[n] <= '9') ++n;
  return n > sign ? n : 0;
}

void draw_edit_number(OledSsd13xx& oled, const UiModel& m, const app::parameters::Descriptor& d,
                      const char* value, size_t digits) {
  char number[12];
  std::snprintf(number, sizeof(number), "%.*s", static_cast<int>(std::min(digits, sizeof(number) - 1)), value);
  const char* unit = value + digits;
  while (*unit == ' ') ++unit;
  const int number_width = text_width(number, Font::kHero), unit_width = text_width(unit);
  const int x = (kScreenWidth - number_width - (unit_width ? unit_width + 5 : 0)) / 2;
  oled.text(x, 16, number, Font::kHero);
  oled.text(x + number_width + 5, 30, unit);

  const int current = app::parameters::read(m.config, d.id).value, steps = d.max - d.min;
  if (steps < 16) {
    // Few enough to show one by one.
    const int pitch = 116 / (steps + 1), left = (kScreenWidth - pitch * (steps + 1) + 2) / 2;
    for (int i = 0; i <= steps; ++i) {
      if (d.min + i == current) oled.rect(left + i * pitch, 45, pitch - 2, 8);
      else oled.rect(left + i * pitch, 51, pitch - 2, 2);
    }
  } else {
    level_bar(oled, 4, 45, 120, 8, current, d.min, d.max);
  }
  // Both ends of the range, in the words the value itself uses.
  const auto limit = [&](int bound, bool right) {
    char text[24];
    if (current == bound) std::snprintf(text, sizeof(text), "%s", number);
    else if (!neighbour(m.config, d.id, bound - current, text, sizeof(text))) return;
    text[number_length(text)] = '\0';
    if (right) text_right(oled, 124, 57, text, Font::kTiny);
    else oled.text(4, 57, text, Font::kTiny);
  };
  limit(d.min, false);
  limit(d.max, true);
}

void draw_edit_choice(OledSsd13xx& oled, const UiModel& m, const app::parameters::Descriptor& d, const char* value) {
  constexpr int kWidth = 122, kBar = 26, kBarTall = 19;
  const int current = app::parameters::read(m.config, d.id).value, count = d.max - d.min + 1;
  char other[24];
  // With two choices each has its place; with more the list turns past them.
  if ((count > 2 || current == d.max) && neighbour(m.config, d.id, -1, other, sizeof(other)))
    text_center(oled, kWidth / 2, 15, other);
  if ((count > 2 || current == d.min) && neighbour(m.config, d.id, 1, other, sizeof(other)))
    text_center(oled, kWidth / 2, 50, other);
  panel(oled, 0, kBar, kWidth, kBarTall);
  if (text_width(value, Font::kTitle) <= kWidth - 8)
    text_center(oled, kWidth / 2, kBar + 3, value, Font::kTitle, Ink::kOff);
  else
    text_center(oled, kWidth / 2, kBar + 6, value, Font::kBody, Ink::kOff);
  scrollbar(oled, kBodyTop, 54, current - d.min, 1, count);
}

void draw_edit(OledSsd13xx& oled, const UiModel& m) {
  const auto* d = app::parameters::find(m.navigation.parameter);
  if (!d) return;
  char label[24] = {}, value[24] = {};
  app::parameters::format(m.config, d->id, label, sizeof(label), value, sizeof(value));
  const char* title = display_label(d->id, d->label);
  const char* where = section_title(m, d->id, ConfirmationAction::None);
  if (!std::strcmp(where, title)) where = menu_title(m.navigation.filter);
  header(oled, title, d->id == ParamId::UsbRole && m.restart_required ? "Restart needed" : where);
  const size_t digits = number_length(value);
  if (digits) draw_edit_number(oled, m, *d, value, digits);
  else draw_edit_choice(oled, m, *d, display_value(m.config, d->id, value));
}

// -- Key wheel --------------------------------------------------------------------

// Keys the held chord leads to: the ones where its foreign notes belong.
struct KeyHints {
  const char* to[3] = {};  // nearest first
  size_t count = 0;
  int pivot = -1;  // chord key whose chord belongs to both, the way into the first
};

KeyHints key_hints(const app::InputContext& input) {
  KeyHints hints;
  const auto& s = input.app_state.settings();
  const auto& steps = input.engine.progression().steps();
  if (input.nav.active_degree < 1 || static_cast<size_t>(input.nav.active_degree) > steps.size()) return hints;
  const int8_t* scale = nullptr;
  size_t scale_length = 0;
  engine::scale_steps_for_name(s.scale, &scale, &scale_length);
  const int key = engine::key_offset_from_str(s.key);
  uint16_t in_scale = 0;
  for (size_t i = 0; scale && i < scale_length; ++i) in_scale |= static_cast<uint16_t>(1u << ((key + scale[i]) % 12));
  const auto step = input.engine.modifier().apply(steps[static_cast<size_t>(input.nav.active_degree - 1)]);
  const auto notes = engine::progression_step_chord_notes(s, input.engine, step);
  uint8_t foreign[12];
  size_t foreign_count = 0;
  for (const uint8_t note : notes) {
    const uint16_t bit = static_cast<uint16_t>(1u << (note % 12));
    if (in_scale & bit) continue;
    in_scale |= bit;  // count each pitch once
    foreign[foreign_count++] = note % 12;
  }
  if (!foreign_count) return hints;
  engine::ModulationSuggestion found[3];
  hints.count = engine::suggest_modulation(s, foreign, foreign_count, found, 3);
  for (size_t i = 0; i < hints.count; ++i) hints.to[i] = found[i].target_key;
  if (!hints.count) return hints;
  // The supertonic and the sixth make the smoothest pivots, the tonic none.
  const uint8_t shared = engine::pivot_chord_mask(s, hints.to[0]);
  for (const uint8_t degree : {7, 1, 5, 3, 4, 6, 2})
    for (size_t i = 0; i < steps.size() && i < 7; ++i)
      if (steps[i].scale_degree == degree && (shared & (1u << (degree - 1)))) hints.pivot = static_cast<int>(i);
  return hints;
}

// The circle of fifths fills the left half, the needle on the key; the right
// half reads it out.
void draw_key_wheel(OledSsd13xx& oled, const UiModel& m, const KeyHints& hints) {
  static constexpr const char* kFifths[12] = {"C", "G", "D", "A", "E", "B", "F#", "C#", "G#", "D#", "A#", "F"};
  static constexpr int8_t kSine[12] = {0, 14, 24, 28, 24, 14, 0, -14, -24, -28, -24, -14};  // x28
  constexpr int kX = 33, kY = 32;
  circle(oled, kX, kY, 17);
  for (int i = 0; i < 12; ++i) {
    const int dx = kSine[i], dy = -kSine[(i + 3) % 12];
    const int w = chord_width(kFifths[i], Font::kBody);
    const int x = kX + dx - w / 2, y = kY + dy - 3;
    const bool current = !std::strcmp(kFifths[i], m.config.key_name);
    bool hinted = false;
    for (size_t h = 0; h < hints.count; ++h) hinted |= !std::strcmp(kFifths[i], hints.to[h]);
    if (current) {
      panel(oled, x - 2, y - 1, w + 4, 9);
      oled.line(kX, kY, kX + dx * 16 / 28, kY + dy * 16 / 28);
    }
    if (current || hinted) disc(oled, kX + dx * 17 / 28, kY + dy * 17 / 28, 2);
    chord(oled, x, y, kFifths[i], Font::kBody, current ? Ink::kOff : Ink::kOn);
  }
  disc(oled, kX, kY, 2);

  constexpr int kLeft = 76;
  oled.text(kLeft, 2, "Key", Font::kTiny);
  chord(oled, kLeft, 11, m.config.key_name, Font::kHero);
  text_fit(oled, kLeft, 36, kScreenWidth - kLeft, m.config.scale_name, Font::kTiny);
  if (hints.count) {
    const char arrow[2] = {drivers::fb::kGlyphTo, '\0'};
    const int x = oled.text(kLeft, 47, arrow) + 3;
    chord(oled, x, 47, hints.to[0], Font::kBody);
    if (hints.pivot >= 0)
      chord(oled, oled.text(kLeft, 59, "via", Font::kTiny) + 3, 57, m.pad_symbols[hints.pivot], Font::kBody);
  } else {
    oled.text(kLeft, 51, "Hold a chord", Font::kTiny);
    oled.text(kLeft, 58, "for ideas", Font::kTiny);
  }
}

// -- Dialogs and pages --------------------------------------------------------------

void button(OledSsd13xx& oled, int x, int y, int w, const char* label, bool selected) {
  if (selected) panel(oled, x, y, w, 13);
  else frame(oled, x, y, w, 13);
  text_center(oled, x + w / 2, y + 3, label, Font::kBody, selected ? Ink::kOff : Ink::kOn);
}

void draw_confirmation(OledSsd13xx& oled, const app::contract::Confirmation& c) {
  const char* question = "Stop all notes?";
  const char* detail = "Silences every channel";
  if (c.action == ConfirmationAction::Reset) { question = "Restore defaults?"; detail = "Replaces all your settings"; }
  else if (c.action == ConfirmationAction::Reboot) { question = "Restart now?"; detail = "Your settings are kept"; }
  else if (c.action == ConfirmationAction::Dfu) { question = "Update firmware?"; detail = "Restarts in USB update mode"; }
  header(oled, "System", "Confirm");
  text_center(oled, kScreenWidth / 2, 17, question);
  text_center(oled, kScreenWidth / 2, 29, detail, Font::kTiny);
  button(oled, 6, 45, 55, "Cancel", !c.selected);
  button(oled, 67, 45, 55, "Confirm", c.selected);
}

// Three atoms in a bow, the ozone in the name and the three notes of a triad,
// over the wordmark.
void draw_logo(OledSsd13xx& oled, int y) {
  oled.line(48, y + 12, 64, y + 4);
  oled.line(64, y + 4, 80, y + 12);
  for (const int x : {48, 64, 80}) {
    const int cy = x == 64 ? y + 4 : y + 12;
    disc(oled, x, cy, 5, Ink::kOff);
    disc(oled, x, cy, 4);
  }
  const int x = oled.text(9, y + 20, "o3", Font::kHero) + 2;
  oled.text(x, y + 27, "Chords", Font::kTitle);
}

void draw_info(OledSsd13xx& oled, uint8_t page) {
  if (page == 0) {
    draw_logo(oled, 1);
    text_center(oled, kScreenWidth / 2, 48, "Firmware " O3CHORDS_VERSION, Font::kTiny);
    text_center(oled, kScreenWidth / 2, 58, "Press for details", Font::kTiny);
    return;
  }
  header(oled, "About", "Press to close");
  static constexpr const char* kRows[][2] = {{"Firmware", O3CHORDS_VERSION}, {"Made by", "no3z"},
      {"System", "ESP-IDF"}, {"USB MIDI", "TinyUSB"}, {"BLE MIDI", "NimBLE"}};
  for (int i = 0; i < 5; ++i) value_bar(oled, 13 + i * 10, kRows[i][0], kRows[i][1], false);
}

void draw_calibration(OledSsd13xx& oled, const app::prod::UiState& u, const app::JoystickState& js) {
  using R = drivers::CalibrationResult;
  header(oled, "Joystick", "Calibration");
  // The stick as it reads now, against the zone that will count as centre.
  constexpr int kX = 24, kY = 36, kRadius = 20;
  circle(oled, kX, kY, kRadius);
  circle(oled, kX, kY, 5);
  const int x = std::clamp<int>(js.raw_x, -2048, 2048) * 16 / 2048, y = std::clamp<int>(js.raw_y, -2048, 2048) * 16 / 2048;
  disc(oled, kX + x, kY + y, 2);

  const char* first = "Let go of";
  const char* second = "the stick";
  const char* action = "Press to measure";
  switch (u.calibration_result) {
    case R::Ready: break;
    case R::Sampling: first = "Hands off,"; second = "measuring"; action = nullptr; break;
    case R::Saved: first = "Centre"; second = "saved"; action = "Press to close"; break;
    case R::Unstable: first = "The stick"; second = "moved"; action = "Press to retry"; break;
    case R::Error: first = "Could not"; second = "save it"; action = "Press to retry"; break;
  }
  oled.text(54, 15, first);
  oled.text(54, 25, second);
  if (action) oled.text(54, 39, action, Font::kTiny);
  else level_bar(oled, 54, 37, 70, 8, u.calibration_progress, 0, 100);
  char readings[24];
  std::snprintf(readings, sizeof(readings), "X %u  Y %u", u.calibration_x, u.calibration_y);
  oled.text(54, 58, readings, Font::kTiny);
}

constexpr int kTapKey = 15;     // D on the keypad
constexpr int kStickRest = 60;  // stick travel that still counts as let go, of 512

bool bends(const app::contract::Config& config) {
  if (config.active_preset != app::PresetId::kBend) return false;
  const auto& cont = config.joy_families.cont;
  const auto pitch = [](app::ContTarget t) { return t == app::ContTarget::kBend || t == app::ContTarget::kVibrato; };
  return pitch(cont.x_target) || pitch(cont.y_target);
}

// The pitch the bend holds. What was last sent swings with the vibrato on top
// of it, and would make the number flicker.
int held_bend_tenths(const app::contract::Config& config, const app::JoystickState& js, const StickView& v) {
  const auto& cont = config.joy_families.cont;
  if (js.bend_neutral_required) return 0;
  if (cont.bend_snap != app::ContBendSnap::kOff) return static_cast<int>(std::lround(js.bend_snap_semitones * 10));
  const int axis = cont.x_target == app::ContTarget::kBend ? v.x : cont.y_target == app::ContTarget::kBend ? v.y : 0;
  const int bend = app::modulation::axis_to_bend(static_cast<int16_t>(axis), app::modulation::deadzone_units(cont.deadzone));
  return static_cast<int>(std::lround(bend * config.bend_range_semitones * 10 / 8192.0f));
}

StickView stick_view(const app::InputContext& input, const UiModel& m) {
  const auto& s = input.app_state.settings();
  const auto& js = input.js;
  StickView v;
  // The transform the continuous controller applies, with Y turned up-positive.
  v.x = js.raw_x;
  v.y = js.raw_y;
  for (uint8_t i = 0; i < s.joystick_rotation; ++i) { const int old = v.x; v.x = -v.y; v.y = old; }
  if (s.joystick_flip_h) v.x = -v.x;
  if (!s.joystick_flip_v) v.y = -v.y;
  v.direction = js.physical_dir >= 0 ? js.physical_dir : js.keypad_dir;
  v.recenter = js.recipe_neutral_required ||
      (js.bend_neutral_required && bends(m.config) && std::max(std::abs(v.x), std::abs(v.y)) > kStickRest);
  v.walk_index = js.walk_index;
  v.latched_mask = js.drone_active_mask;
  v.keys = m.config.joystick.keypad_as_joy;
  v.bend_tenths = held_bend_tenths(m.config, js, v);
  v.armed = m.config.active_preset == app::PresetId::kVoicings
      ? engine::voicing_spread_name(static_cast<engine::VoicingSpread>(std::min<uint8_t>(m.config.voicing_spread, 7)))
      : input.engine.modifier().quality_name();
  return v;
}

void draw_model(OledSsd13xx& oled, const UiModel& m, const app::InputContext& input, const app::prod::UiState& u) {
  if (m.info_open) { draw_info(oled, m.info_page); return; }
  if (m.confirmation.action != ConfirmationAction::None) { draw_confirmation(oled, m.confirmation); return; }
  if (m.preset_layer) { draw_preset_layer(oled, m, (u.layer_keys >> kTapKey) & 1); return; }
  if (m.navigation.mode == NavigationMode::Select) draw_menu(oled, m);
  else if (m.navigation.mode == NavigationMode::Edit && m.navigation.parameter == ParamId::Key)
    draw_key_wheel(oled, m, key_hints(input));
  else if (m.navigation.mode == NavigationMode::Edit) draw_edit(oled, m);
  else if (m.joystick_mode) draw_joystick_screen(oled, m, app::joystick_preview(input), stick_view(input, m));
  else draw_play_screen(oled, m, input.engine.modifier().quality_name(),
                        input.js.latch_active || input.js.drone_active_mask
                            ? app::kPresets[static_cast<size_t>(m.config.active_preset)].name : "");
  draw_toast(oled, m.toast);
}

}  // namespace

void draw_play_screen(OledSsd13xx& oled, const UiModel& m, const char* armed, const char* latched) {
  draw_play_header(oled, m, armed, latched);
  const bool tonality = m.navigation.parameter == ParamId::Key || m.navigation.parameter == ParamId::Scale;
  // Before the first chord, after a while of silence, and while the key or
  // scale is being turned with nothing sounding, the question is what the keys
  // will play.
  if (!m.active_chord_degree[0] || m.resting || (tonality && !m.performance_active)) {
    draw_keypad_map(oled, m);
  } else {
    draw_play_chord(oled, m);
    piano(oled, 36, m.sounding_notes.data(), m.sounding_count);
    // Keys that are held and mark nothing need an explanation.
    if (m.performance_active && !m.sounding_count && unheard(m))
      text_center(oled, kScreenWidth / 2, 35, "Connect USB or Bluetooth", Font::kTiny);
  }
  char label[24] = {}, value[24] = {};
  app::parameters::format(m.config, m.navigation.parameter, label, sizeof(label), value, sizeof(value));
  value_bar(oled, kFooterY - 1, display_label(m.navigation.parameter, label),
            display_value(m.config, m.navigation.parameter, value), true);
}

void draw_preset_layer(OledSsd13xx& oled, const UiModel& m, bool tapping) {
  // The keypad's own shape: four columns, the fourth row below the presets.
  constexpr int kWidth = 32, kHeight = 15;
  static constexpr char kKeys[] = "123A456B789C";
  // Names that fit a cell, in PresetId order.
  static constexpr const char* kNames[12] = {"Lead", "Solo", "Harp", "Bass", "Morph", "Pulse",
                                             "Color", "Disc", "Voice", "Drone", "Bend", "Macro"};
  for (int i = 0; i < 12; ++i) {
    const int x = (i % 4) * kWidth, y = (i / 4) * kHeight;
    const bool active = static_cast<int>(m.config.active_preset) == i;
    if (active) panel(oled, x, y, kWidth, kHeight);
    const Ink ink = active ? Ink::kOff : Ink::kOn;
    const char key[2] = {kKeys[i], '\0'};
    oled.text(x + 2, y + 1, key, Font::kTiny, ink);
    text_center(oled, x + kWidth / 2, y + 7, kNames[i], Font::kBody, ink);
  }
  const bool external = m.clock_external;
  char tempo[8];
  tempo_text(m, tempo, sizeof(tempo));
  // The encoder holds the tempo here, so it wears the filled bar; an external
  // clock takes it out of the encoder's hands.
  const int width = text_width(tempo, Font::kTitle);
  if (!external) panel(oled, 0, 48, width + 21, 16);
  const Ink ink = external ? Ink::kOn : Ink::kOff;
  oled.text(3, 49, tempo, Font::kTitle, ink);
  oled.text(width + 6, 57, external ? "Ext" : "BPM", Font::kTiny, ink);
  beat_dots(oled, 69, 53, m);
  if (external) return;  // the tempo is set elsewhere: nothing to tap
  if (tapping) panel(oled, 96, 49, 32, 14);
  else frame(oled, 96, 49, 32, 14);
  oled.text(99, 51, "D", Font::kTiny, tapping ? Ink::kOff : Ink::kOn);
  text_right(oled, 125, 53, "Tap", Font::kBody, tapping ? Ink::kOff : Ink::kOn);
}

void draw_toast(OledSsd13xx& oled, const app::contract::UiToast& toast) {
  if (!toast.active || (!toast.title[0] && !toast.value[0])) return;
  constexpr int kMaxValue = 108, kHeight = 34, kY = 15;
  const Font font = text_width(toast.value, Font::kTitle) <= kMaxValue ? Font::kTitle : Font::kBody;
  const int w = std::max({64, text_width(toast.value, font) + 16, text_width(toast.title, Font::kTiny) + 12});
  const int x = (kScreenWidth - w) / 2;
  // The whole band goes dark, so nothing shows half covered around the card.
  oled.rect(0, kBodyTop, kScreenWidth, kFooterY - 1 - kBodyTop, Ink::kOff);
  frame(oled, x, kY, w, kHeight);
  oled.rect(x + 1, kY + 1, w - 2, 8);
  text_center(oled, kScreenWidth / 2, kY + 2, toast.title, Font::kTiny, Ink::kOff);
  text_center(oled, kScreenWidth / 2, kY + (font == Font::kTitle ? 14 : 18), toast.value, font);
}

bool render_boot_screen(OledSsd13xx& oled) {
  oled.clear();
  draw_logo(oled, 2);
  text_center(oled, kScreenWidth / 2, 54, "Harmony in your hands", Font::kTiny);
  return oled.flush();
}

bool render_notice_screen(OledSsd13xx& oled, const char* title, const char* detail) {
  oled.clear();
  frame(oled, 0, 0, kScreenWidth, kScreenHeight);
  text_center(oled, kScreenWidth / 2, 19, title, Font::kTitle);
  text_center(oled, kScreenWidth / 2, 41, detail, Font::kTiny);
  return oled.flush();
}

bool render_production_screen(OledSsd13xx& oled, const ProductionRenderCtx& context) {
  oled.clear();
  if (context.ui.calibration_open) draw_calibration(oled, context.ui, context.input.js);
  else {
    auto model = app::prod::model_snapshot(context.input, context.ui);
    if (model.clock_external && !context.input.engine.midi_clock().is_synced()) model.tempo = 0;
    draw_model(oled, model, context.input, context.ui);
  }
  return oled.flush();
}

}  // namespace ui
