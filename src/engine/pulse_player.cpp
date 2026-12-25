#include "engine/pulse_player.h"

namespace engine {
namespace {
// Clockwise from the top the pulse gets faster, then turns syncopated.
constexpr PulsePattern kPatterns[kPulsePatternCount] = {
    /* E  */ {"1/8T", 24, 6, 3, {{0, 100}, {8, 72}, {16, 80}}},
    /* NE */ {"1/8", 24, 9, 2, {{0, 100}, {12, 78}}},
    /* N  */ {"1/4", 24, 18, 1, {{0, 100}}},
    /* NW */ {"Clave", 96, 9, 5, {{0, 100}, {18, 88}, {36, 94}, {60, 86}, {72, 94}}},
    /* W  */ {"1/8.", 72, 12, 4, {{0, 100}, {18, 84}, {36, 92}, {54, 84}}},
    /* SW */ {"3-3-2", 48, 10, 3, {{0, 100}, {18, 88}, {36, 94}}},
    /* S  */ {"Skank", 24, 6, 1, {{12, 100}}},
    /* SE */ {"1/16", 24, 4, 4, {{0, 100}, {6, 66}, {12, 82}, {18, 66}}},
};
}  // namespace

const PulsePattern& pulse_pattern(uint8_t direction) { return kPatterns[direction % kPulsePatternCount]; }

}  // namespace engine
