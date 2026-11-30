#pragma once
#include "MeshWeb.h"
#include "WebLoginCrypto.h"

class WebLogin {
  WebCrypt work = {};
  char entry[16] = {};
  bool checkingPin = false;
  uint32_t deniedAt = 0;
  uint8_t failures = 0;

public:
  enum Result { Pending, Denied, Accepted };
  bool throttled(uint32_t now) const { return failures >= 5 && now - deniedAt < 30000; }
  void deny(uint32_t now) { if (failures < 5) ++failures; deniedAt = now; }
  void allow() { failures = 0; }
  bool active() const { return entry[0] != 0; }
  void clear();
  bool start(const char* hash, const WebCredentials& credentials);
  Result step(const char* hash, const WebCredentials& credentials, char (&matched)[16]);
};
