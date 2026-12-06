#pragma once

namespace nodeweb {
const char* wifiSettings(JsonObjectConst in, JsonDocument& out) {
  StationValues& wifi = the_mesh.getNodePrefs()->wifi;
  if ((!in["minutes"].isNull() && !in["minutes"].is<uint16_t>()) ||
      (!in["keepOnMv"].isNull() && (!in["keepOnMv"].is<uint16_t>() || in["keepOnMv"].as<unsigned>() == 0)))
    return "Invalid Wi-Fi timeout or voltage";
  JsonString ssid = in["ssid"].as<JsonString>(), password = in["password"].as<JsonString>();
  if ((!in["ssid"].isNull() && (!ssid || !ssid.size() || ssid.size() > 32 || strlen(ssid.c_str()) != ssid.size())) ||
      (!in["password"].isNull() && (!password || password.size() > 63 || strlen(password.c_str()) != password.size() ||
                                    (password.size() && password.size() < 8))))
    return "Use a 1–32 byte SSID and an empty or 8–63 byte password";

  const StationValues previous = wifi;
#ifndef MQTT_OBSERVER_MANAGES_WIFI
  String effective = wifi.network();
#ifdef WEB_WIFI_STATION
  if (!effective.length()) effective = WiFi.SSID();
#endif
  if (ssid || password) {
    if (!ssid && !effective.length()) return "Enter the network SSID";
    // Capture the effective key before switching from build or SDK credentials.
    if (password) strcpy(wifi.password, password.c_str());
    else if (!wifi.ssid[0]) {
      String current = wifi.key();
#ifdef WEB_WIFI_STATION
      if (!wifi.network()[0]) current = WiFi.psk();
#endif
      current.toCharArray(wifi.password, sizeof(wifi.password));
    }
    strcpy(wifi.ssid, ssid ? ssid.c_str() : effective.c_str());
    effective = wifi.ssid;
  }
  out["ssid"] = effective;
#endif
  if (in.size()) {
    wifi.minutes = in["minutes"] | wifi.minutes;
    wifi.keepOnMv = in["keepOnMv"] | wifi.keepOnMv;
    if (!the_mesh.savePrefsChecked()) {
      wifi = previous;
      return "Could not save Wi-Fi settings";
    }
    stationIdle().activity(millis());
  }
#ifdef MQTT_OBSERVER_MANAGES_WIFI
  char network[33];
  the_mesh.observer().webNetwork(network, ssid.c_str(), password.c_str());
  out["ssid"] = String(network);
#endif
  out["minutes"] = wifi.minutes;
  out["keepOnMv"] = wifi.keepOnMv;
  return nullptr;
}
}
