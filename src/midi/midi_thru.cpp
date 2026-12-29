#include "midi/midi_thru.h"

namespace midi {

void MidiThru::message(uint8_t status, uint8_t data1, uint8_t data2) {
  const uint8_t channel = status & 0x0F;
  const uint16_t channel_bit = static_cast<uint16_t>(1u << channel);
  if ((data1 | data2) & 0x80) return;  // not a channel message at all
  uint32_t& held = held_[channel][data1 >> 5];
  const uint32_t note_bit = 1u << (data1 & 31);
  const auto keep = [channel_bit](uint16_t& set, bool on) {
    set = static_cast<uint16_t>(on ? set | channel_bit : set & ~channel_bit);
  };
  switch (status >> 4) {
    case 0x9:
      if (data2 > 0) {
        held |= note_bit;
        router_.forward_note_on(source_, channel, data1, data2);
        break;
      }
      [[fallthrough]];  // velocity 0 is a release
    case 0x8:
      held &= ~note_bit;
      router_.forward_note_off(source_, channel, data1, (status >> 4) == 0x8 ? data2 : 0);
      break;
    case 0xB:
      if (data1 == 64) keep(sustained_, data2 >= 64);
      router_.forward_control_change(source_, channel, data1, data2);
      break;
    case 0xE: {
      const int bend = ((data2 << 7) | data1) - 8192;
      keep(bent_, bend != 0);
      router_.forward_pitch_bend(source_, channel, static_cast<int16_t>(bend));
      break;
    }
    default: break;
  }
}

void MidiThru::source_gone() {
  for (uint8_t channel = 0; channel < 16; ++channel) {
    for (uint8_t word = 0; word < 4; ++word) {
      for (uint8_t bit = 0; bit < 32; ++bit)
        if (held_[channel][word] & (1u << bit))
          router_.forward_note_off(source_, channel, static_cast<uint8_t>(word * 32 + bit), 0);
      held_[channel][word] = 0;
    }
    if (sustained_ & (1u << channel)) router_.forward_control_change(source_, channel, 64, 0);
    if (bent_ & (1u << channel)) router_.forward_pitch_bend(source_, channel, 0);
  }
  sustained_ = bent_ = 0;
}

}  // namespace midi
