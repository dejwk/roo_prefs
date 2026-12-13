#include "roo_prefs/retained_pref.h"

#include <type_traits>

#include "gtest/gtest.h"
#include "roo_prefs.h"

namespace roo_prefs {
namespace {

using Interval = RetainedPref<uint32_t>;

static_assert(std::is_trivial<Interval::Cache>::value,
              "Cache initialization must not run a constructor on wake");
static_assert(sizeof(Interval::State) == 1, "State uses one retained byte");

/// Models one interval key and counts storage access across simulated wakes.
class IntervalStore : public PreferencesStore {
 public:
  int opens = 0;
  int reads = 0;
  int writes = 0;
  int clears = 0;
  uint32_t stored = 5000;
  ReadResult read_result = ReadResult::kOk;
  bool fail_updates = false;

  ReadResult readU32(const char*, uint32_t& value) override {
    ++reads;
    if (read_result == ReadResult::kOk) value = stored;
    return read_result;
  }

  WriteResult writeU32(const char*, uint32_t value) override {
    ++writes;
    if (fail_updates) return WriteResult::kError;
    stored = value;
    read_result = ReadResult::kOk;
    return WriteResult::kOk;
  }

  ClearResult clear(const char*) override {
    ++clears;
    if (fail_updates) return ClearResult::kError;
    read_result = ReadResult::kNotFound;
    return ClearResult::kOk;
  }

 private:
  BeginResult begin(const char*, bool) override {
    ++opens;
    return BeginResult::kOk;
  }

