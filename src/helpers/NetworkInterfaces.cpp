#include "WebConsoleConfig.h"
#if MESH_WEB || MESH_NTP || MESH_HAS_WIFI_STATION || defined(ETHERNET_ENABLED)
#include "NetworkInterfaces.h"
#include "NetworkSetting.h"
#if defined(ETHERNET_USE_RAK13800)
#include <RAK13800_W5100S.h>
#elif defined(ETHERNET_USE_ESP32_EMAC) || defined(ETHERNET_USE_ARDUINO_ETH)
#include <ETH.h>
#elif defined(ETHERNET_USE_CH390)
#include <ESP32_CH390.h>
#endif
#if (defined(ESP32) || defined(RP2040_PLATFORM)) && (!defined(ETHERNET_USE_ARDUINO_ETH) || MESH_HAS_WIFI_STATION)
#include <WiFi.h>
#define MESH_QUERY_WIFI_STATUS 1
#endif

#if defined(ETHERNET_ENABLED)
IPAddress ethernetAddress() {
#if defined(ETHERNET_USE_RAK13800)
  if (!ethernetListeningPort().load()) return IPAddress();
  return Ethernet.linkStatus() == LinkOFF ? IPAddress() : Ethernet.localIP();
#elif defined(ETHERNET_USE_ESP32_EMAC) || defined(ETHERNET_USE_ARDUINO_ETH)
  return ETH.linkUp() ? ETH.localIP() : IPAddress();
#elif defined(ETHERNET_USE_CH390)
  return bootEthernet().active && CH390.linkUp() ? CH390.localIP() : IPAddress();
#else
#error "Select the Ethernet driver for this build"
#endif
}
#endif

bool networkReady() {
#ifdef ETHERNET_ENABLED
  if (ethernetAddress() != IPAddress()) return true;
#endif
#if MESH_QUERY_WIFI_STATUS
  return WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress();
#else
  return false;
#endif
}
#endif
