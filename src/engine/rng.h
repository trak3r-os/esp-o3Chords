#pragma once

#include <cstdint>

namespace engine {

// Small xorshift generator. rand() starts from the same state on every boot,
// so "random" arpeggios came out identical; this one is seeded from the
// hardware generator when the engine starts.
class Rng {
 public:
  void seed(uint32_t value) { state_ = value ? value : 0x9E3779B9u; }
  uint32_t next() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return state_;
  }
  uint32_t below(uint32_t limit) { return limit ? next() % limit : 0; }

 private:
  uint32_t state_ = 0x9E3779B9u;
};

}  // namespace engine
