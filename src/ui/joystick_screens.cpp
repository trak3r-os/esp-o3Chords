#include "ui/joystick_screens.h"

#include "app/parameters.h"
#include "engine/modifier.h"
#include "engine/music_theory.h"
#include "engine/pulse_player.h"
#include "ui/display_names.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ui {
namespace {
using app::JoystickPreview;
using app::PresetId;
using app::contract::ParamId;
using app::contract::UiModel;

// The dial sits right of centre; the column left of it names the result.
constexpr int kDialX = 88;
constexpr int kColumnX = 2;  // under the text of the header chip
constexpr int kColumnWidth = 47;

bool has_chord(const UiModel& m) { return m.active_chord_degree[0] != '\0'; }

// -- Frame shared by every preset ----------------------------------------------

// Preset on the left, the one setting a push reaches on the right. The one the
// encoder turns is filled.
void draw_header(OledSsd13xx& oled, const UiModel& m, bool show_chord) {
  const auto preset = m.config.active_preset;
  const char* name = app::kPresets[static_cast<size_t>(preset)].name;
  ParamId param = ParamId::Invalid;
  char label[24] = {}, value[24] = {};
  if (app::joystick_push_param(preset, param)) {
    char formatted[24] = {};
    app::parameters::format(m.config, param, label, sizeof(label), formatted, sizeof(formatted));
    // "Return" and "Keep" need their row's label; here the word is latch.
    std::snprintf(value, sizeof(value), "%s", param != ParamId::ChordLatch ? display_value(m.config, param, formatted)
                  : m.config.joy_families.chord.latch ? "Latch on" : "Latch off");
  }
  const bool on_param = value[0] && m.navigation.parameter == param;
  chip(oled, 0, 0, name, on_param ? ChipStyle::kPlain : ChipStyle::kFilled);
  int right = kScreenWidth;
  if (value[0]) {
    right -= chip_width(value);
    chip(oled, right, 0, value, on_param ? ChipStyle::kFilled : ChipStyle::kPlain);
  }
  if (!show_chord) return;
  // The chord the stick plays over, between the two while there is room.
  const int left = chip_width(name) + 4;
  if (has_chord(m)) {
    const int w = chord_width(m.active_chord_symbol, Font::kBody);
    if (w <= right - left - 4)
      chord(oled, value[0] ? (left + right - w) / 2 : right - w - 1, 1, m.active_chord_symbol, Font::kBody);
  } else if (!value[0]) {
    char key[24];
    std::snprintf(key, sizeof(key), "%s %s", m.config.key_name, m.config.scale_name);
    text_right(oled, right - 1, 2, key, Font::kTiny);
  }
}

void draw_footer(OledSsd13xx& oled, const char* message, bool alert = false) {
  if (alert) panel(oled, 0, kFooterY - 1, kScreenWidth, kBarHeight);
  text_center(oled, kScreenWidth / 2, kFooterY, message, Font::kBody, alert ? Ink::kOff : Ink::kOn);
}

// A caption over a large value, in the column beside the dial.
void column_caption(OledSsd13xx& oled, int y, const char* caption) {
  text_fit(oled, kColumnX, y, kColumnWidth, caption, Font::kTiny);
}

// The chord being shaped, or the key while there is none.
void column_harmony(OledSsd13xx& oled, const UiModel& m) {
  if (has_chord(m)) {
    column_caption(oled, 15, "Chord");
    chord_fit(oled, kColumnX, 38, kColumnWidth, m.active_chord_symbol, Font::kTitle);
    return;
  }
  column_caption(oled, 15, "Key");
  chord(oled, kColumnX, 24, m.config.key_name, Font::kTitle);
  // Two-word scales take two lines.
  char scale[16];
  std::snprintf(scale, sizeof(scale), "%s", m.config.scale_name);
  char* second = std::strchr(scale, ' ');
  if (second) *second++ = '\0';
  column_caption(oled, 42, scale);
  if (second) column_caption(oled, 49, second);
}

void note_labels(const JoystickPreview& p, const char* labels[8]) {
  for (uint8_t d = 0; d < 8; ++d) labels[d] = p.compass[d];
}

// -- NOTES ----------------------------------------------------------------------

// Lead: the scale as a staircase, the current step filled.
void draw_lead(OledSsd13xx& oled, const JoystickPreview& p, const StickView& s) {
  constexpr int kFloor = 54, kStep = 16, kRise = 4;
  const uint8_t current = s.walk_index % 8;
  for (uint8_t i = 0; i < 8; ++i) {
    const int x = i * kStep, top = kFloor - 2 - i * kRise;
    char name[4];
    size_t n = 0;
    for (const char* c = p.walk[i]; *c && n < 2 && ((*c >= 'A' && *c <= 'G') || *c == '#'); ++c)
      name[n++] = *c == '#' ? drivers::fb::kGlyphSharp : *c;
    name[n] = '\0';
    if (i == current) panel(oled, x, top - 10, kStep, kFloor - top + 10);
    else {
      oled.rect(x, top, kStep, 1);
      if (i && i != current + 1) oled.rect(x, top, 1, kRise + 1);
    }
    text_center(oled, x + kStep / 2, top - 8, name, Font::kBody, i == current ? Ink::kOff : Ink::kOn);
  }
  oled.text(kColumnX, 12, p.current, Font::kTitle);
  char velocity[12];
  std::snprintf(velocity, sizeof(velocity), "Vel %u", p.velocity);
  oled.text(kColumnX, 29, velocity, Font::kTiny);
}

// Bass and Drone: eight notes, one per direction.
void draw_note_dial(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  const char* labels[8];
  note_labels(p, labels);
  dial(oled, kDialX, labels, {s.direction, s.latched_mask, s.direction, s.keys});
  if (s.direction >= 0) {
    column_caption(oled, 15, m.config.active_preset == PresetId::kDrone ? "Root" : "Note");
    chord_fit(oled, kColumnX, 38, kColumnWidth, p.compass[s.direction & 7], Font::kTitle);
    if (m.config.joy_families.notes.velocity_mode == app::NoteVelocityMode::kFixed) {
      char velocity[12];
      std::snprintf(velocity, sizeof(velocity), "Vel %u", p.velocity);
      column_caption(oled, 42, velocity);
    }
  } else if (s.latched_mask) {
    uint8_t held = 0;
    for (uint8_t mask = s.latched_mask; mask; mask >>= 1) held += mask & 1;
    char count[8];
    std::snprintf(count, sizeof(count), "%u", held);
    column_caption(oled, 15, "Holding");
    oled.text(kColumnX, 24, count, Font::kTitle);
    column_caption(oled, 42, held == 1 ? "Chord" : "Chords");
  } else {
    column_harmony(oled, m);
  }
}

// Harp: the strings as they are strung, long and low at the bottom. A string
// that rings swings; the pointer is the stick.
void draw_harp(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p) {
  constexpr int kLeft = 52, kTop = 12, kBottom = 53;
  const int count = std::min<int>(p.harp_count, 12);
  const int cursor = p.harp_cursor;
  if (cursor >= 0 && cursor < count) {
    char note[8];
    engine::midi_note_label(p.harp_notes[cursor], note, sizeof(note));
    column_caption(oled, 15, "String");
    chord_fit(oled, kColumnX, 38, 40, note, Font::kTitle);
    if (has_chord(m)) chord_fit(oled, kColumnX, 50, 40, m.active_chord_symbol, Font::kBody);
  } else {
    column_harmony(oled, m);
  }
  if (!count) return;
  const int spread = std::min(kBottom - kTop, (count - 1) * 6);
  const auto row = [&](int i) { return (kBottom + kTop + spread) / 2 - (count > 1 ? spread * i / (count - 1) : 0); };
  const auto end = [&](int i) { return 125 - (row(0) - row(i)) / 2; };
  // Pillar and neck.
  oled.rect(kLeft - 2, row(count - 1) - 1, 2, row(0) - row(count - 1) + 3);
  oled.line(end(0) + 1, row(0) + 1, end(count - 1) + 1, row(count - 1) - 1);
  oled.line(end(0) + 2, row(0) + 1, end(count - 1) + 2, row(count - 1) - 1);
  for (int i = 0; i < count; ++i) {
    static constexpr int8_t kWave[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    const bool ringing = (p.harp_ringing >> i) & 1;
    if (!ringing) {
      if (i == cursor) oled.rect(kLeft, row(i), end(i) - kLeft, 1);
      else dotted_hline(oled, kLeft, end(i), row(i));
      continue;
    }
    for (int x = kLeft; x <= end(i); ++x) pixel(oled, x, row(i) + kWave[(x - kLeft) % 8]);
  }
  if (cursor >= 0 && cursor < count) {
    const char pointer[2] = {drivers::fb::kGlyphRight, '\0'};
    oled.text(kLeft - 7, row(cursor) - 3, pointer);
  }
}

// -- CHORD ----------------------------------------------------------------------

int8_t direction_of(const JoystickPreview& p, const char* value) {
  for (int8_t d = 0; value[0] && d < 8; ++d)
    if (!std::strcmp(p.compass[d], value)) return d;
  return -1;
}

void chord_labels(const JoystickPreview& p, char storage[8][12], const char* labels[8]) {
  for (uint8_t d = 0; d < 8; ++d) {
    quality_text(p.compass[d], Font::kBody, storage[d], sizeof(storage[d]));
    labels[d] = storage[d];
  }
}

// Colors and Discover: what the next chord key will sound like.
void draw_colors(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  char storage[8][12];
  const char* labels[8];
  chord_labels(p, storage, labels);
  const int8_t armed = direction_of(p, s.armed);
  dial(oled, kDialX, labels, {s.direction, static_cast<uint8_t>(armed >= 0 ? 1u << armed : 0), s.direction, s.keys});
  const char* next = s.direction >= 0 ? p.compass[s.direction & 7] : s.armed;
  if (!next[0]) { column_harmony(oled, m); return; }
  column_caption(oled, 15, "Next chord");
  char value[12];
  quality_text(next, Font::kTitle, value, sizeof(value));
  text_fit(oled, kColumnX, text_width(value, Font::kTitle) <= kColumnWidth ? 24 : 28, kColumnWidth, value,
           text_width(value, Font::kTitle) <= kColumnWidth ? Font::kTitle : Font::kBody);
}

// Voicings: the names are long, so the dial takes the middle of the screen.
void draw_voicings(OledSsd13xx& oled, const JoystickPreview& p, const StickView& s) {
  const char* labels[8];
  note_labels(p, labels);
  const int8_t armed = direction_of(p, s.armed);
  dial(oled, kScreenWidth / 2, labels, {s.direction, static_cast<uint8_t>(armed >= 0 ? 1u << armed : 0), s.direction, s.keys});
}

// Morph: the chord as written, and what it has become.
void draw_morph(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  char storage[8][12];
  const char* labels[8];
  chord_labels(p, storage, labels);
  const uint8_t latched = p.latched && p.active_dir >= 0 ? static_cast<uint8_t>(1u << (p.active_dir & 7)) : 0;
  dial(oled, kDialX, labels, {p.active_dir, latched, s.direction, s.keys});
  if (!p.morph_from[0] || p.active_dir < 0) { column_harmony(oled, m); return; }
  // Same places as at rest: what it was where the caption is, large what it is.
  const char arrow[2] = {drivers::fb::kGlyphTo, '\0'};
  const int w = chord_fit(oled, kColumnX, 21, kColumnWidth - 8, p.morph_from, Font::kBody);
  oled.text(kColumnX + w + 3, 14, arrow);
  chord_fit(oled, kColumnX, 38, kColumnWidth, p.morph_to[0] ? p.morph_to : p.morph_from, Font::kTitle);
  if (p.latched) column_caption(oled, 42, "Held");
}

// One turn of a rhythm across the screen: a block per hit, as long as it rings
// and as tall as it is loud. The one that is ringing fills, under the playhead.
void draw_pulse_lane(OledSsd13xx& oled, const engine::PulsePattern& pattern, uint8_t tick) {
  constexpr int kFloor = 64;
  const int length = pattern.length ? pattern.length : 24;
  const int now = tick % length;
  const auto column = [&](int t) { return t * kScreenWidth / length; };
  dotted_hline(oled, 0, kScreenWidth - 1, kFloor - 1, 3);
  for (uint8_t i = 0; i < pattern.num_hits; ++i) {
    const auto& hit = pattern.hits[i];
    const int height = std::clamp(hit.accent * 8 / 100, 3, 8);
    const int until = std::min<int>(i + 1 < pattern.num_hits ? pattern.hits[i + 1].tick : length, hit.tick + pattern.gate);
    const int x = column(hit.tick), w = std::max(3, column(until) - x - 1);
    if (now >= hit.tick && now < until) panel(oled, x, kFloor - height, w, height);
    else frame(oled, x, kFloor - height, w, height);
  }
  const int head = column(now);
  oled.rect(head - 1, kFooterY, 3, 8, Ink::kOff);
  oled.rect(head, kFooterY, 1, 8);
}

// Pulse: eight rhythms; the one in force runs along the bottom.
void draw_pulse(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  const char* labels[8];
  for (uint8_t d = 0; d < 8; ++d) labels[d] = engine::pulse_pattern(d).name;
  const uint8_t latched = p.latched && p.active_dir >= 0 ? static_cast<uint8_t>(1u << (p.active_dir & 7)) : 0;
  dial(oled, kDialX, labels, {p.active_dir, latched, s.direction, s.keys});
  column_harmony(oled, m);
  if (p.latched) column_caption(oled, 42, "Held");
}

// -- SOLO -----------------------------------------------------------------------

// The line it is playing, as a contour that climbs and falls with the pitch.
void draw_solo_trail(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p) {
  constexpr int kTop = 13, kBottom = 51, kWidth = 92;
  const int count = std::min<int>(p.solo_trail_count, 24);
  int low = 127, high = 0;
  for (int i = 0; i < count; ++i) {
    if (!p.solo_trail[i]) continue;
    low = std::min<int>(low, p.solo_trail[i]);
    high = std::max<int>(high, p.solo_trail[i]);
  }
  if (high < low) return;
  // At least an octave tall, so a repeated note does not look like a leap, and
  // in steps of half an octave: the line behind the newest note stands still
  // until the melody really leaves the picture.
  low -= low % 6;
  high = low + std::max(12, (high - low + 5) / 6 * 6);
  const auto row = [&](int note) { return kBottom - (note - low) * (kBottom - kTop) / (high - low); };
  int previous = -1;
  for (int i = 0; i < count; ++i) {
    // The newest note is always at the right edge of the contour.
    const int x = (24 - count + i) * kWidth / 24, note = p.solo_trail[i];
    if (!note) { previous = -1; continue; }
    const int y = row(note);
    // The last few notes are drawn heavier: the line fades into the past.
    const int weight = count - i <= 7 ? 2 : 1;
    if (previous >= 0 && previous != y) oled.rect(x, std::min(previous, y), weight, std::abs(previous - y) + weight);
    oled.rect(x, y, 5, weight);
    previous = y;
  }
  const int last = p.solo_trail[count - 1];
  if (last) {
    disc(oled, kWidth + 2, row(last), 2);
    char note[8];
    engine::midi_note_label(static_cast<uint8_t>(last), note, sizeof(note));
    const int w = std::min(chord_width(note, Font::kTitle), 30);
    chord_fit(oled, kScreenWidth - 1 - w, 34, 30, note, Font::kTitle);
  }
  // A speed the stick decides is heard, not named.
  if (m.config.joy_families.solo.speed != app::SoloSpeed::kStick)
    text_right(oled, kScreenWidth - 1, 40, p.solo_speed, Font::kTiny);
}

// The phrase stays only while it goes on; at rest the screen says how to steer.
bool solo_plays(const JoystickPreview& p) { return p.solo_trail_count && (p.active_dir >= 0 || p.latched); }

void draw_solo(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  if (solo_plays(p)) { draw_solo_trail(oled, m, p); return; }
  static constexpr const char* kSteer[8] = {"Busy", "", "High", "", "Calm", "", "Low", ""};
  dial(oled, kDialX, kSteer, {s.direction, 0, s.direction, s.keys});
  column_harmony(oled, m);
}

// -- CONT -----------------------------------------------------------------------

void axis_name(app::ContTarget target, uint8_t cc, char axis, char* out, size_t size) {
  switch (target) {
    case app::ContTarget::kBend: std::snprintf(out, size, "%c  Pitch bend", axis); return;
    case app::ContTarget::kVibrato: std::snprintf(out, size, "%c  Vibrato", axis); return;
    case app::ContTarget::kAftertouch: std::snprintf(out, size, "%c  Aftertouch", axis); return;
    case app::ContTarget::kCc: break;
  }
  const char* name = cc == 1 ? "Mod wheel" : cc == 2 ? "Breath" : cc == 7 ? "Volume" : cc == 10 ? "Pan"
                   : cc == 11 ? "Expression" : cc == 64 ? "Sustain" : cc == 71 ? "Resonance"
                   : cc == 74 ? "Cutoff" : cc == 91 ? "Reverb" : cc == 93 ? "Chorus" : "";
  std::snprintf(out, size, "%c  CC%u %s", axis, cc, name);
}

// Bend and Macro: where the stick is, and what each axis sends.
void draw_pad(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  constexpr int kSize = 43, kX = 1, kY = 11, kCenter = kSize / 2;
  const auto& cont = m.config.joy_families.cont;
  frame(oled, kX, kY, kSize, kSize);
  dotted_hline(oled, kX + 3, kX + kSize - 4, kY + kCenter);
  dotted_vline(oled, kX + kCenter, kY + 3, kY + kSize - 4);
  const int cx = kX + kCenter + std::clamp(s.x, -512, 512) * 17 / 512;
  const int cy = kY + kCenter - std::clamp(s.y, -512, 512) * 17 / 512;
  disc(oled, cx, cy, 4, Ink::kOff);
  disc(oled, cx, cy, 3);

  const auto axis = [&](char name, app::ContTarget target, uint8_t cc, const char* sent, int y) {
    char label[24], value[16];
    axis_name(target, cc, name, label, sizeof(label));
    oled.text(52, y, label, Font::kTiny);
    int end;
    if (target == app::ContTarget::kBend) {
      const int tenths = s.bend_tenths;
      std::snprintf(value, sizeof(value), "%s%d.%d", tenths < 0 ? "-" : tenths > 0 ? "+" : "",
                    std::abs(tenths) / 10, std::abs(tenths) % 10);
      end = oled.text(52, y + 6, value, Font::kTitle);
      oled.text(end + 1, y + 15, "ST", Font::kTiny);
    } else {
      oled.text(52, y + 6, sent[0] ? sent : "--", Font::kTitle);
    }
  };
  axis('X', cont.x_target, cont.x_cc, p.x_value, 11);
  axis('Y', cont.y_target, cont.y_cc, p.y_value, 34);
}

}  // namespace

void draw_joystick_screen(OledSsd13xx& oled, const UiModel& m, const JoystickPreview& p, const StickView& s) {
  const auto preset = static_cast<PresetId>(std::min<uint8_t>(static_cast<uint8_t>(m.config.active_preset),
                                                              static_cast<uint8_t>(PresetId::kCount) - 1));
  const auto& info = app::kPresets[static_cast<size_t>(preset)];
  const bool idle = s.direction < 0 && p.active_dir < 0;
  const char* footer = info.hint;
  bool chord_in_header = true;
  switch (info.family) {
    case app::JoyFamily::kNotes:
      // The gesture decides the picture: any NOTES preset can be retuned.
      if (m.config.joy_families.notes.gesture == app::NoteGesture::kSweep) {
        draw_harp(oled, m, p);
        chord_in_header = false;
        if (s.keys) footer = "2 strums up, 8 down";
      } else if (m.config.joy_families.notes.gesture == app::NoteGesture::kWalk) {
        draw_lead(oled, p, s);
        if (s.keys) footer = "2 steps up, 8 down";
      } else {
        chord_in_header = false;
        draw_note_dial(oled, m, p, s);
        if (idle && s.latched_mask) footer = "Push again to stop";
      }
      break;
    case app::JoyFamily::kChord:
      chord_in_header = false;
      if (preset == PresetId::kPulse) draw_pulse(oled, m, p, s);
      else if (preset == PresetId::kMorph) {
        draw_morph(oled, m, p, s);
        if (p.latched && s.direction < 0) footer = "Push again to stop";
      }
      else if (preset == PresetId::kVoicings) { draw_voicings(oled, p, s); chord_in_header = true; }
      else {
        draw_colors(oled, m, p, s);
        if (idle && s.armed[0]) footer = "Push again to clear";
      }
      break;
    case app::JoyFamily::kSolo:
      chord_in_header = solo_plays(p);
      draw_solo(oled, m, p, s);
      if (p.latched && s.direction < 0) footer = "Flick to stop";
      break;
    case app::JoyFamily::kCont:
      draw_pad(oled, m, p, s);
      if (s.keys) footer = "Only the stick moves it";
      break;
    default: {
      const char* labels[8];
      note_labels(p, labels);
      dial(oled, kScreenWidth / 2, labels, {s.direction, 0, s.direction, s.keys});
      break;
    }
  }
  draw_header(oled, m, chord_in_header);
  if (s.recenter) draw_footer(oled, "Release the stick", true);
  else if (preset == PresetId::kPulse && p.active_dir >= 0)
    draw_pulse_lane(oled, engine::pulse_pattern(static_cast<uint8_t>(p.active_dir)), p.pulse_tick);
  else draw_footer(oled, footer);
}

}  // namespace ui
