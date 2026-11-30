#pragma once
#include "MeshWeb.h"

class WebLogin {
  struct Challenge {
    uint8_t nonce[24];
    uint32_t issued;
    bool pending;
  };
  Challenge slots[4] = {};
  unsigned next = 0;
  uint8_t secret[32] = {}, publicKey[32] = {};
  bool initialized = false;
  uint32_t deniedAt = 0;
  uint8_t failures = 0;

public:
  bool throttled(uint32_t now) const { return failures >= 5 && now - deniedAt < 30000; }
  void deny(uint32_t now) { if (failures < 5) ++failures; deniedAt = now; }
  void allow() { failures = 0; }
  using RandomBytes = bool (*)(uint8_t*, size_t);
  void expire(uint32_t now);
  bool issue(uint32_t now, RandomBytes random, JsonDocument& out);
  bool verify(uint32_t now, JsonObjectConst input, const WebCredentials& credentials,
              char (&matched)[16], const uint8_t* imageHash = nullptr);
};
