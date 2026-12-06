#include <gtest/gtest.h>
#include <cstdlib>
#include <string>
#include <vector>
#include <helpers/ui/companion-new/TimePage.h>

ColorVal UIColor::primary_txt = 0;
ColorVal UIColor::secondary_txt = 0;

namespace {
class TimeDisplay : public DisplayDriver {
public:
  std::vector<std::string> lines;
  explicit TimeDisplay(int height = 128) : DisplayDriver(128, height) {}
  bool isOn() override { return true; }
  void turnOn() override {}
  void turnOff() override {}
  void clear() override {}
  void startFrame(ColorVal) override {}
  void endFrame() override {}
  void setTextSize(int) override {}
  void setColor(ColorVal) override {}
  void setCursor(int, int y) override { EXPECT_GE(y, 17); EXPECT_LE(y + 8, height()); }
  uint16_t getTextWidth(const char*) override { return 0; }
  void print(const char* text) override { lines.emplace_back(text); }
  void fillRect(int, int, int, int) override {}
  void drawRect(int, int, int, int) override {}
  void drawXbm(int, int, const uint8_t*, int, int) override {}
};

const int nextYear = std::atoi(__DATE__ + 7) + 1;
const uint32_t newYear = meshclock::daysFromCivil(nextYear, 1, 1) * 86400;

class CountingClock : public mesh::RTCClock {
public:
  uint32_t now = newYear - 60;
  unsigned reads = 0;
  uint32_t getCurrentTime() override { ++reads; return now; }
  void setCurrentTime(uint32_t time) override { now = time; }
};

TEST(TimePage, IdleAcrossMidnightHoldsDateAndTimeUntilReopened) {
  CountingClock clock;
  timepage::Snapshot page;
  page.open(clock, 0, true);
  for (unsigned minute = 1; minute <= 10; ++minute) {
    clock.now += 60;
    // Include unsolicited NTP replies during the wait.
    EXPECT_FALSE(page.update(clock, 0, true, minute));
  }
  TimeDisplay before, after;
  timepage::draw(before, page.utc, page.offset, page.ntpEnabled);
  EXPECT_EQ(before.lines.at(1), "23:59");
  EXPECT_EQ(before.lines.at(2), std::to_string(nextYear - 1) + "-12-31");
  EXPECT_EQ(clock.reads, 1u);
  page.open(clock, 0, true);
  timepage::draw(after, page.utc, page.offset, page.ntpEnabled);
  EXPECT_EQ(after.lines.at(1), "00:09");
  EXPECT_EQ(after.lines.at(2), std::to_string(nextYear) + "-01-01");
  EXPECT_EQ(clock.reads, 2u);
}

TEST(TimePage, ManualSyncSamplesOnlyOnFirstAcceptedReply) {
  CountingClock clock;
  timepage::Snapshot page;
  page.open(clock, 0, true);
  page.syncRequested(2);
  clock.now = newYear - 180;  // NTP can correct the clock backwards.
  EXPECT_FALSE(page.update(clock, 0, true, 2));
  EXPECT_EQ(clock.reads, 1u);
  EXPECT_TRUE(page.update(clock, 0, true, 3));
  EXPECT_EQ(page.utc, newYear - 180);
  clock.now += 600;
  EXPECT_FALSE(page.update(clock, 0, true, 4));
  EXPECT_EQ(clock.reads, 2u);
}

TEST(TimePage, DisablingNtpOrReopeningCancelsPendingScreenUpdate) {
  CountingClock clock;
  timepage::Snapshot page;
  page.open(clock, 0, true);
  page.syncRequested(1);
  ++clock.now;
  EXPECT_TRUE(page.update(clock, 0, false, 1));
  EXPECT_FALSE(page.ntpEnabled);
  EXPECT_TRUE(page.update(clock, 0, true, 1));
  EXPECT_FALSE(page.update(clock, 0, true, 2));
  EXPECT_EQ(clock.reads, 1u);
  page.syncRequested(2);
  page.open(clock, 0, true);
  EXPECT_FALSE(page.update(clock, 0, true, 3));
  EXPECT_EQ(clock.reads, 2u);
}

TEST(TimePage, PositiveOffsetWrapsForwardAndOffersSync) {
  TimeDisplay display;
  timepage::draw(display, newYear - 60, 2, true);
  EXPECT_EQ(display.lines, (std::vector<std::string>{
    "Time (UTC+2)", "01:59", std::to_string(nextYear) + "-01-01", "ntp sync: long press"}));
}

TEST(TimePage, FractionalOffsetSurvivesTheSnapshot) {
  CountingClock clock;
  timepage::Snapshot page;
  page.open(clock, 5.75f, false);
  TimeDisplay display;
  timepage::draw(display, page.utc, page.offset, page.ntpEnabled);
  EXPECT_EQ(display.lines.at(0), "Time (UTC+5.75)");
  EXPECT_EQ(display.lines.at(1), "05:44");
}

TEST(TimePage, NegativeOffsetWrapsBackAndDisabledNtpHidesAction) {
  TimeDisplay display;
  timepage::draw(display, newYear + 60, -5, false);
  EXPECT_EQ(display.lines, (std::vector<std::string>{
    "Time (UTC-5)", "19:01", std::to_string(nextYear - 1) + "-12-31"}));
}

TEST(TimePage, TimeAndSyncPromptFitAShortDisplay) {
  TimeDisplay display(64);
  timepage::draw(display, newYear, 0, true);
  ASSERT_EQ(display.lines.size(), 4u);
  EXPECT_EQ(display.lines.back(), "ntp sync: long press");
}

TEST(TimePage, UnsetClockCanStillRequestSync) {
  TimeDisplay display;
  timepage::draw(display, 0, 0, true);
  EXPECT_EQ(display.lines, (std::vector<std::string>{"Time (UTC)", "Time not set", "ntp sync: long press"}));
}
}
