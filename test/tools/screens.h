#pragma once

// Every screen the device can show, reached by playing the simulated
// instrument of device.h: screen_dump prints them, contact_sheet.py lays them
// out, and test_ui_snapshot pins the ones marked `golden`. One solo is pinned,
// for the docs; the others would only repeat the improviser's choices.
#include "device.h"

#include <functional>
#include <vector>

namespace screens {

struct Screen {
  const char* name;
  std::function<void(Rig&)> play;    // through the real app, or
  std::function<bool(Rig&)> notice;  // the screens main.cpp draws by itself
  bool golden = true;
  // Keeps playing after `play`, for the screens that move: called before
  // every further frame with its number. Null where only the clock moves them.
  std::function<void(Rig&, int)> move = nullptr;
};

inline void render(const Screen& s, Rig& r) {
  if (s.notice) { s.notice(r); return; }
  s.play(r);
  r.draw();
}

// -- Situations that several screens share ----------------------------------------

// Picks a preset and waits for its pop-up to go.
inline void at_rest(Rig& r, PresetId preset, int degree = 0) {
  r.preset(preset);
  r.settle();
  if (degree) { r.chord(degree); r.run(200); }
}

inline void latch(Rig& r) { r.set(P::ChordLatch, 1); r.set(P::SoloLatch, 1); r.settle(); }

inline void keys(Rig& r) { r.set(P::KeypadAsJoy, 1); r.settle(); }

// Colors arms `dir` of its palette, then back to the chords.
inline void arm(Rig& r, int dir, const char* palette = "CLSC") {
  at_rest(r, PresetId::kColors);
  r.choose(P::ChordPalette, palette);
  r.settle();
  r.push(dir);
  r.let_go();
  r.tap(13);
  r.settle();
}

inline const std::vector<Screen>& all() {
  using Action = app::contract::ConfirmationAction;
  static const std::vector<Screen> kScreens = {
    {"boot", nullptr, [](Rig& r) { return ui::render_boot_screen(r.oled); }, false},
    {"notice", nullptr, [](Rig& r) { return ui::render_notice_screen(r.oled, "Restarting", "One moment"); }},

    // PLAY
    {"play_idle", [](Rig&) {}, nullptr},
    {"play_idle_jazz", [](Rig& r) { r.choose(P::Scale, "Jazz"); r.set(P::Key, 1); r.settle(); }, nullptr},
    {"play_idle_long", [](Rig& r) { r.choose(P::Scale, "Harmonic Minor"); r.set(P::Key, 6); r.settle(); }, nullptr},
    {"play_latched", [](Rig& r) { at_rest(r, PresetId::kPulse, 4); latch(r); r.push(0); r.let_go(); r.tap(13); r.settle(); r.run(260); }, nullptr},
    {"play_latched_long", [](Rig& r) { r.set(P::Key, 1); r.choose(P::Scale, "Harmonic Minor"); at_rest(r, PresetId::kDrone);
       r.push(2); r.let_go(); r.tap(13); r.settle(); }, nullptr},
    {"play_idle_widest", [](Rig& r) { r.set(P::Key, 1); r.choose(P::Scale, "Sevenths"); r.settle(); }, nullptr},
    {"play_offline", [](Rig& r) { stub::usb_linked = false; r.run(10); r.chord(1); r.run(200); }, nullptr},
    {"play_held", [](Rig& r) { r.chord(1); r.run(200); }, nullptr},
    {"play_chord", [](Rig& r) { stub::ble_linked = true; r.choose(P::Scale, "Sevenths"); r.settle();
       r.chord(1); r.run(300); }, nullptr},
    {"play_long", [](Rig& r) { r.choose(P::Scale, "Natural Minor"); r.set(P::Key, 11); r.settle();
       arm(r, 5, "7THS"); r.chord(2); r.run(300); }, nullptr},
    {"play_register", [](Rig& r) { r.choose(P::Scale, "Neo Soul"); r.settle(); r.tap(11); r.run(100); r.tap(11); r.run(100);
       r.tap(10); r.run(100); r.tap(10); r.settle(); r.chord(3); r.run(300); }, nullptr},
    {"play_released", [](Rig& r) { r.chord(6); r.run(300); r.chord(6, false); r.run(300); }, nullptr},
    {"play_armed", [](Rig& r) { arm(r, 1); r.chord(2); r.run(300); }, nullptr},
    {"play_armed_idle", [](Rig& r) { arm(r, 1); }, nullptr},
    {"play_arp", [](Rig& r) { r.choose(P::Articulation, "Arp"); r.settle(); r.chord(5); r.run(560); }, nullptr},
    {"play_cursor_key", [](Rig& r) { while (r.model().navigation.parameter != P::Key) r.click(); }, nullptr},
    {"play_voice_leading", [](Rig& r) { r.chord(1); r.run(200); r.chord(1, false);
       while (r.model().navigation.parameter != P::VoiceLeading) r.click();
       r.chord(4); r.run(200); }, nullptr},

    // The map under 0
    {"layer", [](Rig& r) { at_rest(r, PresetId::kHarp); r.key(13); r.run(700); }, nullptr},
    {"layer_tap", [](Rig& r) { at_rest(r, PresetId::kPulse); r.key(13); r.run(300);
       for (int i = 0; i < 4; ++i) { r.key(15); r.run(120); if (i < 3) { r.key(15, false); r.run(330); } } }, nullptr},
    {"layer_external", [](Rig& r) { at_rest(r, PresetId::kDiscover);
       r.key(13); for (int i = 0; i < 160; ++i) { r.engine.midi_clock().feed_byte(0xF8, engine::ClockSource::kUsb); r.run(29); } }, nullptr},
    {"layer_waiting", [](Rig& r) { r.choose(P::ClockSource, "External"); r.settle(); r.key(13); r.run(300); }, nullptr},

    // Pop-ups, over whatever is open
    {"toast_key", [](Rig& r) { r.chord(1); r.key(3); r.run(20); r.key(3, false); r.run(20); }, nullptr},
    {"toast_key_long", [](Rig& r) { r.choose(P::Scale, "Harmonic Minor"); r.set(P::Key, 5); r.settle();
       r.tap(3); }, nullptr},
    {"toast_octave", [](Rig& r) { r.chord(1); r.key(11); r.run(20); }, nullptr},
    {"toast_octave_limit", [](Rig& r) { for (int i = 0; i < 4; ++i) { r.tap(11); r.run(60); } }, nullptr},
    {"toast_inversion", [](Rig& r) { r.chord(1); r.key(10); r.run(20); }, nullptr},
    {"toast_preset", [](Rig& r) { r.preset(PresetId::kDiscover); r.run(100); }, nullptr},
    {"toast_latch", [](Rig& r) { at_rest(r, PresetId::kPulse, 1); latch(r); r.push(0); r.let_go(); r.tap(13); r.run(200); }, nullptr},
    {"toast_panic", [](Rig& r) { r.chord(1); r.key(12); r.run(700); }, nullptr},
    {"toast_saved", [](Rig& r) { r.menu(); r.menu_to(P::Velocity); r.click(); r.turn(3); r.menu(); r.run(1300); }, nullptr},
    {"toast_not_saved", [](Rig& r) { r.ui.storage_blocked = true; r.set(P::Velocity, 3); r.menu(); r.menu(); r.run(1300); }, nullptr},
    {"toast_voice_leading", [](Rig& r) { while (r.model().navigation.parameter != P::VoiceLeading) r.click();
       r.turn(1); r.run(20); }, nullptr},

    // Menus and editors
    {"menu_chords", [](Rig& r) { r.menu(); r.menu_to(P::Velocity); }, nullptr},
    {"menu_chords_arp", [](Rig& r) { r.menu(); r.menu_to(P::Articulation); r.click(); r.turn(2); r.click(); r.run(10); r.turn(3); }, nullptr},
    {"menu_joystick", [](Rig& r) { at_rest(r, PresetId::kLead); r.menu(); r.turn(2); }, nullptr},
    {"menu_solo", [](Rig& r) { at_rest(r, PresetId::kSolo); r.menu(); r.turn(2); }, nullptr},
    {"menu_macro", [](Rig& r) { at_rest(r, PresetId::kMacro); r.menu(); r.turn(3); }, nullptr},
    {"menu_system", [](Rig& r) { r.system(); r.menu_to(P::BleEnabled); }, nullptr},
    {"menu_system_restart", [](Rig& r) { r.system(); r.menu_to(P::UsbRole); r.click(); r.turn(1); r.click(); }, nullptr},
    {"menu_system_blocked", [](Rig& r) { r.ui.storage_blocked = true; r.system(); r.menu_to(Action::Reset); }, nullptr},
    {"menu_system_end", [](Rig& r) { r.system(); r.turn(40); }, nullptr},
    {"edit_velocity", [](Rig& r) { r.menu(); r.menu_to(P::Velocity); r.click(); }, nullptr},
    {"edit_duration", [](Rig& r) { r.edit(P::Duration); }, nullptr},
    {"edit_tempo", [](Rig& r) { r.menu(); r.menu_to(P::Bpm); r.click(); }, nullptr},
    {"edit_channel", [](Rig& r) { r.system(); r.menu_to(P::ChordChannel); r.click(); r.turn(9); }, nullptr},
    {"edit_octave", [](Rig& r) { at_rest(r, PresetId::kBass); r.menu(); r.menu_to(P::NotesOctave); r.click(); }, nullptr},
    {"edit_scale", [](Rig& r) { r.choose(P::Scale, "Bossa Nova"); r.menu(); r.menu_to(P::Scale); r.click(); }, nullptr},
    {"edit_scale_long", [](Rig& r) { r.choose(P::Scale, "Harmonic Minor"); r.menu(); r.menu_to(P::Scale); r.click(); }, nullptr},
    {"edit_voicing", [](Rig& r) { r.menu(); r.menu_to(P::Voicing); r.click(); r.turn(2); }, nullptr},
    {"edit_key", [](Rig& r) { r.menu(); r.menu_to(P::Key); r.click(); r.turn(2); }, nullptr},
    {"edit_key_ideas", [](Rig& r) { arm(r, 3); r.chord(1); r.run(200);
       r.menu(); r.menu_to(P::Key); r.click(); }, nullptr},
    {"confirm_reset", [](Rig& r) { r.system(); r.menu_to(Action::Reset); r.click(); }, nullptr},
    {"confirm_dfu", [](Rig& r) { r.system(); r.menu_to(Action::Dfu); r.click(); r.turn(1); }, nullptr},
    {"info_logo", [](Rig& r) { r.system(); r.menu_to(Action::Info); r.click(); }, nullptr},
    {"info_details", [](Rig& r) { r.system(); r.menu_to(Action::Info); r.click(); r.click(); }, nullptr},
    {"calibration", [](Rig& r) { r.system(); r.menu_to(Action::Calibrate); r.click(); r.to(0.2f, 0.3f, 60); }, nullptr},
    {"calibration_run", [](Rig& r) { r.system(); r.menu_to(Action::Calibrate); r.click(); r.run(20);
       r.ui.calibration_progress = 60; r.ui.calibration_result = drivers::CalibrationResult::Sampling; }, nullptr},

    // The twelve presets: at rest, pushed, latched
    {"lead_idle", [](Rig& r) { at_rest(r, PresetId::kLead); }, nullptr},
    {"lead", [](Rig& r) { at_rest(r, PresetId::kLead, 1); r.push(2); r.let_go(); r.run(100); r.push(2); r.run(40); }, nullptr, true,
       [](Rig& r, int f) { if (f % 6 == 3) r.let_go(); else if (f % 6 == 0) r.push(2, 40); }},
    {"solo_idle", [](Rig& r) { at_rest(r, PresetId::kSolo, 6); }, nullptr},
    {"solo_start", [](Rig& r) { at_rest(r, PresetId::kSolo, 6); r.push(0); r.run(300); }, nullptr, false},
    {"solo", [](Rig& r) { at_rest(r, PresetId::kSolo, 6); r.push(1); r.run(4000); }, nullptr},
    {"solo_latched", [](Rig& r) { at_rest(r, PresetId::kSolo, 6); latch(r); r.push(0); r.run(300); r.let_go(); r.run(2500); }, nullptr, false},
    {"solo_released", [](Rig& r) { at_rest(r, PresetId::kSolo, 6); r.push(1); r.run(2000); r.let_go(); r.run(1000); }, nullptr, false},
    {"harp_idle", [](Rig& r) { at_rest(r, PresetId::kHarp); }, nullptr},
    {"harp", [](Rig& r) { r.choose(P::Scale, "Sevenths"); at_rest(r, PresetId::kHarp, 1); r.to(0, 0.45f, 150); r.run(40); }, nullptr, true,
       [](Rig& r, int f) { r.to(0, 0.95f * std::sin(f * 0.35f), 40); }},
    {"harp_high", [](Rig& r) { at_rest(r, PresetId::kHarp); r.set(P::NotesOctave, 2); r.key(11); r.key(11, false); r.settle();
       r.chord(4); r.push(6, 200); }, nullptr},
    {"bass_idle", [](Rig& r) { at_rest(r, PresetId::kBass); }, nullptr},
    {"bass", [](Rig& r) { at_rest(r, PresetId::kBass, 1); r.push(2); r.run(60); }, nullptr},
    {"morph_idle", [](Rig& r) { at_rest(r, PresetId::kMorph, 1); }, nullptr},
    {"morph", [](Rig& r) { at_rest(r, PresetId::kMorph, 1); r.push(2); r.run(60); }, nullptr},
    {"morph_latched", [](Rig& r) { r.set(P::Key, 9); at_rest(r, PresetId::kMorph, 6); latch(r); r.push(5); r.let_go(); r.settle(); }, nullptr},
    {"pulse_idle", [](Rig& r) { at_rest(r, PresetId::kPulse, 2); }, nullptr},
    {"pulse", [](Rig& r) { at_rest(r, PresetId::kPulse, 2); r.push(5); r.run(900); }, nullptr},
    {"pulse_latched", [](Rig& r) { at_rest(r, PresetId::kPulse, 2); latch(r); r.push(3); r.let_go(); r.settle(); }, nullptr},
    {"colors_idle", [](Rig& r) { at_rest(r, PresetId::kColors, 1); }, nullptr},
    {"colors", [](Rig& r) { at_rest(r, PresetId::kColors, 1); r.push(1); r.run(60); }, nullptr},
    {"colors_armed", [](Rig& r) { at_rest(r, PresetId::kColors, 1); r.choose(P::ChordPalette, "7THS"); r.settle();
       r.push(5); r.let_go(); r.run(200); }, nullptr},
    {"discover_idle", [](Rig& r) { at_rest(r, PresetId::kDiscover, 5); }, nullptr},
    {"discover", [](Rig& r) { at_rest(r, PresetId::kDiscover, 5); r.push(1); r.let_go(); r.run(200); }, nullptr},
    {"voicings", [](Rig& r) { at_rest(r, PresetId::kVoicings, 1); r.push(6); r.let_go(); r.settle(); }, nullptr},
    {"voicings_push", [](Rig& r) { at_rest(r, PresetId::kVoicings); r.push(4); r.run(60); }, nullptr},
    {"drone_idle", [](Rig& r) { at_rest(r, PresetId::kDrone); }, nullptr},
    {"drone", [](Rig& r) { at_rest(r, PresetId::kDrone); r.push(2); r.let_go(); r.run(100); r.push(4); r.let_go(); r.settle(); }, nullptr},
    {"drone_push", [](Rig& r) { at_rest(r, PresetId::kDrone); r.push(2); r.let_go(); r.settle(); r.push(7); r.run(60); }, nullptr},
    {"bend_idle", [](Rig& r) { at_rest(r, PresetId::kBend, 5); }, nullptr},
    {"bend", [](Rig& r) { at_rest(r, PresetId::kBend, 5); r.to(0.75f, 0.4f, 100); r.run(60); }, nullptr, true,
       [](Rig& r, int f) { r.to(0.8f * std::cos(f * 0.3f), 0.8f * std::sin(f * 0.3f), 40); }},
    {"bend_recenter", [](Rig& r) { at_rest(r, PresetId::kBend); r.to(-0.95f, 0, 60); r.key(12); r.run(700); r.key(12, false);
       r.settle(); }, nullptr},
    {"macro_idle", [](Rig& r) { at_rest(r, PresetId::kMacro); }, nullptr},
    {"macro", [](Rig& r) { at_rest(r, PresetId::kMacro); r.to(-0.4f, 0.6f, 100); r.run(60); }, nullptr, true,
       [](Rig& r, int f) { r.to(0.8f * std::cos(f * 0.3f), 0.8f * std::sin(f * 0.3f), 40); }},

    // Keys 1-9 as the stick
    {"keys_map", [](Rig& r) { at_rest(r, PresetId::kSolo); r.tap(13); keys(r); }, nullptr},
    {"keys_map_bend", [](Rig& r) { at_rest(r, PresetId::kBend); r.tap(13); keys(r); }, nullptr},
    {"keys_bass_idle", [](Rig& r) { at_rest(r, PresetId::kBass); keys(r); }, nullptr},
    {"keys_bass", [](Rig& r) { at_rest(r, PresetId::kBass); keys(r); r.key(2); r.run(60); }, nullptr},
    {"keys_voicings", [](Rig& r) { at_rest(r, PresetId::kVoicings); keys(r); r.tap(9); r.settle(); }, nullptr},
    {"keys_solo_idle", [](Rig& r) { at_rest(r, PresetId::kSolo); keys(r); }, nullptr},
    {"keys_lead_idle", [](Rig& r) { at_rest(r, PresetId::kLead); keys(r); }, nullptr},
    {"keys_harp", [](Rig& r) { at_rest(r, PresetId::kHarp); keys(r); r.key(1); r.run(40); }, nullptr},
    {"keys_bend_idle", [](Rig& r) { at_rest(r, PresetId::kBend); keys(r); }, nullptr},
  };
  return kScreens;
}

}  // namespace screens
