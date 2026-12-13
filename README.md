# roo_prefs

Store configuration options and preferences, such as WiFi passwords,
temperature thresholds, and alarm timers, persistently without hard-coding
them in your program.

Make your libraries configurable, without interfering with other libraries that may also be using persistent storage.

On ESP32, uses the ESP-IDF NVS API directly. The same storage backend works
with both Arduino-ESP32 and native ESP-IDF; Arduino is only needed for optional
`ArduinoString` accessors. On other Arduino boards, the library uses the
platform's `Preferences` library when a compatible implementation is
available.

Written for and tested with the ESP32 family of microcontrollers. It also
supports non-ESP32 Arduino targets that provide a compatible `Preferences`
library, and its storage boundary is small enough to port to other C++
platforms.

For a complete walkthrough, see the [programming guide](doc/programming_guide.md).

Basic usage:

```cpp
// Declared statically.
roo_prefs::Collection prefs("my_lib");

roo_prefs::String wifi_password(prefs, "wifi_pwd");

// Update the preference.
void StoreWiFiPassword(const std::string& password) {
  wifi_password.set(password);
}

// Fetch the stored preference. The value is cached in RAM, so the repetitive
// calls are cheap.
const std::string& GetWiFiPassword() {
  return wifi_password.get();
}
```

## Keeping a preference cached across deep sleep

Use [`RetainedPref<T>`](doc/programming_guide.md#caching-preferences-across-deep-sleep)
for a scalar setting that you read on every wake. The application places
one small cache per setting in memory that survives sleep. A warm read
skips storage, and updates still write through to the usual backend.

The [DeepSleep example](examples/DeepSleep/DeepSleep.ino) uses ESP32 RTC
memory for a sampling interval. On other platforms, supply the cache using
the board's own retained memory facility.

## Optional filesystem backend

`roo_prefs::FilesystemStore` stores preferences in any writable
`roo_io::Filesystem`. It is opt-in and is not included by `roo_prefs.h`:

```cpp
#include "roo_prefs.h"
#include "roo_prefs/store/filesystem_store.h"

roo_prefs::FilesystemStore filesystem_store(filesystem, "/prefs");
roo_prefs::Collection prefs("my_lib", filesystem_store);
```

The store must outlive the collection. Each key is a typed, checksummed file;
updates use a staging file followed by `roo_io::Mount::rename()`. Power-loss
atomicity requires a backend with atomic replacement semantics, such as
LittleFS or POSIX on a single filesystem.

Install `roo_io` explicitly when using this backend with Arduino or PlatformIO.
With Bazel, depend on `@roo_prefs//:filesystem_store`, which brings in `roo_io`
automatically.

## Host emulation

Host builds use the roo_testing 2.0 Arduino ESP32 profile. With Bazelisk 1.21
or newer, a plain command defaults to that profile and prints a notice:

    bazel test ...
    bazel test ... --config=asan
    bazel test ... --config=roo_testing_arduino_esp32

The core tests also run without the Arduino frontend:

    bazel test //:prefs_test //:lazy_write_pref_test \
        --config=roo_testing_idf_esp32

The native ESP-IDF example initializes NVS before accessing its preferences:

    bazel run --config=roo_testing_idf_esp32 //examples/esp_idf/device_settings

The files under .roo_testing/bazelrc/esp32 are vendored from roo_testing;
follow their canonical-source headers when refreshing them.

Arduino examples are native runnable targets in their source packages. For
example:

    bazel run //examples/Basic