  void end() override {}
};

// Verifies that constructing new owners and reading a warm cache never open
// storage. An explicit cold-start reset forces the next read through the store.
TEST(RetainedPrefTest, ReusesOnlyTheCallersCacheAcrossWakes) {
  IntervalStore store;
  Interval::Cache cache{};
  {
    Collection sensor("sensor", store);
    Interval interval(sensor, "interval", cache);
    EXPECT_EQ(0, store.opens);
    EXPECT_EQ(5000u, interval.get());
    EXPECT_EQ(1, store.opens);
  }
  Collection sensor("sensor", store);
  Interval interval(sensor, "interval", cache);
  EXPECT_TRUE(interval.isSet());
  EXPECT_EQ(5000u, interval.get());
  EXPECT_TRUE(interval.set(5000));
  EXPECT_EQ(1, store.opens);
  EXPECT_EQ(0, store.writes);

  cache = {};
  EXPECT_EQ(5000u, interval.get());
  EXPECT_EQ(2, store.reads);
}

// Verifies that cached absence follows the current default, while explicitly
// storing that default persists it across subsequent changes to the default.
TEST(RetainedPrefTest, DistinguishesAbsenceFromAnExplicitDefault) {
  IntervalStore store;
  store.read_result = ReadResult::kNotFound;
  Collection sensor("sensor", store);
  Interval::Cache cache{};
  {
    Interval interval(sensor, "interval", cache, 10);
    EXPECT_FALSE(interval.isSet());
    EXPECT_EQ(10u, interval.get());
    EXPECT_TRUE(interval.clear());
    EXPECT_EQ(0, store.clears);
  }
  {
    Interval interval(sensor, "interval", cache, 20);
    EXPECT_EQ(20u, interval.get());
    ASSERT_TRUE(interval.set(20));
    EXPECT_EQ(1, store.writes);
    EXPECT_EQ(20u, store.stored);
  }
  {
    Interval interval(sensor, "interval", cache, 30);
    EXPECT_TRUE(interval.isSet());
    EXPECT_EQ(20u, interval.get());
    ASSERT_TRUE(interval.clear());
    EXPECT_EQ(1, store.clears);
  }
  Interval interval(sensor, "interval", cache, 40);
  EXPECT_EQ(40u, interval.get());
  EXPECT_FALSE(interval.isSet());
  EXPECT_EQ(1, store.reads);
}

// Verifies that read failures never become a cached missing key, and failed
// writes and erases force a fresh lookup even after owner reconstruction.
TEST(RetainedPrefTest, RetriesAfterStorageFailures) {
  IntervalStore store;
  Collection sensor("sensor", store);
  Interval::Cache cache{};
  {
    Interval interval(sensor, "interval", cache, 10);
    store.read_result = ReadResult::kWrongType;
    EXPECT_EQ(10u, interval.get());
    store.read_result = ReadResult::kError;
    EXPECT_FALSE(interval.isSet());
    store.read_result = ReadResult::kOk;
    EXPECT_EQ(5000u, interval.get());
    EXPECT_EQ(3, store.reads);

    store.fail_updates = true;
    EXPECT_FALSE(interval.set(42));
    EXPECT_EQ(Interval::State::kUnknown, cache.state);
  }
  Interval interval(sensor, "interval", cache);
  EXPECT_EQ(5000u, interval.get());
  EXPECT_EQ(4, store.reads);
  EXPECT_FALSE(interval.clear());
  EXPECT_EQ(Interval::State::kUnknown, cache.state);
  EXPECT_EQ(5000u, interval.get());
  EXPECT_EQ(5, store.reads);
}

// Verifies that a read-only transaction blocks mutations and a read-write
// transaction permits nested reads and writes without reopening the store.
TEST(RetainedPrefTest, RespectsOuterTransactionMode) {
  IntervalStore store;
  Collection sensor("sensor", store);
  Interval::Cache cache{};
  Interval interval(sensor, "interval", cache);
  {
    Transaction transaction(sensor, Transaction::Mode::kReadOnly);
    ASSERT_TRUE(transaction.active());
    EXPECT_EQ(5000u, interval.get());
    EXPECT_FALSE(interval.set(10));
    EXPECT_FALSE(interval.clear());
    EXPECT_EQ(0, store.writes);
    EXPECT_EQ(0, store.clears);
  }
  {
    Transaction transaction(sensor);
    ASSERT_TRUE(transaction.active());
    EXPECT_TRUE(interval.set(10));
    EXPECT_EQ(10u, interval.get());
    EXPECT_TRUE(interval.clear());
  }
  EXPECT_EQ(2, store.opens);
}

// Checks compatibility with the same typed key in both directions.
template <typename T>
void CheckScalar(Collection& collection, const char* key, T value) {
  ASSERT_TRUE(Pref<T>(collection, key).set(value));
  typename RetainedPref<T>::Cache cache{};
  RetainedPref<T> retained(collection, key, cache);
  EXPECT_EQ(value, retained.get());
  ASSERT_TRUE(retained.set(T{}));
  Pref<T> fresh(collection, key, value);
  EXPECT_TRUE(fresh.isSet());
  EXPECT_EQ(T{}, fresh.get());
  ASSERT_TRUE(retained.clear());
  EXPECT_FALSE(Pref<T>(collection, key).isSet());
}

// Verifies the persistent representation for every supported scalar type.
TEST(RetainedPrefTest, SharesStorageWithOrdinaryPreferences) {
  Collection collection("retained_types");
  CheckScalar<bool>(collection, "bool", true);
  CheckScalar<int8_t>(collection, "i8", -7);
  CheckScalar<uint8_t>(collection, "u8", 255);
  CheckScalar<int16_t>(collection, "i16", -1000);
  CheckScalar<uint16_t>(collection, "u16", 2000);
  CheckScalar<int32_t>(collection, "i32", -500000);
  CheckScalar<uint32_t>(collection, "u32", 100000);
  CheckScalar<int64_t>(collection, "i64", -1234567890123LL);
  CheckScalar<uint64_t>(collection, "u64", 1234567890123ULL);
  CheckScalar<float>(collection, "float", 1.5f);
  CheckScalar<double>(collection, "double", -3.25);
}

// Verifies the first read of a preference in a missing namespace.
TEST(RetainedPrefTest, CachesMissingNamespace) {
  Collection collection("retained_absent");
  Interval::Cache cache{};
  Interval interval(collection, "interval", cache, 120);
  EXPECT_EQ(120u, interval.get());
  EXPECT_EQ(Interval::State::kUnset, cache.state);
}

}  // namespace
}  // namespace roo_prefs
