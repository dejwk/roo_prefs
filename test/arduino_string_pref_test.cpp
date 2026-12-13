#include "gtest/gtest.h"
#include "roo_prefs.h"

namespace roo_prefs {

const char* test_string =
    "Test string, long enough to not fit in the internal stack buffer.";

TEST(PrefsTest, ArduinoString) {
  Collection col("foo");

  ArduinoString pref_writer(col, "arduino_str");
  EXPECT_FALSE(pref_writer.isSet());
  EXPECT_STREQ("", pref_writer.get().c_str());

  EXPECT_TRUE(pref_writer.set(::String(test_string)));

  ArduinoString pref_reader(col, "arduino_str");
  EXPECT_TRUE(pref_reader.isSet());
  EXPECT_STREQ(test_string, pref_reader.get().c_str());

  EXPECT_TRUE(pref_reader.clear());

  ArduinoString pref_cleared(col, "arduino_str");
  EXPECT_FALSE(pref_cleared.isSet());
  EXPECT_STREQ("", pref_cleared.get().c_str());
}

TEST(PrefsTest, ArduinoStringMixedSetTypes) {
  Collection col("foo");
  ArduinoString pref_writer(col, "ard_mix");

  const char* c_str = "Const char* string, long enough for persistence.";
  EXPECT_TRUE(pref_writer.set(c_str));

  ArduinoString pref_c_str_reader(col, "ard_mix");
  EXPECT_TRUE(pref_c_str_reader.isSet());
  EXPECT_STREQ(c_str, pref_c_str_reader.get().c_str());

  std::string owned = "Owned std::string content, long enough for persistence.";
  EXPECT_TRUE(pref_writer.set(owned));

  ArduinoString pref_std_string_reader(col, "ard_mix");
  EXPECT_TRUE(pref_std_string_reader.isSet());
  EXPECT_STREQ(owned.c_str(), pref_std_string_reader.get().c_str());

  const char view_source[] = "View string with trailing payload";
  roo::string_view view(view_source, 11);
  EXPECT_TRUE(pref_writer.set(view));

  ArduinoString pref_view_reader(col, "ard_mix");
  EXPECT_TRUE(pref_view_reader.isSet());
  EXPECT_STREQ("View string", pref_view_reader.get().c_str());
}

// Verifies that a view into the current value is copied before replacement
// and stops at its declared length even when the source has trailing data.
TEST(PrefsTest, ArduinoStringHolderCopiesOwnSubstring) {
  internal::ValueHolder<::String> holder{::String(test_string)};
  holder.set(roo::string_view(holder.get().c_str() + 5, 6));
  EXPECT_EQ(6u, holder.get().length());
  EXPECT_STREQ("string", holder.get().c_str());
}

// Verifies that assigning an empty view clears a populated Arduino string.
TEST(PrefsTest, ArduinoStringHolderClearsOnEmptyView) {
  internal::ValueHolder<::String> holder{::String(test_string)};
  ASSERT_GT(holder.get().length(), 0u);

  holder.set(roo::string_view{});

  EXPECT_EQ(0u, holder.get().length());
  EXPECT_STREQ("", holder.get().c_str());
}

TEST(PrefsTest, StringFromArduinoString) {
  Collection col("foo");

  roo_prefs::String pref_writer(col, "str");
  EXPECT_FALSE(pref_writer.isSet());
  EXPECT_EQ("", pref_writer.get());

  EXPECT_TRUE(pref_writer.set(::String(test_string)));

  roo_prefs::String pref_reader(col, "str");
  EXPECT_TRUE(pref_reader.isSet());
  EXPECT_EQ(test_string, pref_reader.get());

  EXPECT_TRUE(pref_reader.clear());

  roo_prefs::String pref_cleared(col, "str");
  EXPECT_FALSE(pref_cleared.isSet());
  EXPECT_EQ("", pref_cleared.get());
}

}  // namespace roo_prefs