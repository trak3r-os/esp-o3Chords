#pragma once

#include "midi/router.h"

#include <cstdint>

namespace midi {

// Passes on what an instrument plugged into the USB host port plays, and
// remembers what it left sounding so that pulling the cable with keys down
// does not leave those notes ringing elsewhere.
class MidiThru {
 public:
  MidiThru(Router& router, TransportSink* source) : router_(router), source_(source) {}
  void message(uint8_t status, uint8_t data1, uint8_t data2);
  void source_gone();

 private:
  Router& router_;
  TransportSink* source_;
  uint32_t held_[16][4] = {};
  uint16_t sustained_ = 0;  // channels with the pedal down
  uint16_t bent_ = 0;       // channels away from the centre
};

}  // namespace midi
