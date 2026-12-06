#include <helpers/NetworkConfig.h>
#if MESH_NTP

#include "NtpClock.h"
#include <Arduino.h>
#include <RTClib.h>
#include <ctype.h>
#include <helpers/NetworkInterfaces.h>
#include <helpers/NetworkSetting.h>
#if MESH_HAS_WIFI_STATION
#include <helpers/wifi/WifiIdle.h>
#endif

#if defined(NRF52_PLATFORM)
#include <RAK13800_W5100S.h>
#include <Dns.h>
#include <Adafruit_nRFCrypto.h>
#else
#if defined(ETHERNET_USE_ARDUINO_ETH)
#include <NetworkUdp.h>
#else
#include <WiFiUdp.h>
#endif
#include <atomic>
#include <lwip/dns.h>
#include <sys/time.h>
#if defined(ESP32)
#include <esp_netif.h>
// lookup() runs on the lwIP thread. Use the raw getter there, not IDF 5's
// compatibility wrapper which posts the call back to that same thread.
#define ESP_LWIP_COMPONENT_BUILD
#include <esp_sntp.h>
#undef ESP_LWIP_COMPONENT_BUILD
#include <lwip/apps/sntp.h>
#include <lwip/tcpip.h>
#elif defined(RP2040_PLATFORM)
#include <lwip_wrap.h>
#endif
#endif

#ifndef NTP_SYNC_INTERVAL_MS
#ifdef CONFIG_LWIP_SNTP_UPDATE_DELAY
#define NTP_SYNC_INTERVAL_MS CONFIG_LWIP_SNTP_UPDATE_DELAY
#else
#define NTP_SYNC_INTERVAL_MS (3UL * 60 * 60 * 1000)
#endif
#endif

namespace {
constexpr char fallbackHost[] = "pool.ntp.org";
constexpr uint16_t port = 123;
constexpr uint32_t retryMs = 30000;
constexpr uint32_t pending = UINT32_MAX;
enum Phase { Idle, Resolving, Waiting };
Phase phase = Idle;
NetworkSetting setting("ntp");
uint32_t acceptedReplies = 0;
bool online = false;
uint32_t nextPoll = 0, nextAttempt = 0;
uint32_t minimumEpoch, maximumEpoch;
IPAddress server;
ntp::Cookie cookie;
ntp::LastReply last;

// EthernetUDP uses the RAK13800's W5100S hardware sockets. WiFiUDP uses lwIP on
// ESP32 and Pico, so it also works over the ESP32's CH390 Ethernet interface.
#if defined(NRF52_PLATFORM)
EthernetUDP udp;
uint32_t resolved = 0;

void startLookup() {
  DNSClient dns;
  dns.begin(Ethernet.dnsServerIP());
  IPAddress ip;
  // The RAK DNS API is synchronous. Limit its wait on the radio loop.
  resolved = dns.getHostByName(fallbackHost, ip, 1000) == 1 && uint32_t(ip) != pending
             ? uint32_t(ip) : 0;
}
#else
#if defined(ETHERNET_USE_ARDUINO_ETH)
NetworkUDP udp;
#else
WiFiUDP udp;
#endif
std::atomic<uint32_t> resolved{0};

void resolvedHost(const char*, const ip_addr_t* ip, void*) {
  const uint32_t address = ip && IP_IS_V4(ip) ? ip4_addr_get_u32(ip_2_ip4(ip)) : 0;
  resolved = address == pending ? 0 : address;
}

void lookup(void*) {
#if defined(ESP32) && LWIP_DHCP_GET_NTP_SRV
  // lwIP records the DHCP time server here even with its SNTP polling stopped.
  const ip_addr_t* dhcp = sntp_getserver(0);
  if (!ip_addr_isany(dhcp)) {
    resolvedHost(nullptr, dhcp, nullptr);
    return;
  }
#endif
  ip_addr_t ip;
  const err_t result = dns_gethostbyname_addrtype(fallbackHost, &ip, resolvedHost, nullptr,
                                                  LWIP_DNS_ADDRTYPE_IPV4);
  if (result != ERR_INPROGRESS) resolvedHost(nullptr, result == ERR_OK ? &ip : nullptr, nullptr);
}

void startLookup() {
  resolved = pending;
#if defined(ESP32)
  if (tcpip_try_callback(lookup, nullptr) != ERR_OK) resolved = 0;
#else
  LWIPMutex lock;
  lookup(nullptr);
#endif
}
#endif

bool sendRequest() {
  uint8_t packet[ntp::packetSize] = {0x23};  // NTPv4 client
#if defined(NRF52_PLATFORM)
  if (!nRFCrypto.Random.generate(cookie, sizeof(cookie))) return false;
#elif defined(ESP32)
  esp_fill_random(cookie, sizeof(cookie));
#else
  const uint32_t random[] = {rp2040.hwrand32(), rp2040.hwrand32()};
  memcpy(cookie, random, sizeof(cookie));
#endif
  // The server echoes this transmit timestamp in its originate field, so we can
  // match the reply to this request even before the local clock is set.
  memcpy(packet + 40, cookie, sizeof(cookie));
  return udp.begin(0) && udp.beginPacket(server, port) &&
         udp.write(packet, sizeof(packet)) == sizeof(packet) && udp.endPacket();
}

void finish(uint32_t delayMs) {
  // Release the socket between polls so other services can use it on the W5100S.
  if (phase == Waiting) udp.stop();
  phase = Idle;
  nextAttempt = millis() + delayMs;
}
}

