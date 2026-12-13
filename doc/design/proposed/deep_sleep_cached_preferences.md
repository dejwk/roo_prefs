# Caching preferences across deep sleep

**roo_prefs design**

## Objective

Let a battery-powered device reuse selected settings after deep sleep and
recover them from persistent storage whenever the retained copy is unavailable.

## Motivation

A sensor that wakes every five seconds reads its sampling interval 17,280
times a day. The owner might change that interval once a year. Keeping four
bytes of configuration through sleep can save a storage lookup on every
scheduled wake.

## Background

A [typed preference](../../programming_guide.md#typed-preferences) loads on
first access and caches the result in the [`Pref<T>` object](../../../src/roo_prefs/pref.h).
Deep sleep ends the running application. On the next boot the object starts
with an unknown value again. Light sleep keeps the running object alive.

The application places the cache in memory that survives the chosen sleep
mode and decides when its contents are valid. On ESP32 this can be RTC
memory. Other platforms supply their own storage declaration. [ESP-IDF sleep modes](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/system/sleep_modes.html#power-down-of-rtc-peripherals-and-memories)

## Requirements

- Let applications select which settings survive deep sleep in memory.
- Avoid storage access for unused settings and cached reads.
- Preserve the stored format, defaults, `isSet()` and synchronous writes of
  `Pref<T>`, including the distinction between an absent key and a stored default.
- Reload from storage after a cold boot or a failed update.

## Design Overview

`RetainedPref<T>` has the same everyday operations as `Pref<T>`. The caller
provides a **cache**, a small structure holding the value and its state.
The preference reads and updates this structure directly. Only the cache
lives in retained memory.

For example, the first boot reads a stored 5,000 ms sampling interval.
After deep sleep the application reconstructs the preference and supplies
the same cache. Calling `get()` returns 5,000 without opening the collection.
Calling `set(10000)` writes the new interval to storage before making it
available on the next wake.

## Design Details

### Ownership and lifetime

Dedicate one cache to each collection and key. Route reads, writes and
clears through one owner and serialize access. Keep the collection, key,
default and cache reference in working RAM. The constructor binds these
fields without touching storage or resetting the cache.

Use a statically allocated, zero-initialized cache with no runtime
constructor. At startup, clear it with `cache = {}` unless this is an
expected deep-sleep wake with retained memory intact. Do this before first
use, even on boots that skip reading the preference. Also clear the cache
when changing its binding, migrating a setting or modifying storage outside
the owner. The application already knows when these events occur.

### Reading and updating

| Cache state | `get()` | `isSet()` |
| --- | --- | --- |
| Unknown (0) | Load from storage | Load from storage |
| Unset | Return this boot's default | `false` |
| Set | Return the cached value | `true` |

On first access to an unknown cache, use the existing read-only
[transaction](../../programming_guide.md#transactions) and
[typed storage functions](../../../src/roo_prefs/serialization.h).
A successful read sets the value and state. A missing namespace or key
selects unset. A type mismatch or read error leaves the state unknown.
Return the default or `false` for that read and retry on the next access.

As with `Pref<T>`, setting an equal stored value or clearing an absent key
succeeds without a write. Setting an absent key to its default still writes
the value. For a change, mark the cache unknown before touching storage.
After [successful commit](../../../src/roo_prefs/store/nvs_store.cpp),
publish the new value and mark it set, or mark it unset after a clear.
On failure return `false` and leave the cache unknown.

## Proposed API

Use `roo_prefs/retained_pref.h` for Boolean, fixed-width integer and
floating-point settings. Restrict `T` to these self-contained scalar types
at compile time. Strings can hold pointers into a previous boot's heap.

```cpp
namespace roo_prefs {

template <typename T>
class RetainedPref {
 public:
  enum class State : uint8_t { kUnknown = 0, kUnset, kSet };

  struct Cache {
    T value;
    State state;
  };

  RetainedPref(Collection& collection, const char* key, Cache& cache,
               T default_value = T());

  bool isSet() const;
  const T& get() const;
  bool set(const T& value);
  bool clear();

 private:
  Collection& collection_;
  const char* key_;
  T default_value_;
  Cache& cache_;
};

}  // namespace roo_prefs
```

### Sampling interval on ESP32

Place the cache at file scope so the linker can put it in RTC memory.
Here `timer_wake_only` means the application verified a deep-sleep reset
with the timer as the sole wake source.

```cpp
#include "esp_attr.h"
#include "roo_prefs/retained_pref.h"

using Interval = roo_prefs::RetainedPref<uint32_t>;

RTC_DATA_ATTR Interval::Cache interval_cache{};
roo_prefs::Collection sensor("sensor");
Interval interval(sensor, "interval_ms", interval_cache, 5000);

void RunWake(bool timer_wake_only) {
  if (!timer_wake_only) interval_cache = {};
  ScheduleNextSample(interval.get());
}
```

The cache occupies `sizeof(T)` plus one state byte and any alignment
padding. On ESP32-C3 the interval cache uses eight bytes (four for the
value, one for state and three for padding). Eight intervals use 64 bytes
of RTC memory. The preference itself uses 16 bytes of working RAM and
holds the default separately. A cache hit needs only a state check and a
direct read.

## Implementation Plan

Follow the [C++ authoring guidance](../../../.github/instructions/general-cpp-code-authoring-instructions.md).

1. **Add retained scalar preferences.** Implement the header using
   `Transaction`, `StoreRead`, `StoreWrite` and `StoreClear`. Document cache
   ownership in the programming guide. With a counting store, verify zero
   opens on hits, stored defaults, no-op writes and retries after failed
   reads, writes and clears.
2. **Demonstrate deep-sleep reuse on ESP32.** Add the sampling example.
   Compare ordinary and retained preferences over 100 five-second cycles
   each with identical sensor and radio work. Record store opens, time to
   first value, full-cycle charge including sleep, and firmware and RAM
   deltas. Recommend retention for this workload when all warm hits avoid
   storage and the mean charge reduction exceeds measurement uncertainty.

## Testing Plan

Run the existing preference suite. In host tests reconstruct the owner
with the same cache and backing store across simulated wakes. Cover
existing stored values, changed defaults and nested transactions. On
hardware verify timer wakes, button wakes, power loss and a reset during
an update. Include a cold boot that skips reading the setting before the
next timer wake.

## Caveats

The design trusts retained RAM on approved wakes. A corrupted value or a
stale copy from another writer can pass unnoticed. Use checked storage
transactions for settings requiring explicit error reporting or authoritative
freshness, including [radio sequence reservations and replay journals](https://github.com/dejwk/roo_comms/blob/main/docs/design/proposed/secure_radio_protocol.md#persistent-state-and-deep-sleep).
