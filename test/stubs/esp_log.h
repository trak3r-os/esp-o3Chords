#pragma once
#include <cstdio>

namespace stub { inline int log_info_count = 0; }  // messages a user's serial log would show

#define ESP_LOGI(tag, fmt, ...) ((void)++stub::log_info_count)
#define ESP_LOGW(tag, fmt, ...) ((void)0)
#define ESP_LOGE(tag, fmt, ...) fprintf(stderr, "[E][%s] " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) ((void)0)
#define ESP_LOGV(tag, fmt, ...) ((void)0)
