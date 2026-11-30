#pragma once
#include <stdint.h>

// Only the mesh loop schedules work and consumes driver results.
class EthernetWatch {
  static constexpr uint32_t interval = 60000;
  uint32_t next = 0;
  bool running = false, restart = false, scheduled = false;
public:
  enum Action { None, Start, Stop };
  void schedule(uint32_t when, bool cycle = false) { next = when; restart = cycle; scheduled = true; }
  bool due(uint32_t now) const { return (int32_t)(now - next) >= 0; }

  Action check(uint32_t now, bool enabled, bool started) {
    scheduled = false;
    next = now + interval;
    if ((running || started) && (!enabled || restart)) return Stop;
    restart = false;
    return enabled && !started ? Start : None;
  }
  void completed(uint32_t now, Action action, bool success) {
    if (success) running = action == Start;
    if (success && action == Stop) {
      // Let the stop event reach Arduino before deciding whether to start again.
      restart = false;
      if (!scheduled || due(now + 250)) next = now + 250;
    } else if (!scheduled) {
      next = now + interval;
    }
  }
};
