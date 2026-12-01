#pragma once
#include <helpers/MultiSerialInterface.h>
#include <string.h>

inline bool canSetAdminPassword(InterfaceType input) {
  return input == InterfaceType::USB || input == InterfaceType::Bluetooth;
}

template<class Companion>
bool handleAdminPassword(Companion& mesh, const char* cmd, char* reply) {
  if (!strcmp(cmd, "password")) {
    strcpy(reply, "Usage: password <value> (1 to 15 bytes)");
    return true;
  }
  if (strncmp(cmd, "password ", 9)) return false;
  auto& password = mesh.getNodePrefs()->password;
  const char* value = cmd + 9;
  if (!*value || strlen(value) >= sizeof(password)) {
    strcpy(reply, "Error: enter 1 to 15 bytes");
    return true;
  }
  char previous[sizeof(password)];
  memcpy(previous, password, sizeof(previous));
  strcpy(password, value);
  if (mesh.savePrefsChecked()) {
    strcpy(reply, "OK");
  } else {
    memcpy(password, previous, sizeof(previous));
    strcpy(reply, "Error: could not save password");
  }
  return true;
}
