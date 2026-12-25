#pragma once
// I2C master stub for suites that compile a real driver: every write goes to
// the device model the test installs.
#include <cstddef>
#include <cstdint>
#include "esp_err.h"
typedef int i2c_port_t;
#define I2C_NUM_0 ((i2c_port_t)0)
namespace fake_i2c {
inline esp_err_t (*write)(uint8_t addr, const uint8_t* data, size_t size) = nullptr;
}
static inline esp_err_t i2c_master_write_to_device(i2c_port_t, uint8_t addr, const uint8_t* data,
                                                   size_t size, uint32_t /*ticks*/) {
  return fake_i2c::write ? fake_i2c::write(addr, data, size) : ESP_OK;
}
