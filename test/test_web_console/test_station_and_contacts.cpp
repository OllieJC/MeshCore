#include <gtest/gtest.h>
#include "../../examples/network_console/ContactFilter.h"
#include <helpers/wifi/StationSettings.h>

TEST(WebConsole, ContactFiltersCombineTypeWithValidCoordinates) {
  ContactFilter all{-1,false}, located{2,true};
  EXPECT_TRUE(all.matches(3,false));
  EXPECT_FALSE(located.matches(1,true));
  EXPECT_FALSE(located.matches(2,false));
  EXPECT_TRUE(located.matches(2,true));
  EXPECT_FALSE(ContactFilter::located(0,0));
  EXPECT_TRUE(ContactFilter::located(0,-180000000));
  EXPECT_TRUE(ContactFilter::located(90000000,0));
  EXPECT_FALSE(ContactFilter::located(-90000001,0));
  EXPECT_FALSE(ContactFilter::located(0,180000001));
}

TEST(WebConsole, WifiTimeoutCountsFromLastRequestAcrossUptimeWrap) {
  WifiIdle timer;
  uint32_t start = UINT32_MAX-30000;
  int reads=0;
  auto battery=[&](){++reads;return 4100;};
  timer.wake(start);
  EXPECT_EQ(timer.poll(start,5,4100,battery),WifiIdle::None);
  timer.activity(start+240000);
  EXPECT_EQ(timer.poll(start+300000,5,4100,battery),WifiIdle::None);
  EXPECT_EQ(reads,0);
  EXPECT_EQ(timer.poll(start+540000,5,4100,battery),WifiIdle::Sleep);
  EXPECT_EQ(timer.poll(start+550000,5,4100,battery),WifiIdle::None);
  timer.wake(start+560000);
  EXPECT_EQ(timer.poll(start+560000,5,4100,battery),WifiIdle::Wake);
}

TEST(WebConsole, VoltageAndZeroTimeoutKeepWifiOnAndCanWakeIt) {
  WifiIdle timer;
  int mv=4101;
  auto voltage=[&](){return mv;};
  EXPECT_EQ(timer.poll(300000,5,4100,voltage),WifiIdle::None);
  mv=4099;
  EXPECT_EQ(timer.poll(302000,5,4100,voltage),WifiIdle::Sleep);
  mv=4110;
  EXPECT_EQ(timer.poll(304000,5,4100,voltage),WifiIdle::Wake);
  mv=3800;
  EXPECT_EQ(timer.poll(604000,5,4100,voltage),WifiIdle::Sleep);
  EXPECT_EQ(timer.poll(606000,0,4100,voltage),WifiIdle::Wake);
  EXPECT_EQ(timer.poll(1000000,0,4100,voltage),WifiIdle::None);
}

namespace {
class WifiSwitch : public ::testing::Test {
protected:
  StationSettings wifi;
  char reply[CLI_REPLY_MAX] = {};
  uint8_t saved = StationValues::On;
  bool writable = true;
  unsigned writes = 0;

  void SetUp() override {
    stationIdle() = WifiIdle();
    g_mock_millis = 0;
    wifi.minutes = 1;
  }

  bool command(const char* text) {
    return wifi.command(text, reply, [&] {
      ++writes;
      if (writable) saved = wifi.enabled;
      return writable;
    });
  }

  WifiIdle::Change poll(uint32_t now, int mv = 3800) {
    g_mock_millis = now;
    return wifi.poll([&] { return mv; });
  }
};

TEST_F(WifiSwitch, OnWakesIdleWithoutWritingAgainAndRestartsTimeout) {
  ASSERT_EQ(poll(60000), WifiIdle::Sleep);
  ASSERT_TRUE(command("set wifi on"));
  EXPECT_STREQ(reply, "OK - wifi on");
  EXPECT_EQ(writes, 0u);
  EXPECT_EQ(poll(60000), WifiIdle::Wake);
  EXPECT_EQ(poll(118000), WifiIdle::None);
  EXPECT_EQ(poll(120000), WifiIdle::Sleep);
}

TEST_F(WifiSwitch, OffPersistsAndBlocksVoltageAndNtpWakeUntilEnabled) {
  g_mock_millis = UINT32_MAX - 200;
  auto start = g_mock_millis;
  ASSERT_TRUE(command("set wifi off"));
  EXPECT_STREQ(reply, "OK - wifi off");
  EXPECT_EQ(saved, StationValues::Off);
  stationIdle().wake(start + 1);
  EXPECT_EQ(poll(start + 499, 4200), WifiIdle::None);
  ASSERT_TRUE(command("set wifi off"));
  EXPECT_EQ(writes, 1u);
  EXPECT_EQ(poll(start + 500), WifiIdle::Sleep);
  stationIdle().wake(start + 501);
  EXPECT_EQ(poll(start + 1000, 4200), WifiIdle::None);
  ASSERT_TRUE(command("set wifi on"));
  EXPECT_EQ(saved, StationValues::On);
  EXPECT_EQ(poll(start + 1000), WifiIdle::Wake);
}

TEST_F(WifiSwitch, ReenableCancelsPendingStopAndFailedSaveKeepsPreviousDecision) {
  ASSERT_TRUE(command("set wifi off"));
  ASSERT_TRUE(command("set wifi on"));
  EXPECT_EQ(poll(0), WifiIdle::Wake);
  EXPECT_EQ(poll(500), WifiIdle::None);
  writable = false;
  ASSERT_TRUE(command("set wifi off"));
  EXPECT_STREQ(reply, "Error saving wifi setting");
  EXPECT_EQ(wifi.enabled, StationValues::On);
  EXPECT_EQ(poll(1500), WifiIdle::None);
  EXPECT_EQ(saved, StationValues::On);
}

TEST_F(WifiSwitch, OnAfterDisabledBootAndFailureWhileDisabled) {
  saved = wifi.enabled = StationValues::Off;
  writable = false;
  ASSERT_TRUE(command("set wifi on"));
  EXPECT_EQ(poll(0), WifiIdle::None);
  EXPECT_EQ(saved, StationValues::Off);
  writable = true;
  ASSERT_TRUE(command("set wifi on"));
  EXPECT_EQ(poll(0), WifiIdle::Wake);
  EXPECT_EQ(saved, StationValues::On);
  EXPECT_FALSE(command("wifi wake"));
}
}
