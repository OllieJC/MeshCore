#pragma once
#include "NetworkConfig.h"

#ifndef MESH_WEB
  #if defined(ETHERNET_ENABLED) || MESH_HAS_WIFI_STATION
    #define MESH_WEB 1
  #else
    #define MESH_WEB 0
  #endif
#endif

#ifndef MESH_WEB_TLS
  #define MESH_WEB_TLS 0
#endif
#if MESH_WEB && MESH_WEB_TLS && !defined(ESP32)
  #error "The HTTPS console requires an ESP32"
#endif
