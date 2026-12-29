#include "drivers/rotary_encoder.h"

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

namespace drivers {
namespace {

constexpr const char* TAG = "Rotary";

portMUX_TYPE g_rotary_mux = portMUX_INITIALIZER_UNLOCKED;

int8_t transition_delta(uint8_t transition) {
  static constexpr int8_t kTable[16] = {
      0, -1,  1,  0,
      1,  0,  0, -1,
     -1,  0,  0,  1,
      0,  1, -1,  0,
  };
  return kTable[transition & 0x0F];
}

bool valid_pin(gpio_num_t pin) {
  return pin != GPIO_NUM_NC;
}

}  // namespace

bool RotaryEncoder::begin(const RotaryEncoderConfig& cfg) {
  if (!valid_pin(cfg.pin_a) || !valid_pin(cfg.pin_b) || !valid_pin(cfg.pin_sw)) {
    ESP_LOGW(TAG, "Rotary encoder disabled; missing pin assignment");
    return false;
  }

  cfg_ = cfg;
  if (cfg_.edges_per_detent == 0) cfg_.edges_per_detent = 4;

  gpio_config_t ab_conf = {};
  ab_conf.intr_type = GPIO_INTR_ANYEDGE;
  ab_conf.mode = GPIO_MODE_INPUT;
  ab_conf.pin_bit_mask = (1ULL << cfg_.pin_a) | (1ULL << cfg_.pin_b);
  ab_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  ab_conf.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&ab_conf);

  gpio_config_t sw_conf = {};
  sw_conf.intr_type = GPIO_INTR_DISABLE;
  sw_conf.mode = GPIO_MODE_INPUT;
  sw_conf.pin_bit_mask = (1ULL << cfg_.pin_sw);
  sw_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
  sw_conf.pull_up_en = GPIO_PULLUP_ENABLE;
  gpio_config(&sw_conf);

  last_ab_state_ = read_ab_state();
  button_raw_ = read_button_pressed();
  button_stable_ = button_raw_;
  // A button already down at power-up is not a press: without this the first
  // poll saw it "held" since time zero and fired a long click.
  button_long_sent_ = button_stable_;

  esp_err_t err = gpio_install_isr_service(0);
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
    ESP_LOGW(TAG, "ISR service unavailable: %s", esp_err_to_name(err));
    return false;
  }

  gpio_isr_handler_add(cfg_.pin_a, &RotaryEncoder::isr_trampoline, this);
  gpio_isr_handler_add(cfg_.pin_b, &RotaryEncoder::isr_trampoline, this);

  ok_ = true;
  ESP_LOGI(TAG, "Rotary encoder initialized A=GPIO%d B=GPIO%d SW=GPIO%d",
           (int)cfg_.pin_a, (int)cfg_.pin_b, (int)cfg_.pin_sw);
  return true;
}

void RotaryEncoder::poll(std::vector<RotaryEvent>& events, uint32_t now_ms) {
  events.clear();
  if (!ok_) return;

  int32_t edge_delta = 0;
  uint8_t ab_state = 0;
  portENTER_CRITICAL(&g_rotary_mux);
  // Interrupts wait while the flash is being written, and the last edge of a
  // click may have come and gone meanwhile.
  track(read_ab_state());
  edge_delta = edge_accum_;
  edge_accum_ = 0;
  ab_state = last_ab_state_;
  portEXIT_CRITICAL(&g_rotary_mux);

  detent_accum_ += edge_delta;
  while (detent_accum_ >= cfg_.edges_per_detent) {
    events.push_back({RotaryEventType::kTurn, 1});
    detent_accum_ -= cfg_.edges_per_detent;
  }
  while (detent_accum_ <= -static_cast<int32_t>(cfg_.edges_per_detent)) {
    events.push_back({RotaryEventType::kTurn, -1});
    detent_accum_ += cfg_.edges_per_detent;
  }
  if (!detent_known_) {
    // Nobody is turning yet: this is where the knob rests, with both contacts
    // open on most parts and closed on some. What was counted until now is the
    // lines settling after power-up.
    detent_known_ = true;
    if (ab_state == 0b00) detent_state_ = 0b00;
    detent_accum_ = 0;
  }
  // The knob passes its resting state once per click, with no count left over
  // unless an edge was missed. Round to the click it was, so that neither this
  // step is lost nor the following ones come early. Between detents the count
  // is kept, however slowly the knob is turned.
  if (ab_state == detent_state_ && detent_accum_ != 0) {
    if (detent_accum_ * 2 >= cfg_.edges_per_detent) events.push_back({RotaryEventType::kTurn, 1});
    else if (detent_accum_ * 2 <= -static_cast<int32_t>(cfg_.edges_per_detent)) events.push_back({RotaryEventType::kTurn, -1});
    detent_accum_ = 0;
  }

  const bool raw = read_button_pressed();
  if (raw != button_raw_) {
    button_raw_ = raw;
    button_raw_changed_ms_ = now_ms;
  }

  if ((now_ms - button_raw_changed_ms_) >= cfg_.button_debounce_ms &&
      button_stable_ != button_raw_) {
    button_stable_ = button_raw_;
    if (button_stable_) {
      button_pressed_ms_ = now_ms;
      button_long_sent_ = false;
    } else {
      if (!button_long_sent_) {
        events.push_back({RotaryEventType::kClick, 0});
      }
      button_long_sent_ = false;
    }
  }

  if (button_stable_ && !button_long_sent_ &&
      (now_ms - button_pressed_ms_) >= cfg_.long_press_ms) {
    button_long_sent_ = true;
    events.push_back({RotaryEventType::kLongClick, 0});
  }
}

void RotaryEncoder::isr_trampoline(void* arg) {
  auto* self = static_cast<RotaryEncoder*>(arg);
  portENTER_CRITICAL_ISR(&g_rotary_mux);
  self->track(self->read_ab_state());
  portEXIT_CRITICAL_ISR(&g_rotary_mux);
}

// Caller holds g_rotary_mux.
void RotaryEncoder::track(uint8_t ab_state) {
  const int8_t delta = transition_delta(static_cast<uint8_t>((last_ab_state_ << 2) | ab_state));
  edge_accum_ += cfg_.invert_direction ? -delta : delta;
  last_ab_state_ = ab_state;
}

uint8_t RotaryEncoder::read_ab_state() const {
  const uint8_t a = gpio_get_level(cfg_.pin_a) ? 1 : 0;
  const uint8_t b = gpio_get_level(cfg_.pin_b) ? 1 : 0;
  return static_cast<uint8_t>((a << 1) | b);
}

bool RotaryEncoder::read_button_pressed() const {
  return gpio_get_level(cfg_.pin_sw) == 0;
}

}  // namespace drivers
