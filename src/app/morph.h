#pragma once

#include "app/state.h"
#include "engine/engine.h"

#include <cstddef>
#include <cstdint>

// What the chord presets make of a chord: Morph's eight directions and the
// order Discover puts a palette in.
//
// Morph's outcome
// depends on the chord and on where it sits in the scale: "up" adds the
// seventh the scale has there, so it is maj7 on I and a dominant 7 on V.
namespace app::harmony {

// The chord-library quality that pushing towards `direction` (0 = E,
// counter-clockwise to 7 = SE) gives the chord written as `step`:
//   N  the seventh          S  major <-> minor
//   NE the ninth            SW diminished
//   E  sus4                 W  the sixth
//   SE sus2                 NW add9 (minor chords: the eleventh)
// Where that would clash with the scale, the nearest relative that does not.
// `scale` is the scale to stay close to; nullptr for the engine's own.
const char* morph_quality(const Settings& s, engine::Engine& engine,
                          const engine::ProgressionStep& step, uint8_t direction, const char* scale = nullptr);

// How tense `quality` sounds in place of the chord written as `step`: 0 for
// what the ear expects there, more the further it leads away. Discover sorts
// its palette by it.
uint8_t quality_tension(const Settings& s, engine::Engine& engine, const engine::ProgressionStep& step,
                        const char* quality, const char* scale = nullptr);

// A quality in at most five characters, for a compass cell ("maj7", "m7b5").
const char* quality_label(const char* quality);

// A chord symbol, e.g. "F#m7b5". At most seven characters.
void chord_label(const Settings& s, const engine::ProgressionStep& step,
                 const char* quality, char* out, size_t out_len);

}  // namespace app::harmony
