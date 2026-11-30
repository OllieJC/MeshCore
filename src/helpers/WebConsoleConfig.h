#pragma once

#ifndef MESH_WEB
  #if defined(ETHERNET_ENABLED) || defined(ENABLE_WIFI_INTERFACE) || defined(WITH_MQTT_OBSERVER) || defined(WEB_WIFI_STATION)
    #define MESH_WEB 1
  #else
    #define MESH_WEB 0
  #endif
#endif
