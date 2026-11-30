#pragma once
#include "KeyValueStore.h"

// Network services default to on for existing nodes. Only write changed settings.
class NetworkSetting {
  const char* key;
  KeyValueStore* prefs = nullptr;
public:
  bool enabled = true;
  explicit NetworkSetting(const char* key) : key(key) {}
  void load(KeyValueStore* store) {
    char value[4] = {};
    prefs = store;
    enabled = !store || !store->getByKey(key, value, sizeof(value)-1) || strcmp(value, "off") != 0;
  }
  bool set(bool on) {
    if (on == enabled) return true;
    if (!prefs || !prefs->setByKey(key, on ? "on" : "off")) return false;
    enabled = on;
    return true;
  }
};
