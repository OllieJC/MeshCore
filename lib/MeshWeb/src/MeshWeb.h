#pragma once

#include <ArduinoJson.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct WebCredentials {
  const char* password;
  uint32_t bluetoothPin;

  bool matches(const char* entry) const {
    if (!entry || !*entry) return false;
    if (password && *password && !strcmp(entry, password)) return true;
    if (!bluetoothPin) return false;
    char pin[12];
    snprintf(pin, sizeof(pin), "%06lu", (unsigned long)bluetoothPin);
    return !strcmp(entry, pin);
  }

  void describeLogin(JsonDocument& out) const { out["bluetoothPinLogin"] = bluetoothPin != 0; }
};
// Called from the radio loop. api returns an error for the client or nullptr on success.
using WebApi = const char* (*)(const char* path, JsonObjectConst input, JsonDocument& output);
using GetWebCredentials = WebCredentials (*)();

void serveMeshWeb(GetWebCredentials getCredentials, WebApi api);

#ifdef ESP32
void meshWebStartOTA();
#endif