namespace ntp {

void begin(uint32_t minEpoch) {
  const uint32_t buildFloor = DateTime(__DATE__, __TIME__).unixtime() - 86400;
  minimumEpoch = minEpoch ? minEpoch : buildFloor;
  maximumEpoch = buildFloor + 10UL * 365 * 86400;
#if defined(ESP32) && LWIP_DHCP_GET_NTP_SRV
  if (esp_netif_init() == ESP_OK) esp_sntp_servermode_dhcp(true);
#endif
}

void loadPreferences(KeyValueStore* store) {
  setting.load(store);
  nextPoll = nextAttempt = millis();
}

bool isEnabled() { return setting.enabled; }

uint32_t replyCount() { return acceptedReplies; }

bool requestSync() {
  if (!setting.enabled) return false;
#if MESH_HAS_WIFI_STATION
  stationIdle().wake(millis());
#endif
  if (phase == Idle) nextAttempt = nextPoll = millis();
  return true;
}

void loop(mesh::RTCClock& clock) {
  if (int32_t(millis() - nextPoll) >= 0) loop(clock, networkReady());
}

void loop(mesh::RTCClock& clock, bool networkReady) {
  const uint32_t now = millis();
  if (int32_t(now - nextPoll) < 0) return;
  nextPoll = now + 1000;
  if (!networkReady) {
#if defined(ESP32) && LWIP_DHCP_GET_NTP_SRV
    // lwIP retains option 42 when the next lease supplies no time server.
    if (online) esp_sntp_setserver(0, nullptr);
#endif
    online = false;
    finish(0);
    return;
  }
  online = true;
  if (!setting.enabled) return;
  if (phase == Idle) {
    // After a disconnect let any old DNS callback finish before issuing a fresh lookup.
    if (int32_t(now - nextAttempt) < 0 || resolved == pending) return;
    phase = Resolving;
    startLookup();
  }
  nextPoll = now + 100;
  if (phase == Resolving) {
    const uint32_t ip = resolved;
    if (ip == pending) return;
    server = IPAddress(ip);
    phase = Waiting;
    if (ip && sendRequest()) nextAttempt = millis() + 2000;
    else finish(retryMs);
    return;
  }
  if (int32_t(now - nextAttempt) >= 0) {
    finish(retryMs);
    return;
  }
  if (udp.parsePacket() <= 0) return;
  const bool fromServer = udp.remoteIP() == server && udp.remotePort() == port;
  uint8_t packet[packetSize];
  const int size = udp.read(packet, sizeof(packet));
#if defined(ESP32)
  udp.flush();  // WiFiUDP needs unread extension bytes discarded before the next parsePacket()
#endif
  if (!fromServer || size <= 0) return;
  const uint32_t epoch = replyEpoch(packet, size, cookie, minimumEpoch, maximumEpoch);
  if (!epoch) return;
#if !defined(NRF52_PLATFORM)
  if (time_t(epoch) < 0) return;  // older ESP32 SDKs use a signed 32-bit time_t
#endif
  last.accept(clock, epoch);
  ++acceptedReplies;
#if !defined(NRF52_PLATFORM)
  // A board with an external RTC can have a separate libc clock.
  if (time(nullptr) != time_t(epoch)) {
    timeval tv = {time_t(epoch), 0};
    settimeofday(&tv, nullptr);
  }
#endif
  finish(NTP_SYNC_INTERVAL_MS);
}

bool handleCommand(const char* command, char* reply, size_t replySize, const char* waitingFor) {
  const auto matches = [&](const char* name) {
    const char* input = command;
    while (*name) {
      if (tolower(static_cast<unsigned char>(*input++)) != *name) return false;
      if (*name++ == ' ') while (*input == ' ') ++input;
    }
    while (isspace(static_cast<unsigned char>(*input))) ++input;
    return *input == 0;
  };
  const bool turnOn = matches("ntp on") || matches("set ntp on");
  if (matches("ntp") || matches("ntp status")) {
    if (!setting.enabled) snprintf(reply, replySize, "NTP off");
    else if (waitingFor || !online) {
      snprintf(reply, replySize, "NTP on, waiting for %s", waitingFor ? waitingFor : "network");
    } else if (!last.received) snprintf(reply, replySize, "NTP on, waiting for server");
    else snprintf(reply, replySize, "NTP on, last reply %lu UTC epoch", (unsigned long)last.received);
  } else if (turnOn || matches("ntp off") || matches("set ntp off")) {
    const bool changed = setting.enabled != turnOn;
    if (!setting.set(turnOn)) {
      snprintf(reply, replySize, "Error saving NTP setting");
    } else {
      if (changed) {
        last = {};
        nextPoll = millis();
        finish(0);
      }
      snprintf(reply, replySize, "OK - NTP %s", turnOn ? "on" : "off");
    }
  } else if (matches("ntp sync")) {
    if (requestSync()) snprintf(reply, replySize, "OK - NTP sync requested");
    else snprintf(reply, replySize, "Enable NTP with set ntp on");
  } else if (cliCommandValue(command, "set ntp")) {
    snprintf(reply, replySize, "Usage: set ntp on|off");
  } else {
    return false;
  }
  return true;
}
}
#endif
