// Helpers for soundboks.yaml.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "esp_attr.h"

// Kept across deep sleep in RTC memory, not flash: they change on every wake
RTC_DATA_ATTR static uint32_t last_battery_publish = 0;  // unix seconds

// {"requested_at": 1793274552} -> 1793274552; -1 for anything else (an empty payload clears it)
inline int64_t parse_requested_at(const std::string &payload) {
  const char *key = strstr(payload.c_str(), "requested_at");
  if (key == nullptr) return -1;
  const char *colon = strchr(key, ':');
  if (colon == nullptr) return -1;
  char *end;
  long long value = strtoll(colon + 1, &end, 10);
  return end == colon + 1 ? -1 : value;
}

// LiFePO4 resting voltage per cell -> percent. The curve is flat between ~3.25 and 3.35 V, so the
// middle of the range is coarse; near full and near empty it's reliable.
inline float lifepo4_percent(float pack_volts, int cells) {
  static const float volts[] = {2.50, 3.00, 3.20, 3.22, 3.25, 3.26, 3.27, 3.30, 3.32, 3.35, 3.40};
  static const float percent[] = {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100};
  const int points = sizeof(volts) / sizeof(volts[0]);
  float cell = pack_volts / cells;
  if (cell <= volts[0]) return 0;
  for (int i = 1; i < points; i++) {
    if (cell <= volts[i]) {
      return percent[i - 1] +
          (percent[i] - percent[i - 1]) * (cell - volts[i - 1]) / (volts[i] - volts[i - 1]);
    }
  }
  return 100;
}
