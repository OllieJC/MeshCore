#pragma once
#include <stdint.h>

// Timing and state live in the mesh loop. No background task or link polling.
class EthernetWatch {
  uint32_t next = 0;
  bool running = false, restart = false;
public:
  enum Action { None, Start, Stop };
  void schedule(uint32_t when, bool cycle = false) { next = when; restart = cycle; }
  bool due(uint32_t now) const { return (int32_t)(now - next) >= 0; }

  Action check(uint32_t now, bool enabled, bool started) {
    next = now + 5000;
    if ((running || started) && (!enabled || restart)) return Stop;
    restart = false;
    return enabled && !started ? Start : None;
  }
  void completed(uint32_t now, Action action, bool success) {
    if (!success) {
      next = now + 30000;
      return;
    }
    running = action == Start;
    restart = false;
    next = now + (running ? 5000 : 250);
  }
};
