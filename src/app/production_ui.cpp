#include "app/production_ui.h"
#include "app/config_codec.h"
#include "app/input_joystick.h"
#include "app/parameters.h"
#include "app/progression_modes.h"
#include "app/settings_bridge.h"
#include "engine/music_theory.h"
#include "ui/display_names.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace app::prod {
namespace {
using P = contract::ParamId;

constexpr uint32_t kLongPressMs = 650;   // `*`, `#`, and the longest tap of `0`
constexpr uint32_t kRestingMs = 5000;     // of silence, before PLAY shows the keys again
constexpr uint32_t kTapTimeoutMs = 2000;  // a longer gap starts a new tempo

contract::Config cfg(const InputContext& c) {
  return c.app_state.config();
}

uint8_t visible_count(const contract::Config& c, const UiState& u) {
  size_t n = 0; const auto* d = parameters::all(n); uint8_t result = 0;
  for (size_t i = 0; i < n; ++i) if (parameters::visible(c, d[i].id, u.parameter_filter)) ++result;
  return result;
}

uint8_t action_count(const UiState& u) {
  return u.parameter_filter == contract::ParameterFilter::System ? 6 : 0;
}

contract::ConfirmationAction action_at(const UiState& u, uint8_t index) {
  if (u.parameter_filter != contract::ParameterFilter::System) return contract::ConfirmationAction::None;
  if (index == 0) return contract::ConfirmationAction::Panic;
  if (index == 1) return contract::ConfirmationAction::Reset;
  if (index == 2) return contract::ConfirmationAction::Reboot;
  if (index == 3) return contract::ConfirmationAction::Dfu;
  if (index == 4) return contract::ConfirmationAction::Info;
  return contract::ConfirmationAction::Calibrate;
}

bool visible_at(const contract::Config& c, const UiState& u, uint8_t wanted, P& result) {
  size_t n = 0; const auto* d = parameters::all(n); uint8_t pos = 0;
  for (size_t i = 0; i < n; ++i) {
    if (!parameters::visible(c, d[i].id, u.parameter_filter)) continue;
    if (pos++ == wanted) { result = d[i].id; return true; }
  }
  return false;
}

void first(const InputContext& c, UiState& u) {
  P id = P::Invalid; u.selected_action = contract::ConfirmationAction::None;
  u.selected_parameter = visible_at(cfg(c), u, 0, id) ? id : P::Velocity;
}

void toast(InputContext& c, const char* title, const char* value) {
  show_toast(c.nav, c.t, title, value);
}

void toast_key(InputContext& c) {
  const auto& config = c.app_state.config();
  char value[24];
  std::snprintf(value, sizeof(value), "%s %s", config.key_name, config.scale_name);
  toast(c, "KEY", value);
}

void toast_tempo(InputContext& c) {
  char value[16];
  std::snprintf(value, sizeof(value), "%ld BPM", std::lround(c.app_state.config().bpm));
  toast(c, "TEMPO", value);
}

// PLAY prints the value under the cursor in small type. Edits that change how
// the whole instrument answers are announced as well; EDIT shows its value
// large already.
void toast_edit(InputContext& c, P id) {
  const auto& config = c.app_state.config();
  char label[24], value[24];
  switch (id) {
    case P::Key: toast_key(c); break;
    case P::JoystickRecipe: toast(c, "PRESET", kPresets[static_cast<size_t>(config.active_preset)].name); break;
    case P::SoloLatch: toast(c, "LATCH", config.joy_families.solo.latch ? "On" : "Off"); break;
    case P::ChordLatch: toast(c, "LATCH", config.joy_families.chord.latch ? "On" : "Off"); break;
    case P::VoiceLeading:
      if (parameters::format(config, id, label, sizeof(label), value, sizeof(value)))
        toast(c, "VOICE LEADING", value);
      break;
    default: break;
  }
}

// Something the joystick latched keeps sounding with the stick at rest.
bool latch_running(const InputContext& c) { return c.js.latch_active || c.js.drone_active_mask != 0; }

// Plays the chord of a key the way Trigger asks for. An arpeggio or strum
// rhythm repeats by going round on the beat; only a plain chord needs the main
// loop to strike it again.
void strike(InputContext& c, int degree) {
  const auto& s = c.app_state.settings();
  const bool repeats = s.play_trigger == PlayTrigger::kRepeat;
  const bool goes_round = repeats && c.engine.plays_pattern();
  c.nav.repeat_next_ms = repeats && !goes_round ? c.t + s.note_length_ms : 0;
  c.engine.trigger_step(static_cast<size_t>(degree - 1), play_trigger_sustains(s.play_trigger) || goes_round
                            ? engine::TriggerMode::kHeld : engine::TriggerMode::kOneShot);
}

// The joystick screen shows what is latched and what ends it. Everywhere else
// the instrument would seem to play by itself, so it is named, with the one
// way to stop it that works from any screen.
void toast_latched(InputContext& c) {
  char title[24];
  std::snprintf(title, sizeof(title), "%.12s latched", kPresets[static_cast<size_t>(c.app_state.config().active_preset)].name);
  toast(c, title, "Hold * to stop");
}

// Something that plays in time has been started, and no beat is arriving for
// it: the clock is on External with nobody sending, or the master is stopped.
bool waits_for_clock(const InputContext& c, UiState& u) {
  constexpr uint32_t kRestartMs = 150;  // a master that starts over pauses for a tick
  auto& e = c.engine;
  const auto beat = e.midi_clock().timeline();
  if (!beat.external || beat.running) u.beat_seen_ms = c.t;
  if (c.t - u.beat_seen_ms < kRestartMs) return false;
  return (e.held_active() && (e.held_is_arp() || e.held_is_strum_rhythm())) || e.pulse_active() || e.solo_active();
}

// Changes made with the keys and the knob act on the chord being held, not
// only on the next one: it is struck again as it would sound now. A pulse
// picks the change up on its next hit by itself, a repeating chord on its next
// strike.
void revoice_held(InputContext& c) {
  const auto trigger = c.app_state.settings().play_trigger;
  if (!c.nav.holding || c.nav.active_degree < 1 || c.engine.pulse_active() || trigger == PlayTrigger::kShot) return;
  if (trigger == PlayTrigger::kRepeat && !c.engine.plays_pattern() && c.nav.repeat_next_ms != 0) return;
  strike(c, c.nav.active_degree);
}

// Settings the engine only reads when a chord starts.
bool reshapes_chord(P id) {
  switch (id) {
    case P::Key: case P::Scale: case P::Voicing: case P::Articulation:
    case P::ArpPattern: case P::ArpOctaves: case P::StrumRhythm:
    case P::ChordChannel: return true;  // which silences the old channel
    default: return false;
  }
}

// A commit can add or drop menu rows. Keeps the list position on the selected
// row, or on its neighbour if the row itself is gone.
void follow_selection(const InputContext& c, UiState& u) {
  if (u.navigation_mode == contract::NavigationMode::Play) return;
  const auto& config = c.app_state.config();
  size_t n = 0; const auto* d = parameters::all(n); uint8_t params = 0;
  P nearest = P::Invalid;
  for (size_t i = 0; i < n; ++i) {
    if (!parameters::visible(config, d[i].id, u.parameter_filter)) continue;
    if (d[i].id == u.selected_parameter) { u.select_cursor = params; return; }
    if (params <= u.select_cursor) nearest = d[i].id;
    ++params;
  }
  if (u.selected_action != contract::ConfirmationAction::None) {
    for (uint8_t i = 0; i < action_count(u); ++i)
      if (action_at(u, i) == u.selected_action) u.select_cursor = static_cast<uint8_t>(params + i);
    return;
  }
  if (!params) return;
  u.select_cursor = std::min<uint8_t>(u.select_cursor, static_cast<uint8_t>(params - 1));
  u.selected_parameter = nearest;
  u.navigation_mode = contract::NavigationMode::Select;
}

void mutate(InputContext& c, UiState& u, int32_t delta) {
  auto value = cfg(c);
  const auto id = u.selected_parameter;
  const auto preset = value.active_preset;
  const auto before = parameters::read(value, id).value;
  const bool listed = parameters::visible(value, id, u.parameter_filter);
  if (!parameters::mutate(value, id, delta)) return;
  // Turning on against an end stop is not a change worth a flash write.
  if (parameters::read(value, id).value == before) return;
  if (!commit_config(c, value)) return;
  // The encoder always starts on Recipe: a new preset's one-param slot (if
  // any) is a different ParamId than the previous preset's, so land back on
  // Recipe rather than keep pointing at a now-unrelated parameter.
  if (value.active_preset != preset) u.joystick_cursor = 0;
  u.latch_shown = latch_running(c);  // a preset change ends latches; its own toast says enough
  if (reshapes_chord(id)) revoice_held(c);
  if (u.navigation_mode == contract::NavigationMode::Play) toast_edit(c, id);
  else {
    u.announce_save = true;
    if (listed) follow_selection(c, u);
  }
}

// A quick turn covers a wide range in a few clicks; a slow one stays exact.
int32_t turn_amount(const InputContext& c, UiState& u, P id, int8_t delta) {
  const int8_t dir = delta > 0 ? 1 : -1;
  if (u.turn_parameter != id || u.turn_dir != dir) u.turn_factor = 1;
  // Clicks that arrive in one main-loop pass share a timestamp: they belong to
  // the same movement and keep its speed.
  else if (c.t != u.turn_ms) u.turn_factor = parameters::turn_factor(id, c.t - u.turn_ms);
  u.turn_ms = c.t; u.turn_dir = dir; u.turn_parameter = id;
  return delta * u.turn_factor;
}

// -- PLAY-screen cursor ------------------------------------------------------
//
// Rotary push and CON tap step the cursor forward through the values printed
// on the screen; BAK steps back; rotating edits the selected value live.
// Two independent, sticky cursors - switching the CHORD/JOY lane with
// `0` never disturbs the other one's position (UiState::play_cursor,
// UiState::joystick_cursor).

// Stable encoder order for the play screen's focused-setting footer. The
// cursor passes over the ones without effect right now (parameters::applies).
// Octave and inversion remain dedicated performance shortcuts.
uint8_t play_cursor_ids(P* out) {
  uint8_t n = 0;
  out[n++] = P::Voicing;
  out[n++] = P::VoiceLeading;
  out[n++] = P::Roll;
  out[n++] = P::Velocity;
  out[n++] = P::PlayTrigger;
  out[n++] = P::Duration;
  out[n++] = P::ChordChannel;
  out[n++] = P::Articulation;
  out[n++] = P::Scale;
  out[n++] = P::Key;
  return n;
}

// The slot in play_cursor_ids() the cursor rests on. Its own slot can lose its
// effect without the cursor moving (Duration, once Trigger is on Hold); the
// next one stands in until it matters again.
uint8_t play_cursor_slot(const contract::Config& config, const UiState& u) {
  P ids[10];
  const uint8_t n = play_cursor_ids(ids);
  uint8_t slot = std::min<uint8_t>(u.play_cursor, static_cast<uint8_t>(n - 1));
  for (uint8_t i = 0; i < n && !parameters::applies(config, ids[slot]); ++i)
    slot = static_cast<uint8_t>((slot + 1) % n);
  return slot;
}

// The active preset's push-reachable parameter, if it has one that matters now.
bool joystick_second_param(const contract::Config& config, P& out) {
  return joystick_push_param(config.active_preset, out) && parameters::applies(config, out);
}

// The ParamId the PLAY-mode cursor currently points to - what rotating
// edits and what the renderer knocks out. On a joystick screen this is
// Recipe or, once joystick_cursor has stepped past it, the active preset's
// one push-reachable parameter (joystick_push_param()); reaching that
// second slot at all requires the preset to actually have one, so
// joystick_cursor otherwise stays pinned at Recipe.
P current_cursor_param(const InputContext& c, const UiState& u) {
  if (u.joystick_mode) {
    P one;
    if (u.joystick_cursor != 0 && joystick_second_param(cfg(c), one)) return one;
    return P::JoystickRecipe;
  }
  P ids[10];
  play_cursor_ids(ids);
  return ids[play_cursor_slot(cfg(c), u)];
}

// Steps the active cursor by +1/-1, wrapping at both ends (BAK on the first
// token wraps to the last, matching the forward wrap). No long-press
// semantics: CON hold reaches this the same as CON tap (encoder_long_click
// already aliases encoder_click).
void cursor_step(InputContext& c, UiState& u, int8_t dir) {
  if (u.joystick_mode) {
    P one;
    const uint8_t n = joystick_second_param(cfg(c), one) ? 2 : 1;
    u.joystick_cursor = static_cast<uint8_t>((static_cast<int>(u.joystick_cursor) + dir + n) % n);
    return;
  }
  P ids[10];
  const uint8_t n = play_cursor_ids(ids);
  const auto config = cfg(c);
  uint8_t slot = play_cursor_slot(config, u);
  for (uint8_t i = 0; i < n; ++i) {
    slot = static_cast<uint8_t>((slot + dir + n) % n);
    if (parameters::applies(config, ids[slot])) break;
  }
  u.play_cursor = slot;
}

// Play -> Select entry. button_menu() (`#`) is the only door, since a push
// in PLAY steps the cursor instead (see encoder_click() below).
void enter_select_from_play(InputContext& c, UiState& u) {
  u.parameter_filter = u.joystick_mode ? contract::ParameterFilter::Joystick : contract::ParameterFilter::Chord;
  u.navigation_mode = contract::NavigationMode::Select; u.select_cursor = 0; first(c, u);
}

int degree(uint8_t i) { static constexpr int k[16] = {1,2,3,-1,4,5,6,-1,7,-1,-1,-1,-1,-1,-1,-1}; return i < 16 ? k[i] : -1; }

const char* chord_quality_name(const std::string& quality) {
  if (quality == "maj") return "Major";
  if (quality == "min") return "Minor";
  if (quality == "maj7") return "Major 7";
  if (quality == "min7") return "Minor 7";
  if (quality == "dom7") return "Dominant 7";
  if (quality == "min-maj7") return "Minor-major 7";
  if (quality == "dim") return "Diminished";
  if (quality == "half-dim7") return "Half-dim 7";
  if (quality == "aug") return "Augmented";
  if (quality == "sus2") return "Sus 2";
  if (quality == "sus4") return "Sus 4";
  return quality.c_str();
}

const char* chord_quality_symbol(const std::string& quality) {
  if (quality == "maj") return "";
  if (quality == "min") return "m";
  if (quality == "min7") return "m7";
  if (quality == "min9") return "m9";
  if (quality == "min11") return "m11";
  if (quality == "min6") return "m6";
  if (quality == "maj6") return "6";
  if (quality == "dom7") return "7";
  if (quality == "dom9") return "9";
  if (quality == "dom13") return "13";
  if (quality == "half-dim7") return "m7b5";
  if (quality == "min-maj7") return "mMaj7";
  return quality.c_str();
}

// Compact, unambiguous chord symbols for the numbered keypad cells.
// Uppercase M retains the distinction between major and dominant extensions.
const char* pad_quality_symbol(const std::string& quality) {
  if (quality == "maj7") return "M7";
  if (quality == "maj9") return "M9";
  if (quality == "maj13") return "M13";
  if (quality == "min-maj7") return "mM7";
  if (quality == "dim") return "o";
  if (quality == "dim7") return "o7";
  if (quality == "aug") return "+";
  return chord_quality_symbol(quality);
}

void roman_chord_symbol(uint8_t degree, const std::string& quality,
                        char* out, size_t out_size) {
  engine::roman_symbol(degree, quality, out, out_size);
  const char* suffix = "";
  if (quality == "maj7" || quality == "min7" || quality == "min-maj7") suffix = "7";
  else if (quality == "dom7") suffix = "7";
  else if (quality == "half-dim7" || quality == "dim7") suffix = "7";
  else if (quality == "maj9" || quality == "min9" || quality == "dom9") suffix = "9";
  else if (quality == "min11") suffix = "11";
  else if (quality == "maj13" || quality == "dom13") suffix = "13";
  else if (quality == "maj6" || quality == "min6") suffix = "6";
  const size_t used = std::strlen(out);
  if (used < out_size) std::snprintf(out + used, out_size - used, "%s", suffix);
}

const char* joystick_direction_name(int8_t direction) {
  static constexpr const char* kDirections[] = {
      "RIGHT", "UP-R", "UP", "UP-L",
      "LEFT", "DOWN-L", "DOWN", "DOWN-R"};
  return direction >= 0 && direction < 8 ? kDirections[direction] : "CENTER";
}

const char* inversion_name(const engine::ChordModifier& modifier) {
  if (modifier.voice_leads()) return "AUTO";
  static constexpr const char* kNames[] = {"ROOT", "1ST", "2ND", "3RD", "4TH", "5TH"};
  return kNames[modifier.manual_inversion() ? std::min<uint8_t>(modifier.inversion_override(), 5) : 0];
}

// Keys 8/9 step the inversion by hand. A chord has as many inversions as it
// has notes, so the steps wrap at the sounding chord's size (3 for a triad,
// up to 6 for a 13th). With voice leading on there is one more stop, AUTO,
// which hands the choice back to the engine:
//   AUTO -> ROOT -> 1ST -> 2ND -> AUTO     (voice leading Smooth/Common)
//           ROOT -> 1ST -> 2ND -> ROOT     (voice leading Off)
void change_inversion(InputContext& c, int8_t delta) {
  auto& modifier = c.engine.modifier();
  int count = 3;
  const auto& steps = c.engine.progression().steps();
  if (c.nav.active_degree >= 1 && static_cast<size_t>(c.nav.active_degree) <= steps.size()) {
    const auto step = modifier.apply(steps[static_cast<size_t>(c.nav.active_degree - 1)]);
    const auto notes = engine::progression_step_chord_notes(c.app_state.settings(), c.engine, step);
    count = std::clamp(static_cast<int>(notes.size()), 3, 6);
  }
  const bool has_auto = modifier.voice_leading() != engine::VoiceLeading::kOff;
  // Position in the cycle: 0 is AUTO when it exists, then the inversions.
  const int offset = has_auto ? 1 : 0;
  const int total = count + offset;
  const int manual = modifier.manual_inversion() ? std::min<int>(modifier.inversion_override(), count - 1) : 0;
  const int current = modifier.voice_leads() ? 0 : manual + offset;
  const int next = ((current + delta) % total + total) % total;
  if (has_auto && next == 0) modifier.reset_inversion();
  else modifier.set_manual_inversion(static_cast<uint8_t>(next - offset));
  revoice_held(c);
  static constexpr const char* kNames[] = {"Root", "1st", "2nd", "3rd", "4th", "5th"};
  toast(c, "INVERSION", modifier.voice_leads() ? "Auto"
      : kNames[std::min<uint8_t>(modifier.inversion_override(), 5)]);
}

// The remembered previous chord moves with the octave, so voice leading
// continues in the new register instead of pulling the next chord back toward
// the old one.
void change_octave(InputContext& c, int8_t delta) {
  auto& modifier = c.engine.modifier();
  const int before = modifier.octave_shift();
  modifier.adjust_octave(delta);
  const int now = modifier.octave_shift();
  char value[16];
  std::snprintf(value, sizeof(value), now ? "%+d%s" : "%d%s", now, now == before ? " (limit)" : "");
  toast(c, "OCTAVE", value);
  if (now == before) return;
  c.engine.shift_prev_chord(static_cast<int8_t>((now - before) * 12));
  revoice_held(c);
}

void format_chord_notes(const app::Settings& settings, engine::Engine& engine_instance,
                        const engine::ProgressionStep& step, char* out, size_t out_len,
                        char* intervals, size_t intervals_len) {
  static constexpr const char* kPitchNames[] = {
      "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  if (!out || out_len == 0 || !intervals || intervals_len == 0) return;
  out[0] = '\0';
  const auto notes = engine::progression_step_chord_notes(settings, engine_instance, step);
  static constexpr const char* kIntervals[] = {"1", "b2", "2", "b3", "3", "4", "b5", "5", "b6", "6", "b7", "7"};
  bool present[12] = {};
  const int root = (engine::progression_step_root_offset(settings, step) % 12 + 12) % 12;
  for (uint8_t note : notes) present[(note % 12 - root + 12) % 12] = true;
  intervals[0] = '\0';
  for (uint8_t i = 0; i < 12; ++i) {
    if (!present[i]) continue;
    const size_t used = std::strlen(intervals);
    if (used + std::strlen(kIntervals[i]) + (used ? 1 : 0) + 1 > intervals_len) break;
    std::snprintf(intervals + used, intervals_len - used, "%s%s", used ? " " : "", kIntervals[i]);
  }
  bool seen[12] = {};
  for (uint8_t note : notes) {
    const uint8_t pitch = note % 12;
    if (seen[pitch]) continue;
    seen[pitch] = true;
    const size_t used = std::strlen(out);
    if (used + std::strlen(kPitchNames[pitch]) + (used ? 1 : 0) + 1 > out_len) break;
    std::snprintf(out + used, out_len - used, "%s%s", used ? " " : "", kPitchNames[pitch]);
  }
}

void change_key(InputContext& c, int semitones) {
  auto value = cfg(c);
  value.key = static_cast<uint8_t>(((value.key + semitones) % 12 + 12) % 12);
  if (!commit_config(c, value)) return;
  revoice_held(c);
  toast_key(c);
}

// -- The 0-layer -------------------------------------------------------------

// The tempo follows (or waits for) a clock from outside: BPM has no say.
bool tempo_is_external(const InputContext& c) {
  return c.engine.midi_clock().is_synced() ||
         c.app_state.config().clock_source == contract::ClockSource::External;
}

void tap_tempo(InputContext& c, UiState& u) {
  if (tempo_is_external(c)) { u.tap_count = 0; toast(c, "TEMPO", "Ext clock"); return; }
  if (u.tap_count && c.t - u.tap_ms[u.tap_count - 1] > kTapTimeoutMs) u.tap_count = 0;
  if (u.tap_count == u.tap_ms.size()) {
    std::copy(u.tap_ms.begin() + 1, u.tap_ms.end(), u.tap_ms.begin());
    --u.tap_count;
  }
  u.tap_ms[u.tap_count++] = c.t;
  const uint32_t span = c.t - u.tap_ms[0];
  if (!span) { toast(c, "TEMPO", "Tap again"); return; }
  const auto* bpm = parameters::find(P::Bpm);
  auto value = cfg(c);
  value.bpm = static_cast<float>(parameters::clamp(*bpm,
      static_cast<int32_t>(std::lround(60000.0 * (u.tap_count - 1) / span))));
  if (value.bpm == c.app_state.config().bpm || commit_config(c, value)) toast_tempo(c);
}

void turn_tempo(InputContext& c, UiState& u, int8_t delta) {
  if (tempo_is_external(c)) { toast(c, "TEMPO", "Ext clock"); return; }
  auto value = cfg(c);
  parameters::mutate(value, P::Bpm, turn_amount(c, u, P::Bpm, delta));
  if (value.bpm == c.app_state.config().bpm || commit_config(c, value)) toast_tempo(c);
}

void layer_key_down(InputContext& c, UiState& u, uint8_t index) {
  const auto preset = preset_for_key(index);
  if (preset == PresetId::kCount) {
    if (index == 15) tap_tempo(c, u);
    return;
  }
  auto value = cfg(c);
  // Picking the preset that is already active keeps the player's own tuning.
  if (value.active_preset != preset) {
    value.active_preset = preset;
    config::recall_preset(value.joy_families, preset);
    if (!commit_config(c, value)) return;
    u.joystick_cursor = 0;
    u.latch_shown = latch_running(c);
  }
  u.joystick_mode = true;
  toast_edit(c, P::JoystickRecipe);
}

// Leaving PLAY with 0 still down closes the layer; letting go of 0 later must
// not switch sides behind the player's back.
void close_layer(UiState& u) {
  if (!u.preset_layer) return;
  u.preset_layer = false;
  u.zero_used = true;
}

// Out of every menu, dialog and page, back to PLAY.
void leave_menus(UiState& u) {
  u.calibration_open = false; u.calibration_requested = false;
  u.navigation_mode = contract::NavigationMode::Play;
  u.confirmation_action = contract::ConfirmationAction::None;
  u.confirmation_selected = false;
  u.info_open = false;
  u.info_page = 0;
}

void panic_key(InputContext& c, UiState& u) {
  panic(c);
  leave_menus(u);
  close_layer(u);
  u.latch_shown = false;
  toast(c, "PANIC", "All notes off");
}

// Whether the player is making something sound right now.
bool performing(const InputContext& c) {
  return c.nav.holding || c.engine.held_active() || c.js.note_active_count != 0 || c.js.drone_active_mask != 0 ||
      (c.nav.chord_flash_until != 0 && static_cast<int32_t>(c.nav.chord_flash_until - c.t) > 0);
}

// Once per main-loop pass: what has to be noticed rather than pressed.
void service_feedback(InputContext& c, UiState& u) {
  if (performing(c) || c.engine.pulse_active() || c.engine.solo_active()) { u.last_played_ms = c.t; u.played = true; }
  if (c.nav.toast_until && static_cast<int32_t>(c.t - c.nav.toast_until) >= 0) {
    c.nav.toast_until = 0;
    c.nav.dirty = true;  // uncover the screen below
  }
  if (c.nav.chord_flash_until && c.engine.held_active() && !c.nav.holding)
    c.nav.chord_flash_until = c.t + 100;  // a Shot of a pattern lasts as long as it plays
  if (c.nav.chord_flash_until && static_cast<int32_t>(c.t - c.nav.chord_flash_until) >= 0) {
    c.nav.chord_flash_until = 0;
    c.nav.dirty = true;  // a one-shot chord stops being marked as sounding
  }
  const float tempo = c.engine.midi_clock().effective_bpm();
  if (std::fabs(tempo - u.followed_tempo) > 0.75f) u.followed_tempo = static_cast<uint16_t>(std::lround(tempo));
  if (const bool latched = latch_running(c); latched != u.latch_shown) {
    u.latch_shown = latched;
    if (!u.joystick_mode || u.navigation_mode != contract::NavigationMode::Play) {
      if (latched) toast_latched(c);
      else toast(c, kPresets[static_cast<size_t>(c.app_state.config().active_preset)].name, "Latch released");
    }
  }
  // Silence where a rhythm was asked for looks like a fault: say what is missing.
  const bool waiting = waits_for_clock(c, u);
  if (waiting && !u.clock_wait_shown) {
    if (c.engine.midi_clock().is_synced()) toast(c, "CLOCK STOPPED", "Waiting for Start");
    else toast(c, "NO CLOCK", "Waiting for sync");
  }
  u.clock_wait_shown = waiting;
  // Settings are written about a second after the last edit. That is announced
  // once per visit to the menus, back in PLAY, never over a performance; that
  // nothing can be written at all is worth interrupting for, once.
  const bool written = u.save_pending && !c.nav.settings_dirty;
  u.save_pending = c.nav.settings_dirty;
  if (written && u.storage_blocked) {
    u.announce_save = false;
    if (!u.save_warned) toast(c, "NOT SAVED", "See System menu");
    u.save_warned = true;
  } else if (u.announce_save && !c.nav.settings_dirty &&
             u.navigation_mode == contract::NavigationMode::Play) {
    u.announce_save = false;
    toast(c, "SETTINGS", "Saved");
  }
  // Something other than this menu's own encoder may have changed the Config.
  if (u.listed_revision != c.nav.settings_revision) {
    u.listed_revision = c.nav.settings_revision;
    if (u.navigation_mode == contract::NavigationMode::Select) follow_selection(c, u);
  }
}

void trigger(InputContext& c, int d) {
  auto& s = c.app_state.settings(); c.nav.active_degree = d; c.nav.holding = play_trigger_holds(s.play_trigger);
  if (s.play_trigger == PlayTrigger::kShot) c.nav.chord_flash_until = c.t + 600;
  joystick_before_chord(c, static_cast<size_t>(d - 1));
  strike(c, d);
  {
    const auto& jf = c.app_state.config().joy_families;
    const auto family = kPresets[static_cast<size_t>(c.app_state.config().active_preset)].family;
    if (family == JoyFamily::kChord && jf.chord.order == ChordOrder::kRanking)
      discover_rebuild_slots(c);
  }
  c.nav.dirty = true;
}
}

void panic(InputContext& c) {
  // Before the stick's effects: ending a pulse gives a held chord back.
  c.engine.release_held();
  joy_all_notes_off(c);
  joy_rest_controllers(c);
  c.engine.all_notes_off();
  c.nav.holding = false; c.nav.active_degree = -1; c.nav.repeat_next_ms = 0; c.nav.chord_flash_until = 0;
  c.engine.clear_prev_chord();  // voice leading starts afresh from the next chord
  const auto& s = c.app_state.settings(); for (uint8_t ch : {s.midi_channel, s.midi_channel_joy}) { c.router.control_change(ch, 123, 0); c.router.control_change(ch, 120, 0); } c.nav.dirty = true;
}

static void reset_to_defaults(InputContext& c, UiState& u) {
  panic(c);
  // Octave, inversion and any armed colour are performance state the stored
  // Config does not carry; a factory reset clears them too.
  c.engine.modifier().reset();
  u.storage_overwrite_requested = true;
  if (!commit_config(c, config::factory_defaults())) return;
  u.play_cursor = UiState{}.play_cursor;
  u.joystick_cursor = 0;
  u.latch_shown = false;
  u.announce_save = true;
  u.save_warned = false;
  toast(c, "DEFAULTS", "Restored");
}

void begin(UiState& u, InputContext& c) { u = UiState{}; first(c, u); c.nav.dirty = true; }

void encoder_turn(InputContext& c, UiState& u, int8_t delta) {
  if (u.calibration_open || !delta) return;
  if (u.preset_layer) { u.zero_used = true; turn_tempo(c, u, delta); return; }
  if (u.info_open) { c.nav.dirty = true; return; }
  if (u.confirmation_action != contract::ConfirmationAction::None) {
    u.confirmation_selected = delta > 0;
    c.nav.dirty = true;
    return;
  }
  if (u.navigation_mode == contract::NavigationMode::Select) {
    const uint8_t params = visible_count(cfg(c), u);
    const uint8_t n = static_cast<uint8_t>(params + action_count(u)); if (!n) return;
    u.select_cursor = static_cast<uint8_t>(std::clamp(static_cast<int>(u.select_cursor) + delta, 0, static_cast<int>(n) - 1));
    if (u.select_cursor < params) {
      visible_at(cfg(c), u, u.select_cursor, u.selected_parameter);
      u.selected_action = contract::ConfirmationAction::None;
    } else {
      u.selected_parameter = P::Invalid;
      u.selected_action = action_at(u, static_cast<uint8_t>(u.select_cursor - params));
    }
    c.nav.dirty = true; return;
  }
  if (u.navigation_mode == contract::NavigationMode::Play) {
    // Rotating edits whatever the PLAY cursor currently points to. The
    // cursor may have explored another row in SELECT without entering EDIT.
    const auto explored = u.selected_parameter;
    u.selected_parameter = current_cursor_param(c, u);
    mutate(c, u, turn_amount(c, u, u.selected_parameter, delta));
    u.selected_parameter = explored;
    return;
  }
  mutate(c, u, turn_amount(c, u, u.selected_parameter, delta));
}

void encoder_click(InputContext& c, UiState& u) {
  // The cursor is out of sight under the preset map; do not move it blindly.
  if (u.preset_layer) { u.zero_used = true; return; }
  if (u.calibration_open) {
    if (u.calibration_result == drivers::CalibrationResult::Saved) u.calibration_open = false;
    else if (u.calibration_result != drivers::CalibrationResult::Sampling) u.calibration_requested = true;
    c.nav.dirty = true;
    return;
  }
  if (u.info_open) {
    if (u.info_page == 0) u.info_page = 1;
    else { u.info_open = false; u.info_page = 0; }
    c.nav.dirty = true;
    return;
  }
  if (u.navigation_mode == contract::NavigationMode::Play) {
    // CON tap / rotary push steps the PLAY cursor forward; the full menu is
    // entered with `#` (button_menu()) only (see enter_select_from_play()).
    cursor_step(c, u, 1);
  }
  else if (u.navigation_mode == contract::NavigationMode::Select) {
    if (u.confirmation_action != contract::ConfirmationAction::None) {
      if (!u.confirmation_selected) { u.confirmation_action = contract::ConfirmationAction::None; c.nav.dirty = true; return; }
      if (u.confirmation_action == contract::ConfirmationAction::Panic) {
        panic(c);
        u.latch_shown = false;
        toast(c, "PANIC", "All notes off");
      }
      else if (u.confirmation_action == contract::ConfirmationAction::Reset) reset_to_defaults(c, u);
      else {
        // The next boot knows nothing of what the stick has bent or holds.
        panic(c);
        if (u.confirmation_action == contract::ConfirmationAction::Reboot) u.reboot_pending = true;
        else if (u.confirmation_action == contract::ConfirmationAction::Dfu) u.dfu_reboot_pending = true;
      }
      u.confirmation_action = contract::ConfirmationAction::None;
      u.confirmation_selected = false;
      c.nav.dirty = true;
      return;
    }
    if (u.selected_action == contract::ConfirmationAction::Calibrate) {
      panic(c);
      u.latch_shown = false;
      u.calibration_open = true;
      u.calibration_requested = false;
      u.calibration_result = drivers::CalibrationResult::Ready;
      u.calibration_progress = 0;
      c.nav.dirty = true;
      return;
    }
    if (u.selected_action == contract::ConfirmationAction::Info) {
      u.info_open = true;
      u.info_page = 0;
      c.nav.dirty = true;
      return;
    }
    if (u.selected_action != contract::ConfirmationAction::None) {
      u.confirmation_action = u.selected_action;
      u.confirmation_selected = false;
      c.nav.dirty = true;
      return;
    }
    const auto* d = parameters::find(u.selected_parameter);
    if (d && d->editable && !d->action) {
      // A row with two values flips in place; EDIT would only add two presses.
      if (d->max - d->min == 1) mutate(c, u, parameters::read(cfg(c), d->id).value == d->min ? 1 : -1);
      else u.navigation_mode = contract::NavigationMode::Edit;
    }
  } else u.navigation_mode = contract::NavigationMode::Select;
  c.nav.dirty = true;
}

// Confirm and rotary push share both short- and long-press behavior.
void encoder_long_click(InputContext& c, UiState& u) { encoder_click(c, u); }

// Shared back-navigation logic. `bak` distinguishes the physical BAK button
// (steps the PLAY cursor backward in Play) from the keypad `*` tap, which
// also calls into this path for its own, unrelated reason (the panic/back
// shortcut on the 4x4 grid) and must stay a true no-op in Play, so the two
// callers cannot share one behavior here.
void back_impl(InputContext& c, UiState& u, bool bak) {
  if (u.preset_layer) { u.zero_used = true; return; }
  if (u.calibration_open) {
    u.calibration_open = false; u.calibration_requested = false;
    c.nav.dirty = true;
    return;
  }
  if (u.info_open) {
    u.info_open = false;
    u.info_page = 0;
    c.nav.dirty = true;
    return;
  }
  if (u.confirmation_action != contract::ConfirmationAction::None) {
    u.confirmation_action = contract::ConfirmationAction::None;
    u.confirmation_selected = false;
  } else if (u.navigation_mode == contract::NavigationMode::Edit) {
    u.navigation_mode = contract::NavigationMode::Select;
  } else if (bak && u.navigation_mode == contract::NavigationMode::Play) {
    // BAK steps the PLAY cursor backward - the mirror of CON tap/rotary
    // push in encoder_click(). Wraps at the first token to the last,
    // matching the forward wrap.
    cursor_step(c, u, -1);
  } else {
    u.navigation_mode = contract::NavigationMode::Play;
  }
  c.nav.dirty = true;
}

void button_back(InputContext& c, UiState& u) { back_impl(c, u, false); }
void button_bak(InputContext& c, UiState& u) { back_impl(c, u, true); }

void button_menu(InputContext& c, UiState& u) {
  close_layer(u);
  if (u.navigation_mode == contract::NavigationMode::Play) enter_select_from_play(c, u);
  else leave_menus(u);
  c.nav.dirty = true;
}

void button_system(InputContext& c, UiState& u) {
  close_layer(u);
  leave_menus(u);
  u.navigation_mode = contract::NavigationMode::Select;
  u.parameter_filter = contract::ParameterFilter::System;
  u.select_cursor = 0;
  first(c, u);
  c.nav.dirty = true;
}

void keypad_zero(InputContext& c, UiState& u) {
  if (u.navigation_mode != contract::NavigationMode::Play) return;
  u.joystick_mode = !u.joystick_mode;
  if (!u.joystick_mode && latch_running(c)) toast_latched(c);
  c.nav.dirty = true;
}

void process_keypad_events(InputContext& c, UiState& u, const std::vector<drivers::KeypadEvent>& events) {
  using contract::NavigationMode;
  // Keys as stick: a compass round key 5, up where the 2 is. -1 is the centre.
  static constexpr int8_t joy[16] = {3,2,1,-2, 4,-1,0,-2, 5,6,7,-2, -2,-2,-2,-2};
  service_feedback(c, u);
  for (const auto& e : events) {
    const uint8_t i = e.index; const bool down = e.pressed;
    if (i >= 16) continue;
    const uint16_t bit = static_cast<uint16_t>(1u << i);
    if (!down && (u.layer_keys & bit)) { u.layer_keys &= static_cast<uint16_t>(~bit); continue; }
    if (i == 13) {
      if (down) {
        u.zero_down = true; u.zero_used = false; u.zero_pressed_ms = c.t;
        u.preset_layer = u.navigation_mode == NavigationMode::Play;
      } else {
        // Held for a look at the map and let go: nothing was asked for.
        const bool tap = u.preset_layer && !u.zero_used && c.t - u.zero_pressed_ms < kLongPressMs;
        u.zero_down = false; u.preset_layer = false;
        if (tap) keypad_zero(c, u);
      }
      c.nav.dirty = true;
      continue;
    }
    if (u.preset_layer && down) {
      u.zero_used = true;
      // One key at a time: a chord held under the layer plus 0 plus a preset
      // key can read as a fourth, phantom key on a matrix without diodes, and
      // a phantom `*` or `#` must not turn into a panic or a menu. Alone, `*`
      // still reaches panic.
      if (u.layer_keys != 0 || i != 12) {
        const bool alone = u.layer_keys == 0;
        u.layer_keys |= bit;
        if (alone) layer_key_down(c, u, i);
        continue;
      }
    }
    if (i == 12) {
      u.star_down = down;
      if (down) { u.star_pressed_ms = c.t; u.star_long_sent = false; }
      else if (!u.star_long_sent) {
        if (c.t - u.star_pressed_ms >= kLongPressMs) panic_key(c, u);
        else button_back(c, u);
      }
      continue;
    }
    if (i == 14) {
      u.hash_down = down;
      if (down) { u.hash_pressed_ms = c.t; u.hash_long_sent = false; }
      else if (!u.hash_long_sent) {
        if (c.t - u.hash_pressed_ms >= kLongPressMs) button_system(c, u);
        else button_menu(c, u);
      }
      continue;
    }
    // The instrument stays playable behind a menu, so an edit can be heard.
    // Only a question or a page that covers the screen takes the keys away;
    // releases always get through.
    const bool playable = !u.calibration_open && !u.info_open &&
                          u.confirmation_action == contract::ConfirmationAction::None;
    if (down && !playable) continue;
    if (c.app_state.config().joystick.keypad_as_joy && joy[i] != -2) {
      // Rolling from one direction to the next releases the first key last;
      // that must not recentre the second.
      if (down ? u.navigation_mode == NavigationMode::Play : joy[i] == c.js.keypad_dir)
        dispatch_keypad_joy_direction(c, down ? joy[i] : -1);
      // A chord started before the keys became a joystick still ends here.
      if (down || c.nav.active_degree != degree(i)) continue;
    }
    const int d = degree(i);
    if (!down) {
      // Asks what is held, not what Trigger says now: it may have been edited
      // while the key was down.
      if (d != -1 && c.nav.holding && c.nav.active_degree == d) {
        c.engine.release_held(); c.nav.holding = false; c.nav.repeat_next_ms = 0;
        c.nav.dirty = true;
      }
      continue;
    }
    if (i == 3 || i == 7) change_key(c, i == 3 ? ui::key_nav_step(c.nav.key_nav_mode) : -ui::key_nav_step(c.nav.key_nav_mode));
    else if (i == 11 || i == 15) change_octave(c, i == 11 ? 1 : -1);
    else if (i == 9 || i == 10) change_inversion(c, i == 9 ? -1 : 1);
    else if (d != -1) trigger(c, d);
  }
  // Poll even when there are no edges, so holds act before release.
  if (u.star_down && !u.star_long_sent && c.t - u.star_pressed_ms >= kLongPressMs) {
    u.star_long_sent = true;
    panic_key(c, u);
  }
  if (u.hash_down && !u.hash_long_sent && c.t - u.hash_pressed_ms >= kLongPressMs) {
    u.hash_long_sent = true;
    button_system(c, u);
  }
}

contract::UiModel model_snapshot(const InputContext& c, const UiState& u) {
  const auto value = cfg(c); contract::NavigationState n{}; n.mode = u.navigation_mode; n.filter = u.parameter_filter; n.parameter = u.navigation_mode == contract::NavigationMode::Play ? current_cursor_param(c, u) : u.selected_parameter;
  auto m = ui_model::project(value, n, c.app_state.usb_role_state().restart_required());
  m.performance_active = performing(c);
  m.resting = !m.performance_active && !c.engine.pulse_active() && !c.engine.solo_active() &&
      (!u.played || c.t - u.last_played_ms >= kRestingMs);
  m.joystick_mode = u.joystick_mode;
  m.storage_blocked = u.storage_blocked;
  m.info_open = u.info_open;
  m.info_page = u.info_page;
  m.settings_dirty = c.nav.settings_dirty;
  m.settings_revision = c.nav.settings_revision;
  std::snprintf(m.articulation_name, sizeof(m.articulation_name), "%s", value.articulation == contract::Articulation::Chord ? "Chord" : value.articulation == contract::Articulation::Strum ? "Strum" : "Arp");
  std::snprintf(m.active_chord_name, sizeof(m.active_chord_name), "%s", "--");
  std::snprintf(m.active_chord_symbol, sizeof(m.active_chord_symbol), "%s", "READY");
  m.active_chord_degree[0] = '\0';
  std::snprintf(m.active_chord_notes, sizeof(m.active_chord_notes), "%s", "READY");
  const auto& steps = c.engine.progression().steps();
  if (c.nav.active_degree >= 1 &&
      static_cast<size_t>(c.nav.active_degree) <= steps.size()) {
    const auto step = c.engine.modifier().apply(
        steps[static_cast<size_t>(c.nav.active_degree - 1)]);
    std::snprintf(m.active_chord_name, sizeof(m.active_chord_name), "%s %s",
                  engine::key_str_from_offset(
                      engine::progression_step_root_offset(c.app_state.settings(), step)),
                  chord_quality_name(step.chord_quality));
    std::snprintf(m.active_chord_symbol, sizeof(m.active_chord_symbol), "%s%s",
                  engine::key_str_from_offset(engine::progression_step_root_offset(c.app_state.settings(), step)),
                  chord_quality_symbol(step.chord_quality));
    char degree_symbol[12];
    roman_chord_symbol(step.scale_degree, step.chord_quality, degree_symbol, sizeof(degree_symbol));
    std::snprintf(m.active_chord_degree, sizeof(m.active_chord_degree), "%s%s",
                  step.transpose == -1 ? "b" : step.transpose == 1 ? "#" : "", degree_symbol);
    // Genre presets can put any harmonic degree on a numbered keypad slot.
    const uint8_t tension = engine::chord_tension(c.app_state.settings(), c.engine,
        step.scale_degree, step.chord_quality);
    const size_t degree_len = std::strlen(m.active_chord_degree);
    std::snprintf(m.active_chord_degree + degree_len, sizeof(m.active_chord_degree) - degree_len,
                  " T%u", tension);
    format_chord_notes(c.app_state.settings(), c.engine, step,
                       m.active_chord_notes, sizeof(m.active_chord_notes),
                       m.chord_intervals, sizeof(m.chord_intervals));
  }
  // Show only mapped chord slots, including the actual genre extensions.
  // Live joystick overrides affect the sounding chord, not these destinations.
  for (size_t i = 0; i < steps.size() && i < 7; ++i) {
    std::snprintf(m.pad_symbols[i], sizeof(m.pad_symbols[i]), "%s%s",
                  engine::key_str_from_offset(
                      engine::progression_step_root_offset(c.app_state.settings(), steps[i])),
                  pad_quality_symbol(steps[i].chord_quality));
  }
  const int octave = c.engine.modifier().octave_shift();
  if (octave == 0) std::snprintf(m.octave_name, sizeof(m.octave_name), "%s", "NORMAL");
  else std::snprintf(m.octave_name, sizeof(m.octave_name), "%s %d",
                     octave > 0 ? "UP" : "DOWN", octave > 0 ? octave : -octave);
  std::snprintf(m.inversion_name, sizeof(m.inversion_name), "%s",
                inversion_name(c.engine.modifier()));
  // Compact form for the register readout: R/1/2... by hand, or "A" plus the
  // inversion voice leading chose for the chord that is sounding.
  static constexpr char kInversionCodes[] = {'R', '1', '2', '3', '4', '5'};
  const auto& modifier = c.engine.modifier();
  if (!modifier.voice_leads())
    std::snprintf(m.inversion_code, sizeof(m.inversion_code), "%c",
                  kInversionCodes[modifier.manual_inversion() ? std::min<uint8_t>(modifier.inversion_override(), 5) : 0]);
  else if (c.nav.active_degree >= 1)
    std::snprintf(m.inversion_code, sizeof(m.inversion_code), "A%c",
                  kInversionCodes[std::min<uint8_t>(c.engine.sounding_inversion(), 5)]);
  else
    std::snprintf(m.inversion_code, sizeof(m.inversion_code), "A");
  const auto pi = static_cast<size_t>(value.active_preset);
  std::snprintf(m.joystick_legend, sizeof(m.joystick_legend), "JOY %s",
                pi < static_cast<size_t>(PresetId::kCount) ? kPresets[pi].name : "Unknown");
  const int8_t joy_direction = c.js.physical_dir >= 0 ? c.js.physical_dir : c.js.keypad_dir;
  std::snprintf(m.joystick_status, sizeof(m.joystick_status), "%s",
                joystick_direction_name(joy_direction));
  m.preset_layer = u.preset_layer;
  m.toast.active = c.nav.toast_until != 0 && static_cast<int32_t>(c.nav.toast_until - c.t) > 0;
  std::snprintf(m.toast.title, sizeof(m.toast.title), "%s", c.nav.toast_title);
  std::snprintf(m.toast.value, sizeof(m.toast.value), "%s", c.nav.toast_text);
  auto notes = c.engine.active_notes();
  std::sort(notes.begin(), notes.end());
  for (uint8_t note : notes) {
    if (m.sounding_count == m.sounding_notes.size()) break;
    if (m.sounding_count && m.sounding_notes[m.sounding_count - 1] == note) continue;
    m.sounding_notes[m.sounding_count++] = note;
  }
  const auto clock = c.engine.midi_clock().snapshot();
  m.tempo = clock.locked && u.followed_tempo ? u.followed_tempo
          : static_cast<uint16_t>(std::lround(c.engine.midi_clock().effective_bpm()));
  m.clock_external = tempo_is_external(c);
  m.beat = static_cast<uint8_t>(clock.position / 24 % 4);
  m.beat_tick = static_cast<uint8_t>(clock.position % 24);
  if (u.navigation_mode == contract::NavigationMode::Edit) {
    const auto read = parameters::read(value, u.selected_parameter);
    m.feedback.active = read.applicable;
    m.feedback.parameter = u.selected_parameter;
    m.feedback.value = read.value;
    m.feedback.until = c.t + 750;
  }
  size_t count = 0; const auto* d = parameters::all(count); if (u.navigation_mode == contract::NavigationMode::Select ||
      (u.navigation_mode == contract::NavigationMode::Edit && u.parameter_filter == contract::ParameterFilter::System)) {
    for (size_t i = 0; i < count && m.row_count < m.rows.size(); ++i) if (parameters::visible(value, d[i].id, u.parameter_filter)) { auto& r = m.rows[m.row_count++]; r.parameter = d[i].id; r.selected = r.parameter == u.selected_parameter; r.editable = d[i].editable; parameters::format(value, r.parameter, r.label, sizeof(r.label), r.value, sizeof(r.value)); }
    if (u.parameter_filter == contract::ParameterFilter::System) {
      if (m.row_count < m.rows.size()) {
        auto& r = m.rows[m.row_count++]; r.action = contract::ConfirmationAction::Panic; r.selected = u.selected_action == r.action; r.editable = false;
        std::snprintf(r.label, sizeof(r.label), "%s", "Panic"); std::snprintf(r.value, sizeof(r.value), "%s", "all notes off");
      }
      if (m.row_count < m.rows.size()) {
        auto& r = m.rows[m.row_count++]; r.action = contract::ConfirmationAction::Reset; r.selected = u.selected_action == r.action; r.editable = false;
        std::snprintf(r.label, sizeof(r.label), "%s", "Reset"); std::snprintf(r.value, sizeof(r.value), "%s", "defaults");
      }
      if (m.row_count < m.rows.size()) {
        auto& r = m.rows[m.row_count++]; r.action = contract::ConfirmationAction::Reboot; r.selected = u.selected_action == r.action; r.editable = false;
        std::snprintf(r.label, sizeof(r.label), "%s", "Reboot"); std::snprintf(r.value, sizeof(r.value), "%s", "restart");
      }
      if (m.row_count < m.rows.size()) {
        auto& r = m.rows[m.row_count++]; r.action = contract::ConfirmationAction::Dfu; r.selected = u.selected_action == r.action; r.editable = false;
        std::snprintf(r.label, sizeof(r.label), "%s", "DFU"); std::snprintf(r.value, sizeof(r.value), "%s", "reboot");
      }
      if (m.row_count < m.rows.size()) {
        auto& r = m.rows[m.row_count++]; r.action = contract::ConfirmationAction::Info; r.selected = u.selected_action == r.action; r.editable = false;
        std::snprintf(r.label, sizeof(r.label), "%s", "Info"); std::snprintf(r.value, sizeof(r.value), "%s", "about");
      }
      if (m.row_count < m.rows.size()) {
        auto& r = m.rows[m.row_count++]; r.action = contract::ConfirmationAction::Calibrate;
        r.selected = u.selected_action == r.action; r.editable = false;
        std::snprintf(r.label, sizeof(r.label), "%s", "Calibrate joy");
        std::snprintf(r.value, sizeof(r.value), "%s", "center");
      }
    }
  }
  m.confirmation.action = u.confirmation_action;
  m.confirmation.selected = u.confirmation_selected;
  // The port has one role until the next restart; what counts is who is on it.
  m.usb = c.app_state.usb_role_state().applied() == midi::UsbRole::Host ? u.usb_host : link_status(c.usb);
  m.ble = link_status(c.ble);
  return m;
}
}  // namespace app::prod
