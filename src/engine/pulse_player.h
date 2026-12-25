#pragma once

#include <cstddef>
#include <cstdint>

namespace engine {

// Rhythms the Pulse preset re-attacks a chord with, one per stick direction.
// Positions are clock ticks (24 per quarter note) inside `length` ticks.
struct PulseHit { uint8_t tick; uint8_t accent; };  // accent: % of the velocity
struct PulsePattern {
  const char* name;       // at most 6 characters, shown on the compass
  uint8_t length;         // ticks: 24, 48, 72 or 96
  uint8_t gate;           // ticks each hit rings, before the next one cuts it
  uint8_t num_hits;
  PulseHit hits[16];
};

// Indexed by stick direction, 0 = E, counter-clockwise to 7 = SE.
constexpr uint8_t kPulsePatternCount = 8;
const PulsePattern& pulse_pattern(uint8_t direction);

}  // namespace engine
