#pragma once
#include <stdint.h>

#ifndef WIFI_IDLE_MINUTES
#define WIFI_IDLE_MINUTES 5
#endif
#ifndef WIFI_ALWAYS_ON_MV
#define WIFI_ALWAYS_ON_MV 4100
#endif

class WifiIdle {
public:
  enum Change { None, Sleep, Wake };

private:
  Change requested = None;
  uint32_t lastRequest = 0, nextSample = 0;
  bool sleeping = false, wakeRequested = false;
public:
  bool switchPending() const { return requested != None; }
  bool asleep() const { return sleeping && requested != Wake; }
  void activity(uint32_t now) { lastRequest = now; }
  void wake(uint32_t now) {
    if (requested == Sleep) return;
    activity(now);
    wakeRequested = true;
    nextSample = now;
  }

  void setEnabled(bool on, uint32_t now) {
    requested = on ? Wake : Sleep;
    // Give the web or companion TCP terminal time to send its acknowledgement.
    nextSample = on ? now : now + 500;
  }

  template<class ReadVoltage>
  Change poll(uint32_t now, uint16_t minutes, uint16_t threshold, ReadVoltage readVoltage, bool enabled = true) {
    if (int32_t(now - nextSample) < 0) return None;
    if (requested != None) {
      Change change = requested;
      requested = None;
      sleeping = change == Sleep;
      wakeRequested = false;
      activity(now);
      return change;
    }
    if (!enabled) return None;
    nextSample = now + 2000;
    const bool explicitWake = wakeRequested;
    wakeRequested = false;
    if (!sleeping && (!minutes || now - lastRequest < uint32_t(minutes) * 60000)) return None;
    const bool keepOn = !minutes || explicitWake || readVoltage() > threshold;
    if (sleeping && keepOn) {
      sleeping = false;
      activity(now);
      return Wake;
    }
    if (!sleeping && !keepOn) {
      sleeping = true;
      return Sleep;
    }
    return None;
  }
};

// HTTP, the companion TCP port and power management all run on the mesh loop.
inline WifiIdle& stationIdle() { static WifiIdle timer; return timer; }
