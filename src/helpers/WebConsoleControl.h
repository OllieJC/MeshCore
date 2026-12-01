#pragma once
#include "WebConsoleConfig.h"
#include "CliCommand.h"

#if MESH_WEB && MESH_HAS_WIFI_STATION
bool meshWebSendingWifiReply();
#else
inline bool meshWebSendingWifiReply() { return false; }
#endif

class KeyValueStore;
#if MESH_WEB
void meshWebLoadPreferences(KeyValueStore* prefs);
bool meshWebCommand(const char* command, char* reply);
#else
inline void meshWebLoadPreferences(KeyValueStore*) {}
inline bool meshWebCommand(const char* command, char* reply) {
  if (strcmp(command, "web") && !cliCommandValue(command, "set web")) return false;
  strcpy(reply, "Web console not included in this build");
  return true;
}
#endif
