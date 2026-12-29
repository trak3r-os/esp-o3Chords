#pragma once

#include "app/input_context.h"
#include "app/input_joystick.h"

#include <array>
#include <cstdint>

// The presets that move the music by themselves, on top of the engine's live
// half (engine_live.cpp): Harp plucks strings, Morph transforms the held chord,
// Pulse re-attacks it in rhythm, Solo improvises over it.
//
// Morph, Pulse and Solo are level-triggered: service() compares, on every
// pass, what the stick and the latch ask for with what is running, and only
// tells the engine about differences. Nothing depends on having seen every
// edge, so nothing can stay on after its reason is gone.
namespace app::live {

// -- Stick readings shared with the other families (input_joystick.cpp) -------

// Position in -1..1 after Invert/Rotation, up and right positive.
void stick_position(const InputContext& ctx, float& x, float& y);
// Distance from the centre, 0..1.
float stick_deflection(const InputContext& ctx);
// Loudness of a note the stick strikes, from how far and how fast it moved.
uint8_t strike_velocity(const InputContext& ctx, uint8_t curve);
// How hard a movement at `speed` (axis units per ms) is, 0..1.
float strike_strength(float speed);
// The MIDI channel the Channel row stands for.
uint8_t notes_channel_for(const InputContext& ctx, NoteChannel channel);
// The eight notes a NOTES source lays out (see handle_notes()).
std::array<uint8_t, 8> notes_for_source(InputContext& ctx, NoteSource src, int base_octave);

// -- Harmony the live presets play over ----------------------------------------

// The chord under the player's hand: the one held or last played, else I.
size_t current_step(const InputContext& ctx);

// The scale lines are drawn from, and the one chord colours stay close to.
const char* melody_scale(const InputContext& ctx);
const char* harmony_scale(const InputContext& ctx);

struct HarpStrings {
  std::array<uint8_t, HarpState::kStrings> notes{};
  uint8_t count = 0;
};
// Strings low to high: the source's notes, octave after octave, in a register
// that stays put when the chord changes.
HarpStrings harp_strings(InputContext& ctx, const NotesParams& p);
engine::SoloHarmony solo_harmony(InputContext& ctx);

// -- Gestures --------------------------------------------------------------------

// Harp, once per pass with the analog stick.
void harp_sweep(InputContext& ctx, const NotesParams& p);
// Harp from the keypad: up, middle and down stand for three stick heights.
void harp_key(InputContext& ctx, const NotesParams& p, int8_t dir);

// A direction change on either source; `prev` is what that source showed
// before. Only the latches care about edges.
void direction_changed(InputContext& ctx, int8_t dir, int8_t prev);
// Every pass, after the directions are up to date.
void service(InputContext& ctx);
// The direction in force for Morph and Pulse, pushed or latched; -1 for none.
int8_t direction_in_force(const InputContext& ctx);

// About to strike the chord of `step_index` from the keypad: a morph in force
// must be the right one for that chord from its first note.
void before_chord(InputContext& ctx, size_t step_index);

// Ends everything above, latches included. A stick still pushed has to return
// to the centre before it acts again.
void stop(InputContext& ctx);
// The external clock stopped: Pulse and Solo end with it, a latched Morph (no
// rhythm of its own) stays.
void clock_stopped(InputContext& ctx);

// Fills the live presets' part of the screen projection.
void preview(InputContext& ctx, JoystickPreview& out);

}  // namespace app::live
