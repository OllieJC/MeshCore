#pragma once

#if defined(ENABLE_WIFI_INTERFACE) || defined(WEB_WIFI_STATION) || defined(WITH_MQTT_OBSERVER)
  #define MESH_HAS_WIFI_STATION 1
#else
  #define MESH_HAS_WIFI_STATION 0
#endif

#ifndef MESH_NTP
  #define MESH_NTP 0
#endif
#if MESH_NTP && (!defined(ESP32) || defined(WITH_MQTT_OBSERVER))
  #error "MESH_NTP requires ESP32 and exclusive ownership of SNTP"
#endif
