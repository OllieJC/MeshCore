#pragma once

#if defined(WITH_MQTT_OBSERVER) && !defined(MQTT_OBSERVER_SHARED_NETWORK)
  #define MQTT_OBSERVER_MANAGES_WIFI 1
#endif

#if defined(ENABLE_WIFI_INTERFACE) || defined(WEB_WIFI_STATION) || defined(MQTT_OBSERVER_MANAGES_WIFI)
  #define MESH_HAS_WIFI_STATION 1
#else
  #define MESH_HAS_WIFI_STATION 0
#endif

#ifndef MESH_NTP
  #define MESH_NTP 0
#endif
#if MESH_NTP && defined(MQTT_OBSERVER_MANAGES_WIFI)
  #error "The MQTT observer manages its own network clock"
#endif
#if MESH_NTP && !defined(ESP32) && !(defined(RP2040_PLATFORM) && MESH_HAS_WIFI_STATION) && !(defined(NRF52_PLATFORM) && defined(ETHERNET_USE_RAK13800))
  #error "MESH_NTP requires ESP32, Pico W Wi-Fi or RAK13800 Ethernet"
#endif
