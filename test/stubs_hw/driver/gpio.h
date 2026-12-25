#pragma once
// GPIO stub for suites that compile a real input driver. The test installs
// the circuit: what a pin reads, given what the driver put on the others.
#include <cstdint>
#include "esp_err.h"
typedef int gpio_num_t;
#define GPIO_NUM_NC (-1)
#define GPIO_INTR_DISABLE 0
#define GPIO_INTR_ANYEDGE 3
#define GPIO_MODE_INPUT 1
#define GPIO_MODE_OUTPUT_OD 6
#define GPIO_PULLUP_ENABLE 1
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLDOWN_DISABLE 0
struct gpio_config_t {
  uint64_t pin_bit_mask;
  int mode, pull_up_en, pull_down_en, intr_type;
};
namespace fake_gpio {
inline int (*read)(int pin) = nullptr;
inline int driven[64];                       // last level written to each output
struct Isr { void (*fn)(void*) = nullptr; void* arg = nullptr; };
inline Isr isr[64];
inline void edge(int pin) { if (isr[pin].fn) isr[pin].fn(isr[pin].arg); }
}  // namespace fake_gpio
static inline esp_err_t gpio_config(const gpio_config_t*) { return ESP_OK; }
static inline int gpio_get_level(gpio_num_t pin) { return fake_gpio::read ? fake_gpio::read(pin) : 1; }
static inline esp_err_t gpio_set_level(gpio_num_t pin, uint32_t level) { fake_gpio::driven[pin] = static_cast<int>(level); return ESP_OK; }
static inline esp_err_t gpio_install_isr_service(int) { return ESP_OK; }
static inline esp_err_t gpio_isr_handler_add(gpio_num_t pin, void (*fn)(void*), void* arg) { fake_gpio::isr[pin] = {fn, arg}; return ESP_OK; }
