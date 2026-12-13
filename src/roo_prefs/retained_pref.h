#pragma once

#include <cstdint>
#include <type_traits>

#include "roo_prefs/collection.h"
#include "roo_prefs/serialization.h"
#include "roo_prefs/transaction.h"

namespace roo_prefs {

/// Caches a scalar preference in caller-owned memory across deep sleep.
/// Use one cache per collection and key, and serialize all access through this
/// preference. The application chooses the memory placement and resets the
/// cache to {} whenever its contents cannot be reused.
template <typename T>
class RetainedPref {
  static_assert(
      std::is_same<T, bool>::value || std::is_same<T, int8_t>::value ||
          std::is_same<T, uint8_t>::value || std::is_same<T, int16_t>::value ||
          std::is_same<T, uint16_t>::value || std::is_same<T, int32_t>::value ||
          std::is_same<T, uint32_t>::value || std::is_same<T, int64_t>::value ||
          std::is_same<T, uint64_t>::value || std::is_same<T, float>::value ||
          std::is_same<T, double>::value,
      "RetainedPref requires bool, a fixed-width integer, float or double");

 public:
  /// Distinguishes a cache miss, a missing key and a stored value.
  enum class State : uint8_t { kUnknown = 0, kUnset, kSet };

  /// Holds the data that survives sleep. Zero-initialize it on cold start.
  struct Cache {
    T value;
    State state;
  };

  /// Binds @p key in @p collection to @p cache without reading storage or
  /// resetting the cache. All three must outlive the preference. An absent
  /// key uses the current @p default_value, including after a wake.
  RetainedPref(Collection& collection, const char* key, Cache& cache,
               T default_value = T())
      : collection_(collection),
        key_(key),
        default_value_(default_value),
        cache_(cache) {}

  /// Reports whether a value was stored, even if it equals the default.
  /// Returns false on read failure and retries on the next access.
  bool isSet() const {
    sync();
    return cache_.state == State::kSet;
  }

  /// Returns the stored value or the default for an absent key or read error.
  /// A read error leaves the cache unknown so the next access retries.
  const T& get() const { return isSet() ? cache_.value : default_value_; }

  /// Stores @p value synchronously unless the same value is already stored.
  /// Returns false and invalidates the cache on failure.
  bool set(const T& value) {
    if (isSet() && cache_.value == value) return true;
    cache_.state = State::kUnknown;
    Transaction transaction(collection_);
    if (!transaction.active() ||
        StoreWrite(transaction.store(), key_, value) != WriteResult::kOk) {
      return false;
    }
    cache_.value = value;
    cache_.state = State::kSet;
    return true;
  }

  /// Removes the stored value. An absent key already counts as cleared.
  /// Returns false and invalidates the cache on failure.
  bool clear() {
    sync();
    if (cache_.state == State::kUnset) return true;
    cache_.state = State::kUnknown;
    Transaction transaction(collection_);
    if (!transaction.active() ||
        StoreClear(transaction.store(), key_) != ClearResult::kOk) {
      return false;
    }
    cache_.state = State::kUnset;
    return true;
  }

 private:
  // Cache only successful reads and confirmed absence. An error is retryable.
  void sync() const {
    if (cache_.state != State::kUnknown) return;
    Transaction transaction(collection_, Transaction::Mode::kReadOnly);
    if (!transaction.active()) {
      if (transaction.beginResult() == Store::BeginResult::kNotFound) {
        cache_.state = State::kUnset;
      }
      return;
    }
    ReadResult result = StoreRead(transaction.store(), key_, cache_.value);
    if (result == ReadResult::kOk) {
      cache_.state = State::kSet;
    } else if (result == ReadResult::kNotFound) {
      cache_.state = State::kUnset;
    }
  }

  Collection& collection_;
  const char* key_;
  T default_value_;
  Cache& cache_;
};

}  // namespace roo_prefs
