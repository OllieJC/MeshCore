#pragma once

#include <ArduinoJson.h>

// Called from the radio loop. api returns an error for the client or nullptr on success.
using WebApi = const char* (*)(const char* path, JsonObjectConst input, JsonDocument& output);
using WebAuth = bool (*)(const char* credential);

void serveMeshWeb(WebAuth authenticate, WebApi api);

#ifdef ESP32
void meshWebStartOTA();
#endif
