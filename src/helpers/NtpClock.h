#pragma once
#include "ntp/NtpClock.h"

// Compatibility for callers that initialise the clock and settings together.
namespace ntp {
inline void begin(KeyValueStore* prefs) {
  begin();
  loadPreferences(prefs);
}
}
