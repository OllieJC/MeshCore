#pragma once
#include "NetworkConfig.h"

bool networkReady();

#if defined(ETHERNET_ENABLED)
#include <IPAddress.h>
IPAddress ethernetAddress();
#if defined(ETHERNET_USE_RAK13800)
#include <atomic>
// DHCP owns the SPI controller until the listener publishes its port.
inline std::atomic<uint16_t>& ethernetListeningPort() {
  static std::atomic<uint16_t> port{0};
  return port;
}
#endif
#endif
