#include <gtest/gtest.h>
#include <helpers/TxtDataHelpers.h>

TEST(CLICommands, MatchesWholeKeywordsIgnoringCaseAndWhitespace) {
  EXPECT_TRUE(StrHelper::matchCommand("  Get WiFi.status \t", "get wifi.status"));
  EXPECT_FALSE(StrHelper::matchCommand("get wifi.status.extra", "get wifi.status"));
  EXPECT_FALSE(StrHelper::matchCommand("set wifi.clear now", "set wifi.clear"));
}

TEST(CLICommands, KeepsRepeatStatesDistinct) {
  const char* state;
  ASSERT_TRUE(StrHelper::matchCommand("set Repeat off ", "set repeat", &state));
  EXPECT_TRUE(StrHelper::matchCommand(state, "off"));
  EXPECT_FALSE(StrHelper::matchCommand(state, "on"));
  EXPECT_TRUE(StrHelper::matchCommand("SET Repeat  ON ", "set repeat on"));
}

TEST(CLICommands, PreservesValueAfterTheSeparator) {
  const char* value;
  ASSERT_TRUE(StrHelper::matchCommand("Set WiFi.pwd  My PaSS ", "set wifi.pwd", &value));
  EXPECT_STREQ(" My PaSS ", value);
  EXPECT_FALSE(StrHelper::matchCommand("set wifi.pwd", "set wifi.pwd", &value));
}
