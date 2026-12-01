#pragma once
#include <helpers/ConfigSerializer.h>
#include "WifiIdle.h"

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif
#ifndef WIFI_PWD
#define WIFI_PWD ""
#endif

struct StationValues {
#ifndef WITH_MQTT_OBSERVER
  char ssid[33] = {}, password[64] = {};
  uint8_t enabled = 1;
  const char* network() const { return ssid[0] ? ssid : WIFI_SSID; }
  const char* key() const { return ssid[0] ? password : WIFI_PWD; }
#endif
  uint16_t minutes = WIFI_IDLE_MINUTES;
  uint16_t keepOnMv = WIFI_ALWAYS_ON_MV;
};

class StationSettings : public ConfigSerializer, public StationValues {
protected:
  void structure() override {
#ifndef WITH_MQTT_OBSERVER
    def("ssid", ssid, sizeof(ssid));
    def("pwd", password, sizeof(password));
    def("enabled", enabled);
#endif
    def("idle_min", minutes);
    def("keep_mv", keepOnMv);
  }
};
