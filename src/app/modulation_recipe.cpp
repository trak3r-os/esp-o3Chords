#include "app/modulation_recipe.h"

#include <algorithm>
#include <cmath>

namespace app::modulation {

CcPair cc_pair_for_preset(uint8_t preset, uint8_t custom_x, uint8_t custom_y) {
  constexpr CcPair kPresets[] = {
      {0, 0}, {1, 11}, {74, 71}, {10, 7}, {91, 93}};
  return (preset > 0 && preset < 5) ? kPresets[preset] : CcPair{custom_x, custom_y};
}

int16_t deadzone_units(uint8_t percent) {
  return static_cast<int16_t>(std::min<int32_t>(percent, kMaxDeadzonePercent) * kAxisFullScale / 100);
}

int16_t apply_deadzone(int16_t value, int16_t deadzone) {
  const int32_t dz = std::clamp<int32_t>(deadzone, 0, kAxisFullScale - 1);
  const int32_t magnitude = std::min<int32_t>(std::abs(static_cast<int32_t>(value)), kAxisFullScale);
  if (magnitude <= dz) return 0;
  const int32_t scaled = (magnitude - dz) * kAxisFullScale / (kAxisFullScale - dz);
  return static_cast<int16_t>(value < 0 ? -scaled : scaled);
}

int16_t apply_curve(int16_t value, Curve curve) {
  if (curve == Curve::Linear) return value;
  const float travel = std::min(1.0f, std::abs(static_cast<float>(value)) / kAxisFullScale);
  const float shaped = curve == Curve::Exponential ? travel * travel : std::sqrt(travel);
  return static_cast<int16_t>(std::lround(std::copysign(shaped * kAxisFullScale, static_cast<float>(value))));
}

uint8_t axis_to_cc(int16_t value, int16_t deadzone, Curve curve) {
  const int16_t centered = apply_curve(apply_deadzone(value, deadzone), curve);
  const float normalized = (static_cast<float>(centered) + kAxisFullScale) / (2.0f * kAxisFullScale);
  return static_cast<uint8_t>(std::clamp(normalized, 0.0f, 1.0f) * 127.0f);
}

int16_t axis_to_bend(int16_t value, int16_t deadzone, Curve curve) {
  const int32_t centered = apply_curve(apply_deadzone(value, deadzone), curve);
  const int32_t bend = centered * 8192 / kAxisFullScale;
  return static_cast<int16_t>(std::clamp<int32_t>(bend, -8192, 8191));
}

RestoreState restore_state() { return {}; }

}  // namespace app::modulation
