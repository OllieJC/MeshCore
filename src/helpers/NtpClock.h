#pragma once

#include <stddef.h>
#include <MeshCore.h>

class KeyValueStore;

namespace ntp {

struct LastReply {
  uint32_t received = 0;

  void accept(mesh::RTCClock& clock, uint32_t epoch) {
    received = epoch;
    if (clock.getCurrentTime() != epoch) clock.setCurrentTime(epoch);
  }
};

// Owns the ESP32 SNTP client. Call before starting the network to accept DHCP servers.
void begin(KeyValueStore* prefs);
bool isEnabled();
bool requestSync();
uint32_t replyCount();

void loop(mesh::RTCClock& clock);

bool handleCommand(const char* command, char* reply, size_t replySize);

}
