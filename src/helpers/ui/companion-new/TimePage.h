#pragma once

#include <stdio.h>
#include <time.h>
#include <MeshCore.h>
#include <helpers/ui/DisplayDriver.h>
#include "../../../../examples/simple_repeater/BuildEpoch.h"

namespace timepage {

class Snapshot {
  bool waiting = false;
  uint32_t repliesAtPress = 0;

public:
  uint32_t utc = 0;
  float offset = 0;
  bool ntpEnabled = false;

  void open(mesh::RTCClock& clock, float offsetHours, bool enabled) {
    utc = clock.getCurrentTime();
    offset = offsetHours;
    ntpEnabled = enabled;
    waiting = false;
  }

  void syncRequested(uint32_t replies) {
    waiting = true;
    repliesAtPress = replies;
  }

  bool update(mesh::RTCClock& clock, float offsetHours, bool enabled, uint32_t replies) {
    if (waiting && enabled && replies != repliesAtPress) {
      open(clock, offsetHours, enabled);
      return true;
    }
    if (enabled == ntpEnabled) return false;
    ntpEnabled = enabled;
    waiting = false;
    return true;
  }
};

inline void draw(DisplayDriver& display, uint32_t utc, float offsetHours, bool ntpEnabled) {
  const int center = display.width() / 2;
  const bool compact = display.height() < 112;
  char text[20];
  display.setColor(UIColor::primary_txt);
  display.setTextSize(1);
  if (offsetHours == 0) {
    display.drawTextCentered(center, compact ? 19 : 32, "Time (UTC)");
  } else {
    snprintf(text, sizeof(text), "Time (UTC%+g)", offsetHours);
    display.drawTextCentered(center, compact ? 19 : 32, text);
  }

  const int64_t localSeconds = int64_t(utc) + int32_t(offsetHours * 3600);
  const time_t local = localSeconds;
  struct tm calendar;
  if (utc >= meshclock::buildEpoch() && local == localSeconds && gmtime_r(&local, &calendar)) {
    strftime(text, sizeof(text), "%H:%M", &calendar);
    display.setTextSize(compact ? 1 : 3);
    display.drawTextCentered(center, compact ? 30 : 58, text);
    strftime(text, sizeof(text), "%Y-%m-%d", &calendar);
    display.setTextSize(1);
    display.drawTextCentered(center, compact ? 41 : 78, text);
  } else {
    display.drawTextCentered(center, compact ? 34 : 64, "Time not set");
  }

  if (ntpEnabled) {
    display.setTextSize(1);
    display.setColor(UIColor::secondary_txt);
    display.drawTextCentered(center, compact ? 53 : 101, "ntp sync: long press");
  }
}

}
