#pragma once
#include "KeyValueStore.h"
#include <stdio.h>
#include "CliCommand.h"

template<class Save>
bool setNetworkCommand(const char* command, const char* name, char* reply, Save save, const char* suffix = "") {
  if (strncmp(command, "set ", 4)) return false;
  const char* value = cliCommandValue(command + 4, name);
  if (!value) return false;
  if (strcmp(value, "on") && strcmp(value, "off"))
    snprintf(reply, CLI_REPLY_MAX, "Usage: set %s on|off", name);
  else if (!save(!strcmp(value, "on")))
    snprintf(reply, CLI_REPLY_MAX, "Error saving %s setting", name);
  else
    snprintf(reply, CLI_REPLY_MAX, "OK - %s %s%s", name, value, suffix);
  return true;
}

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
  bool command(const char* cmd, char* reply, const char* suffix = "") {
    return setNetworkCommand(cmd, key, reply, [this](bool on) { return set(on); }, suffix);
  }
  bool set(bool on) {
    if (on == enabled) return true;
    if (!prefs || !prefs->setByKey(key, on ? "on" : "off")) return false;
    enabled = on;
    return true;
  }
};

// Some drivers only provide a boot-time initializer. Keep the active state
// distinct from the operator's saved choice until the next boot.
class BootNetworkSetting : public NetworkSetting {
public:
  using NetworkSetting::NetworkSetting;
  bool active = true;  // Written once, before starting any worker.
  void load(KeyValueStore* prefs) { NetworkSetting::load(prefs); active = enabled; }
  const char* pending() const { return enabled == active ? "" : " (change pending reboot)"; }
};
#if defined(ETHERNET_ENABLED) && !defined(ETHERNET_USE_ESP32_EMAC)
inline BootNetworkSetting& bootEthernet() { static BootNetworkSetting eth("eth"); return eth; }
#endif
