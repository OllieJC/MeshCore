#pragma once
#include <helpers/NetworkConfig.h>
#include <helpers/ConfigSerializer.h>
#include <helpers/NetworkSetting.h>
#include <helpers/WebConsoleControl.h>
#include "WifiIdle.h"

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PWD
#define WIFI_PWD ""
#endif

struct StationValues {
#ifndef MQTT_OBSERVER_MANAGES_WIFI
  char ssid[33] = {}, password[64] = {};
  const char* network() const { return ssid[0] ? ssid : WIFI_SSID; }
  const char* key() const { return ssid[0] ? password : WIFI_PWD; }
#endif
  enum : uint8_t { Off, On, OnDemand };
#ifdef MQTT_OBSERVER_MANAGES_WIFI
  uint8_t enabled = OnDemand;  // Follow broker and OTA demand until explicitly set.
#else
  uint8_t enabled = On;
#endif
  uint16_t minutes = WIFI_IDLE_MINUTES;
  uint16_t keepOnMv = WIFI_ALWAYS_ON_MV;
};

class StationSettings : public ConfigSerializer, public StationValues {
public:
  template<class Save>
  bool command(const char* cmd, char* reply, Save save) {
    return setNetworkCommand(cmd, "wifi", reply, [&](bool on) {
      if (enabled != uint8_t(on)) {
        const uint8_t previous = enabled;
        enabled = on;
        if (!save()) {
          enabled = previous;
          return false;
        }
      } else if (!on) return true;
      stationIdle().setEnabled(on, millis());
      return true;
    });
  }

#ifdef MQTT_OBSERVER_MANAGES_WIFI
  uint8_t modeFor(WifiIdle::Change change) const {
    return enabled == On && change == WifiIdle::Sleep ? uint8_t(OnDemand) : enabled;
  }
#endif

  template<class ReadVoltage>
  WifiIdle::Change poll(ReadVoltage readVoltage) const {
    if (!enabled && stationIdle().switchPending() && meshWebSendingWifiReply()) return WifiIdle::None;
    return stationIdle().poll(millis(), minutes, keepOnMv, readVoltage, enabled);
  }
protected:
  void structure() override {
#ifndef MQTT_OBSERVER_MANAGES_WIFI
    def("ssid", ssid, sizeof(ssid));
    def("pwd", password, sizeof(password));
#endif
    def("enabled", enabled);
    def("idle_min", minutes);
    def("keep_mv", keepOnMv);
  }
};
