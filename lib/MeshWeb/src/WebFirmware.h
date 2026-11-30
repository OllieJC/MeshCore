#pragma once
#include <stddef.h>
#include <stdint.h>

// Each backend writes the inactive image. finish() verifies and selects it for boot.
struct WebFirmware {
  const char* target;
  size_t (*capacity)();
  bool (*begin)(size_t size, const uint8_t sha[32], char* error);
  bool (*write)(uint8_t* bytes, size_t size);
  bool (*finish)();
  void (*cancel)();
  void (*reboot)();
};

// Match a complete NUL-terminated build target even across socket reads.
// Older ESP32 repeater images already contain their PlatformIO environment name.
class FirmwareTargetCheck {
  uint8_t recent[96];
  size_t next = 0, seen = 0;
  bool found = false;
public:
  static bool espAppHeader(size_t offset, const uint8_t* bytes, size_t count);
  void reset() { next = seen = 0; found = false; }
  bool matched() const { return found; }
  void feed(const uint8_t* bytes, size_t count, const char* target);
};
