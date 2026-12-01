#include <gtest/gtest.h>
#include "../../examples/network_console/ContactFilter.h"
#include <helpers/wifi/WifiIdle.h>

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
