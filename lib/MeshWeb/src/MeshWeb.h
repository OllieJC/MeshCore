#pragma once

#include <ArduinoJson.h>
#include "WebFirmware.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct WebCredentials {
  const char* password;
  uint32_t bluetoothPin;

  uint32_t epoch; // Zero until the node clock is usable.
  bool (*readSecret)(uint8_t (&out)[64]);

  bool formatPin(char (&pin)[16]) const {
    if (!bluetoothPin) return false;
    snprintf(pin, sizeof(pin), "%06lu", (unsigned long)bluetoothPin);
    return true;
  }

  void describeLogin(JsonDocument& out) const { out["bluetoothPinLogin"] = bluetoothPin != 0; }
};
// Called from the radio loop. api returns an error for the client or nullptr on success.
using WebApi = const char* (*)(const char* path, JsonObjectConst input, JsonDocument& output);
using GetWebCredentials = WebCredentials (*)();

bool meshWebUpdating();
void serveMeshWeb(GetWebCredentials getCredentials, WebApi api, const WebFirmware* firmware = nullptr);

#ifdef ESP32
void meshWebStartOTA();
#endif
