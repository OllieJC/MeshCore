#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

inline bool webCredentialMatches(const char* entry, const char* password, uint32_t activePin) {
  if (!entry || !*entry) return false;
  if (password && *password && !strcmp(entry, password)) return true;
  if (!activePin) return false;
  char pin[12];
  snprintf(pin, sizeof(pin), "%06lu", (unsigned long)activePin);
  return !strcmp(entry, pin);
}

class WebSession {
  char token[33] = {};
  char credential[16] = {};
  uint32_t issued = 0, deniedAt = 0;
  uint8_t failures = 0;
public:
  bool throttled(uint32_t now) const { return failures >= 5 && now - deniedAt < 30000; }
  void deny(uint32_t now) { if (failures < 5) ++failures; deniedAt = now; }
  const char* create(const uint8_t (&random)[16], uint32_t now, const char* entry) {
    if (!*entry || strlen(entry) >= sizeof(credential)) return nullptr;
    strcpy(credential, entry);
    const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(random); ++i) {
      token[i * 2] = hex[random[i] >> 4];
      token[i * 2 + 1] = hex[random[i] & 15];
    }
    failures = 0;
    issued = now;
    return token;
  }
  void expire(uint32_t now) { if (*token && now - issued >= 3600000) clear(); }
  void clear() { memset(credential, 0, sizeof(credential)); token[0] = 0; }
  const char* loginKey() const { return credential; }
  bool accepts(const char* candidate) const { return *token && strcmp(candidate, token) == 0; }
};
