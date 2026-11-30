#pragma once
#include "WebConsoleConfig.h"
#include <string.h>

class KeyValueStore;
#if MESH_WEB
void meshWebLoadPreferences(KeyValueStore* prefs);
bool meshWebCommand(const char* command, char* reply);
#else
inline void meshWebLoadPreferences(KeyValueStore*) {}
inline bool meshWebCommand(const char* command, char* reply) {
  if (strcmp(command, "web") != 0) return false;
  strcpy(reply, "Web console not included in this build");
  return true;
}
#endif
