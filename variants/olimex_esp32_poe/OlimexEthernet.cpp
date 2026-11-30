#ifdef ETHERNET_USE_ESP32_EMAC
#include "OlimexEthernet.h"
#include "EthernetWatch.h"
#include <atomic>
#include <ETH.h>
#include <esp_eth_netif_glue.h>
#include <driver/periph_ctrl.h>
#include <helpers/NetworkSetting.h>

// Arduino's WiFi event loop and interface registry are shared by Ethernet sockets.
extern bool tcpipInit();
extern void add_esp_interface_netif(esp_interface_t interface, esp_netif_t* netif);

namespace olimexEth {
namespace {
NetworkSetting setting("eth");
esp_eth_handle_t driver;
esp_netif_t* netif;
bool attached;
EthernetWatch watch;
EthernetWatch::Action inFlight = EthernetWatch::None;
std::atomic<bool> done{false};
esp_err_t lastError;
const char* stage = "initialization";
#ifndef ETHERNET_TCP_PORT
constexpr uint16_t port = 5000;
#else
constexpr uint16_t port = ETHERNET_TCP_PORT;
#endif

esp_err_t install() {
  // GPIO12 switches the PHY supply. Start the RMII reference clock before
  // powering the PHY, including after a software reset of the ESP32.
  digitalWrite(ETH_PHY_POWER, LOW);
  eth_mac_config_t mc = ETH_MAC_DEFAULT_CONFIG();
  mc.clock_config.rmii.clock_mode = EMAC_CLK_OUT;
  mc.clock_config.rmii.clock_gpio = ETH_CLK_MODE == ETH_CLOCK_GPIO17_OUT ? EMAC_CLK_OUT_180_GPIO : EMAC_APPL_CLK_OUT_GPIO;
  mc.smi_mdc_gpio_num = ETH_PHY_MDC;
  mc.smi_mdio_gpio_num = ETH_PHY_MDIO;
  esp_eth_mac_t* mac = esp_eth_mac_new_esp32(&mc);
  if (!mac) return ESP_ERR_NO_MEM;
  delay(10);
  digitalWrite(ETH_PHY_POWER, HIGH);
  delay(10);
  eth_phy_config_t pc = ETH_PHY_DEFAULT_CONFIG();
  pc.phy_addr = ETH_PHY_ADDR;
  pc.reset_gpio_num = -1;
  pc.autonego_timeout_ms = 100; // PHY negotiation continues during normal link polling.
  esp_eth_phy_t* phy = esp_eth_phy_new_lan87xx(&pc);
  esp_err_t err = ESP_ERR_NO_MEM;
  if (phy) {
    esp_eth_config_t config = ETH_DEFAULT_CONFIG(mac, phy);
    // The IDF 4.4 EMAC drops its clock reference both on a MAC init failure
    // and in mac->del(). Balance the failed-init path so the retry can clock the MAC.
    config.on_lowlevel_deinit_done = [](esp_eth_handle_t) -> esp_err_t {
      if (!driver) periph_module_enable(PERIPH_EMAC_MODULE);
      return ESP_OK;
    };
    err = esp_eth_driver_install(&config, &driver);
    if (err == ESP_OK) return ESP_OK;
    phy->del(phy);
  }
  mac->del(mac);
  digitalWrite(ETH_PHY_POWER, LOW);
  return err;
}

esp_err_t start() {
  if (!netif) {
    stage = "network interface";
    if (!tcpipInit()) return ESP_FAIL;
    esp_netif_config_t config = ESP_NETIF_DEFAULT_ETH();
    netif = esp_netif_new(&config);
    if (!netif) return ESP_ERR_NO_MEM;
  }
  if (!driver) {
    stage = "driver install";
    esp_err_t err = install();
    if (err != ESP_OK) return err;
  }
  if (!attached) {
    stage = "network attach";
    auto glue = esp_eth_new_netif_glue(driver);
    if (!glue) return ESP_ERR_NO_MEM;
    esp_err_t err = esp_netif_attach(netif, glue);
    if (err != ESP_OK) {
      esp_eth_del_netif_glue(glue);
      return err;
    }
    add_esp_interface_netif(ESP_IF_ETH, netif);
    attached = true;
  }
  stage = "driver start";
  esp_err_t err = esp_eth_start(driver);
  if (err != ESP_OK) esp_eth_stop(driver); // IDF can fail after entering its started state.
  return err;
}

void runDriver(void*) {
  if (inFlight == EthernetWatch::Stop) {
    stage = "driver stop";
    lastError = esp_eth_stop(driver);
    if (lastError == ESP_ERR_INVALID_STATE) lastError = ESP_OK;
  } else lastError = start();
  if (lastError != ESP_OK) Serial.printf("Ethernet %s failed: %s\n", stage, esp_err_to_name(lastError));
  done.store(true, std::memory_order_release);
  vTaskDelete(nullptr);
}
}

void configure(KeyValueStore* prefs) {
  setting.load(prefs);
  watch.schedule(millis());
}

void loop() {
  if (inFlight != EthernetWatch::None) {
    if (!done.load(std::memory_order_acquire)) return;
    watch.completed(millis(), inFlight, lastError == ESP_OK);
    inFlight = EthernetWatch::None;
  }
  uint32_t now = millis();
  if (!watch.due(now)) return;
  auto action = watch.check(now, setting.enabled, WiFi.getStatusBits() & ETH_STARTED_BIT);
  if (action == EthernetWatch::None) return;
  // PHY initialization can block. Allocate a worker only for actual driver operations.
  inFlight = action;
  done.store(false, std::memory_order_relaxed);
  if (xTaskCreatePinnedToCore(runDriver, "olimex_eth", 4096, nullptr, tskIDLE_PRIORITY + 1,
                              nullptr, 0) != pdPASS) {
    inFlight = EthernetWatch::None;
    stage = "worker allocation";
    lastError = ESP_ERR_NO_MEM;
    watch.completed(now, action, false);
  }
}

bool command(const char* cmd, char* reply) {
  if (!strcmp(cmd, "eth.status")) {
    int n = sprintf(reply, "Ethernet %s, driver ", setting.enabled ? "on" : "off");
    if (inFlight != EthernetWatch::None) {
      strcpy(reply + n, inFlight == EthernetWatch::Start ? "starting" : "stopping");
      return true;
    }
    int bits = WiFi.getStatusBits();
    const char* state = (bits & ETH_STARTED_BIT) ? "started" : "stopped";
    n += sprintf(reply + n, "%s", state);
    if (lastError != ESP_OK) {
      sprintf(reply + n, ", %s: %s", stage, esp_err_to_name(lastError));
    } else if (bits & ETH_CONNECTED_BIT) {
      eth_speed_t speed;
      if (driver && esp_eth_ioctl(driver, ETH_CMD_G_SPEED, &speed) == ESP_OK)
        n += sprintf(reply + n, ", %u Mbps", speed == ETH_SPEED_100M ? 100 : 10);
      if (bits & ETH_HAS_IP_BIT) sprintf(reply + n, ", %s:%u", ETH.localIP().toString().c_str(), port);
      else strcpy(reply + n, ", waiting for DHCP");
    } else if (bits & ETH_STARTED_BIT) strcpy(reply + n, ", link down");
  } else if (!strcmp(cmd, "eth restart")) {
    if (!setting.enabled) strcpy(reply, "Ethernet is off. Use set eth on");
    else {
      watch.schedule(millis() + 500, true);
      strcpy(reply, "OK - Ethernet restart scheduled");
    }
  } else if (!strncmp(cmd, "set eth ", 8)) {
    const char* value = cmd + 8;
    if (strcmp(value, "on") && strcmp(value, "off")) strcpy(reply, "Usage: set eth on|off");
    else if (!setting.set(!strcmp(value, "on"))) strcpy(reply, "Error saving Ethernet setting");
    else {
      watch.schedule(millis() + 500);
      sprintf(reply, "OK - Ethernet %s", value);
    }
  } else return false;
  return true;
}
}
#endif
