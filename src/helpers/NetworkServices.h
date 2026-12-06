#pragma once

#include "NetworkSetting.h"
#include "WebConsoleControl.h"
#if MESH_NTP
#include "ntp/NtpClock.h"
#endif
#if defined(ETHERNET_ENABLED) || MESH_HAS_WIFI_STATION
#include "NetworkInterfaces.h"
#endif
#if MESH_HAS_WIFI_STATION
#include "wifi/StationSettings.h"
#include <WiFi.h>
#endif

#ifdef MQTT_OBSERVER_MANAGES_WIFI
inline BootNetworkSetting& observerNtp() { static BootNetworkSetting ntp("ntp"); return ntp; }
#endif

template<class Prefs>
void loadNetworkPreferences(Prefs& prefs) {
  auto* store = prefs.getCustom();
  meshWebLoadPreferences(store);
#if MESH_NTP
  ntp::begin();
  ntp::loadPreferences(store);
#elif defined(MQTT_OBSERVER_MANAGES_WIFI)
  observerNtp().load(store);
#endif
#if defined(ETHERNET_ENABLED) && !defined(ETHERNET_USE_ESP32_EMAC)
  bootEthernet().load(store);
#endif
}

#if MESH_HAS_WIFI_STATION
template<class Save>
bool stationCommand(const char* cmd, char* reply, StationSettings& wifi, Save save) {
  if (!strcmp(cmd, "wifi")) {
    const bool connected = wifi.enabled && WiFi.status() == WL_CONNECTED;
    const char* status = !wifi.enabled ? "off" : connected ? "on, connected" :
                         stationIdle().asleep() ? "on, idle" : "on, disconnected";
    snprintf(reply, CLI_REPLY_MAX, "Wi-Fi %s%s%s", status, connected ? ", " : "",
             connected ? WiFi.localIP().toString().c_str() : "");
    return true;
  }
  return wifi.command(cmd, reply, save);
}
#endif

inline bool networkCommand(const char* cmd, char* reply) {
  if (meshWebCommand(cmd, reply)) return true;
#if MESH_NTP
  if (ntp::handleCommand(cmd, reply, CLI_REPLY_MAX)) return true;
#elif defined(MQTT_OBSERVER_MANAGES_WIFI)
  auto& ntp = observerNtp();
  if (!strcmp(cmd, "ntp")) {
    snprintf(reply, CLI_REPLY_MAX, "NTP %s%s", ntp.active ? "on (MQTT observer)" : "off", ntp.pending());
    return true;
  }
  if (ntp.command(cmd, reply, " (applies at boot)")) return true;
#else
  if (!strcmp(cmd, "ntp") || cliCommandValue(cmd, "set ntp")) { strcpy(reply, "NTP not included in this build"); return true; }
#endif
#if defined(ETHERNET_ENABLED) && !defined(ETHERNET_USE_ESP32_EMAC)
  auto& eth = bootEthernet();
  if (!strcmp(cmd, "eth") || !strcmp(cmd, "eth.status")) {
    IPAddress ip = eth.active ? ethernetAddress() : IPAddress();
    if (ip == IPAddress()) {
      snprintf(reply, CLI_REPLY_MAX, "Ethernet %s%s", eth.active ? "on, disconnected" : "off", eth.pending());
    } else {
#if defined(ETHERNET_USE_RAK13800)
      const unsigned port = ethernetListeningPort().load();
#elif defined(ETHERNET_TCP_PORT)
      const unsigned port = ETHERNET_TCP_PORT;
#else
      const unsigned port = 5000;
#endif
      snprintf(reply, CLI_REPLY_MAX, "Ethernet on, %u.%u.%u.%u:%u%s", ip[0], ip[1], ip[2], ip[3], port, eth.pending());
    }
    return true;
  }
  if (eth.command(cmd, reply, " (applies at boot)")) return true;
#elif !defined(ETHERNET_ENABLED)
  if (!strcmp(cmd, "eth") || !strcmp(cmd, "eth.status") || cliCommandValue(cmd, "set eth")) {
    strcpy(reply, "Ethernet not included in this build");
    return true;
  }
#endif
#if !MESH_HAS_WIFI_STATION
  if (!strcmp(cmd, "wifi") || cliCommandValue(cmd, "set wifi")) { strcpy(reply, "Wi-Fi station not included in this build"); return true; }
#endif
  return false;
}
