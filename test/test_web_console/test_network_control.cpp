#include <gtest/gtest.h>
#include <helpers/NetworkSetting.h>
#include <helpers/WebConsoleControl.h>
#include "../../variants/olimex_esp32_poe/EthernetWatch.h"

TEST(NetworkControl, RetriesStoppedDriverWithBackoffAndDoesNotCycleHealthyDriver) {
  EthernetWatch watch;
  uint32_t now = UINT32_MAX - 100;
  watch.schedule(now);
  EXPECT_EQ(watch.check(now, true, false), EthernetWatch::Start);
  watch.completed(now, EthernetWatch::Start, false);
  EXPECT_FALSE(watch.due(now + 29999));
  now += 30000;
  EXPECT_TRUE(watch.due(now));
  EXPECT_EQ(watch.check(now, true, false), EthernetWatch::Start);
  watch.completed(now, EthernetWatch::Start, true);
  EXPECT_EQ(watch.check(now + 5000, true, true), EthernetWatch::None);
  EXPECT_EQ(watch.check(now + 10000, true, false), EthernetWatch::Start);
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
  EXPECT_EQ(watch.check(5750, false, true), EthernetWatch::Stop);
  watch.completed(5750, EthernetWatch::Stop, true);
  EXPECT_EQ(watch.check(6000, false, false), EthernetWatch::None);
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
  NetworkSetting setting("web");
  setting.load(&store);
  EXPECT_TRUE(setting.enabled);
  EXPECT_TRUE(setting.set(false));
  NetworkSetting restarted("web");
  restarted.load(&store);
  EXPECT_FALSE(restarted.enabled);
  store.writable = false;
  EXPECT_FALSE(restarted.set(true));
  EXPECT_FALSE(restarted.enabled);
}

#if !MESH_WEB
TEST(NetworkControl, CompiledOutBuildReportsWebAndHasNoSwitch) {
  char reply[80] = {};
  EXPECT_TRUE(meshWebCommand("web", reply));
  EXPECT_NE(strstr(reply, "not included"), nullptr);
  EXPECT_FALSE(meshWebCommand("set web on", reply));
}
#endif
