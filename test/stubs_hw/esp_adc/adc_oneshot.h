#pragma once
#include "driver/adc.h"
#include "esp_err.h"
#define ADC_ATTEN_DB_12   3
#define ADC_BITWIDTH_12   12
typedef void* adc_oneshot_unit_handle_t;
struct adc_oneshot_unit_init_cfg_t { int unit_id; };
struct adc_oneshot_chan_cfg_t { int atten; int bitwidth; };
namespace fake_adc { inline int (*read)(int channel) = nullptr; inline esp_err_t error = ESP_OK; }
static inline esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t*, adc_oneshot_unit_handle_t* out) { static int unit; *out = &unit; return ESP_OK; }
static inline esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t, int, const adc_oneshot_chan_cfg_t*) { return ESP_OK; }
static inline esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t, int channel, int* out) { if (fake_adc::error != ESP_OK) return fake_adc::error; *out = fake_adc::read ? fake_adc::read(channel) : 2048; return ESP_OK; }
