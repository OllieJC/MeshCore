#include <helpers/NetworkConfig.h>
#if MESH_NTP
#include "NtpClock.h"

#include <Arduino.h>
#include <atomic>
#include <esp_netif.h>
// pollNtp runs on the lwIP thread. Omit IDF 5's same-name wrappers that post back to that thread.
#define ESP_LWIP_COMPONENT_BUILD
#include <esp_sntp.h>
#undef ESP_LWIP_COMPONENT_BUILD
#include <helpers/NetworkSetting.h>
#include <helpers/NetworkInterfaces.h>
#include <target.h>
#if MESH_HAS_WIFI_STATION
#include <helpers/wifi/WifiIdle.h>
#endif
#include <lwip/apps/sntp.h>
#include <lwip/dns.h>
#include <lwip/tcpip.h>

namespace {
constexpr char fallbackHost[] = "pool.ntp.org";
// Reserve a separate fallback slot when the SDK accepts DHCP NTP servers.
#if LWIP_DHCP_GET_NTP_SRV && LWIP_DHCP_MAX_NTP_SERVERS < SNTP_MAX_SERVERS
constexpr uint8_t fallbackSlot = LWIP_DHCP_MAX_NTP_SERVERS;
#else
constexpr uint8_t fallbackSlot = 0;
#endif

enum NtpRequest : uintptr_t { Online = 1, Enabled = 2, SyncNow = 4 };

NetworkSetting setting("ntp");
bool available = false;
bool syncNow = false;
uint32_t nextPoll = 0;
ntp::LastReply last;
uint32_t acceptedReplies = 0;
std::atomic<uint32_t> receivedTime{0};

// The following state is used only by the lwIP thread.
bool wasOnline = false;
bool resolving = false;
uint32_t nextLookup = 0;
ip_addr_t fallbackAddress{};

void fallbackResolved(const char*, const ip_addr_t* address, void*) {
  resolving = false;
  if (address && wasOnline) fallbackAddress = *address;
}

void pollNtp(void* arg) {
  const auto request = reinterpret_cast<uintptr_t>(arg);
  const bool online = request & Online;
  if (wasOnline && !online) {
    for (uint8_t slot = 0; slot < fallbackSlot; ++slot) sntp_setserver(slot, nullptr);
    ip_addr_set_zero(&fallbackAddress);
    nextLookup = sys_now();
  }
  wasOnline = online;

  if (!online || !(request & Enabled)) {
    if (sntp_enabled()) sntp_stop();
    return;
  }

  const bool hasDhcp = fallbackSlot && !ip_addr_isany(sntp_getserver(0));
  const uint32_t now = sys_now();
  if (!hasDhcp && !resolving && ((request & SyncNow) || static_cast<int32_t>(now - nextLookup) >= 0)) {
    // Resolve outside SNTP so stopping SNTP cannot leave it with a pending DNS callback.
    ip_addr_t address;
    const err_t result = dns_gethostbyname_addrtype(fallbackHost, &address, fallbackResolved,
                                                  nullptr, LWIP_DNS_ADDRTYPE_IPV4);
    resolving = result == ERR_INPROGRESS;
    if (result == ERR_OK) fallbackAddress = address;
    nextLookup = now + (ip_addr_isany(&fallbackAddress) ? 30000 : sntp_get_sync_interval());
  }

  // DHCP may replace the server on a lease renewal.
  const ip_addr_t* fallback = hasDhcp ? IP_ANY_TYPE : &fallbackAddress;
  if (!ip_addr_cmp(sntp_getserver(fallbackSlot), fallback)) sntp_setserver(fallbackSlot, fallback);
  if ((request & SyncNow) && sntp_enabled()) sntp_stop();
  if (!sntp_enabled() && (hasDhcp || !ip_addr_isany(&fallbackAddress))) {
    sntp_init();
  }
}
}

// Apply NTP replies through the MeshCore clock on the firmware loop.
extern "C" void sntp_sync_time(struct timeval* time) {
  if (time->tv_sec >= RTC_TIME_MIN) receivedTime.store(static_cast<uint32_t>(time->tv_sec));
}

namespace ntp {

void begin(KeyValueStore* prefs) {
  setting.load(prefs);
  available = esp_netif_init() == ESP_OK;
#if LWIP_DHCP_GET_NTP_SRV
  if (available && fallbackSlot) esp_sntp_servermode_dhcp(true);
#endif
}

bool isEnabled() {
  return available && setting.enabled;
}

uint32_t replyCount() {
  return acceptedReplies;
}

bool requestSync() {
  if (!isEnabled()) return false;
  syncNow = true;
#if MESH_HAS_WIFI_STATION
  stationIdle().wake(millis());
#endif
  nextPoll = millis();
  return true;
}

void loop(mesh::RTCClock& clock) {
  if (!available) return;
  const uint32_t time = receivedTime.exchange(0);
  if (setting.enabled && time && networkReady()) {
    last.accept(clock, time);
    ++acceptedReplies;
  }

  const uint32_t now = millis();
  if (static_cast<int32_t>(now - nextPoll) < 0) return;
  const bool online = networkReady();
  const uintptr_t request = (online ? Online : 0) | (setting.enabled ? Enabled : 0)
                            | (syncNow ? SyncNow : 0);
  if (tcpip_try_callback(pollNtp, reinterpret_cast<void*>(request)) == ERR_OK && online) syncNow = false;
  nextPoll = now + 1000;
}

bool handleCommand(const char* command, char* reply, size_t replySize) {
  const bool wasEnabled = setting.enabled;
  if (strcmp(command, "ntp") == 0) {
    if (!available) snprintf(reply, replySize, "NTP unavailable");
    else if (!setting.enabled) snprintf(reply, replySize, "NTP off");
    else if (!networkReady()) snprintf(reply, replySize, "NTP on, waiting for network");
    else if (!last.received) snprintf(reply, replySize, "NTP on, waiting for server");
    else {
      snprintf(reply, replySize, "NTP on, last reply %lu UTC epoch", (unsigned long)last.received);
    }
  } else if (setting.command(command, reply)) {
    if (wasEnabled != setting.enabled) {
      last = {};
      receivedTime.exchange(0);
      syncNow = false;
      nextPoll = millis();
    }
  } else if (strcmp(command, "ntp sync") == 0) {
    if (requestSync()) snprintf(reply, replySize, "OK - NTP sync requested");
    else if (!available) snprintf(reply, replySize, "NTP unavailable");
    else snprintf(reply, replySize, "Enable NTP with set ntp on");
  } else {
    return false;
  }
  return true;
}
}
#endif
