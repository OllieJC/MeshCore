#include <gtest/gtest.h>
#include <helpers/NetworkServices.h>
#include "../../variants/olimex_esp32_poe/EthernetWatch.h"

TEST(NetworkControl, RetriesStoppedDriverWithBackoffAndDoesNotCycleHealthyDriver) {
  EthernetWatch watch;
  uint32_t now = UINT32_MAX - 100;
  watch.schedule(now);
  EXPECT_TRUE(watch.due(now));
  EXPECT_EQ(watch.check(now, true, false), EthernetWatch::Start);
  now += 40;  // Retry time is measured from completion of the failed operation.
  watch.completed(now, EthernetWatch::Start, false);
  EXPECT_FALSE(watch.due(now + 59999));
  now += 60000;
  EXPECT_TRUE(watch.due(now));
  EXPECT_EQ(watch.check(now, true, false), EthernetWatch::Start);
  watch.completed(now, EthernetWatch::Start, true);
  EXPECT_FALSE(watch.due(now + 59999));
  now += 60000;
  EXPECT_TRUE(watch.due(now));
  EXPECT_EQ(watch.check(now, true, true), EthernetWatch::None);
  EXPECT_FALSE(watch.due(now + 59999));
  EXPECT_TRUE(watch.due(now + 60000));
  EXPECT_EQ(watch.check(now + 60000, true, false), EthernetWatch::Start);
}

TEST(NetworkControl, RestartIsDeferredAndDisabledDriverRemainsStopped) {
  EthernetWatch watch;
  watch.schedule(500, true);
  EXPECT_FALSE(watch.due(499));
  EXPECT_EQ(watch.check(500, true, true), EthernetWatch::Stop);
  watch.completed(500, EthernetWatch::Stop, true);
  EXPECT_FALSE(watch.due(749));
  EXPECT_EQ(watch.check(750, true, false), EthernetWatch::Start);
  watch.completed(750, EthernetWatch::Start, true);
  watch.schedule(1250);
  EXPECT_EQ(watch.check(1250, false, true), EthernetWatch::Stop);
  watch.completed(1250, EthernetWatch::Stop, true);
  EXPECT_EQ(watch.check(1500, false, false), EthernetWatch::None);
  EXPECT_EQ(watch.check(61500, false, false), EthernetWatch::None);
}

TEST(NetworkControl, ManualRequestsSurviveBackgroundOperations) {
  EthernetWatch watch;
  ASSERT_EQ(watch.check(0, true, false), EthernetWatch::Start);
  watch.schedule(500, true);  // Restart requested during boot.
  watch.completed(2000, EthernetWatch::Start, true);
  ASSERT_TRUE(watch.due(2000));
  ASSERT_EQ(watch.check(2000, true, true), EthernetWatch::Stop);
  watch.completed(2100, EthernetWatch::Stop, false);
  EXPECT_FALSE(watch.due(62099));
  ASSERT_TRUE(watch.due(62100));
  ASSERT_EQ(watch.check(62100, true, true), EthernetWatch::Stop);
  watch.schedule(62600);  // Operator disables Ethernet while the stop is in flight.
  watch.completed(63000, EthernetWatch::Stop, true);
  EXPECT_FALSE(watch.due(63249));
  EXPECT_TRUE(watch.due(63250));
  EXPECT_EQ(watch.check(63250, false, false), EthernetWatch::None);
}

TEST(NetworkControl, ManualEnableBypassesFailureBackoffAndKeepsItsReplyDelay) {
  EthernetWatch watch;
  ASSERT_EQ(watch.check(0, true, false), EthernetWatch::Start);
  watch.schedule(600);
  watch.completed(200, EthernetWatch::Start, false);
  EXPECT_FALSE(watch.due(599));
  ASSERT_TRUE(watch.due(600));
  ASSERT_EQ(watch.check(600, true, false), EthernetWatch::Start);
  watch.schedule(1200);  // Operator disables Ethernet during the retry.
  watch.completed(900, EthernetWatch::Start, true);
  EXPECT_FALSE(watch.due(1199));
  ASSERT_EQ(watch.check(1200, false, true), EthernetWatch::Stop);
  watch.schedule(1800);  // Re-enabled before the stop finishes.
  watch.completed(1400, EthernetWatch::Stop, true);
  EXPECT_FALSE(watch.due(1799));
  ASSERT_TRUE(watch.due(1800));
  EXPECT_EQ(watch.check(1800, true, false), EthernetWatch::Start);
}

TEST(NetworkControl, SwitchPersistsAndFailedWriteLeavesItsStateIntact) {
  struct Store : KeyValueStore {
    char value[4] = {};
    bool writable = true;
    bool getByKey(const char*, char* out, size_t) override { strcpy(out, value); return *value; }
    bool setByKey(const char*, const char* v) override {
      if (writable) strcpy(value, v);
      return writable;
    }
  } store;
  BootNetworkSetting setting("web");
  setting.load(&store);
  EXPECT_TRUE(setting.enabled);
  char reply[CLI_REPLY_MAX];
  EXPECT_TRUE(setting.command("set web off", reply));
  EXPECT_TRUE(setting.active);
  EXPECT_FALSE(setting.enabled);
  EXPECT_STRNE(setting.pending(), "");
  BootNetworkSetting restarted("web");
  restarted.load(&store);
  EXPECT_FALSE(restarted.enabled);
  EXPECT_FALSE(restarted.active);
  EXPECT_STREQ(restarted.pending(), "");
  store.writable = false;
  EXPECT_FALSE(restarted.set(true));
  EXPECT_FALSE(restarted.enabled);
}

TEST(NetworkControl, SwitchCommandsMatchWholeNamesAndOnlyPersistOnOrOff) {
  for (const char* name : {"web", "wifi", "ntp", "eth"}) {
    std::string prefix = std::string("set ") + name;
    NetworkSetting setting(name);
    char reply[CLI_REPLY_MAX] = {};
    EXPECT_FALSE(setting.command((prefix + ".ssid on").c_str(), reply));
    EXPECT_FALSE(setting.command((prefix + "x on").c_str(), reply));
    for (const char* value : {"", " maybe", " on more"}) {
      ASSERT_TRUE(setting.command((prefix + value).c_str(), reply));
      EXPECT_EQ(std::string(reply), "Usage: " + prefix + " on|off");
      EXPECT_TRUE(setting.enabled);
    }
    ASSERT_TRUE(setting.command((prefix + " off").c_str(), reply));
    EXPECT_TRUE(setting.enabled);  // No writable preference store.
    EXPECT_NE(strstr(reply, "Error saving"), nullptr);
  }
}

#if !MESH_WEB
TEST(NetworkControl, BareCommandsReportCompiledOutServices) {
  char reply[CLI_REPLY_MAX] = {};
  for (const char* cmd : {"web", "wifi", "ntp", "eth", "eth.status",
                          "set web on", "set wifi off", "set ntp off", "set eth on"}) {
    EXPECT_TRUE(networkCommand(cmd, reply));
    EXPECT_NE(strstr(reply, "not included"), nullptr);
  }
  EXPECT_FALSE(networkCommand("set wifi.ssid home", reply));
  EXPECT_FALSE(networkCommand("ether", reply));
}
#endif
