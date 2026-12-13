// Arduino-ESP32 example. Only the cache needs to survive deep sleep.
#include <Arduino.h>
#include <esp_attr.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include "roo_prefs.h"

using Interval = roo_prefs::RetainedPref<uint32_t>;

// The host emulator has no RTC memory and exits when sleep starts.
#ifndef ROO_TESTING
RTC_DATA_ATTR
#endif
Interval::Cache interval_cache{};
roo_prefs::Collection sensor("sensor");
Interval interval(sensor, "interval_ms", interval_cache, 5000);

void setup() {
  // This sketch enables only timer wakeups.
  if (esp_reset_reason() != ESP_RST_DEEPSLEEP) interval_cache = {};

  Serial.begin(115200);
  const bool cached = interval_cache.state != Interval::State::kUnknown;
  const uint32_t interval_ms = interval.get();
  Serial.print(cached ? "Cached interval (ms): " : "First lookup (ms): ");
  Serial.println(interval_ms);
  Serial.flush();

  esp_deep_sleep(uint64_t{interval_ms} * 1000);
}

void loop() {}
