#include <Arduino.h>
#include "target.h"
#include <helpers/sensors/MicroNMEALocationProvider.h>
#ifdef COMPANION_WIFI_NTP
#include <WiFi.h>
#include <helpers/ntp/NtpClock.h>
#endif

ThinknodeM5Board board;

#if defined(P_LORA_SCLK)
  static SPIClass spi;
  RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY, spi);
#else
  RADIO_CLASS radio = new Module(P_LORA_NSS, P_LORA_DIO_1, P_LORA_RESET, P_LORA_BUSY);
#endif

WRAPPER_CLASS radio_driver(radio, board);

ESP32RTCClock fallback_clock;
AutoDiscoverRTCClock rtc_clock(fallback_clock);

#ifdef COMPANION_WIFI_NTP
static bool wifiHasIP() {
  return (WiFi.getStatusBits() & STA_HAS_IP_BIT) != 0;
}

void ThinknodeM5Board::attachDynamicPrefs(KeyValueStore* prefs) {
  ntp::loadPreferences(prefs);
}

void ThinknodeM5Board::loop() {
  ntp::loop(rtc_clock, wifiHasIP());
}

bool ThinknodeM5Board::handleCommand(const char* command, uint32_t timestamp, char* reply) {
  return ntp::handleCommand(command, reply, 157, wifiHasIP() ? nullptr : "Wi-Fi");
}
#endif

#ifdef ENV_INCLUDE_GPS
MicroNMEALocationProvider nmea = MicroNMEALocationProvider(Serial1, &rtc_clock);
EnvironmentSensorManager sensors = EnvironmentSensorManager(nmea);
#else
EnvironmentSensorManager sensors = EnvironmentSensorManager();
#endif

#ifdef DISPLAY_CLASS
  DISPLAY_CLASS display;
  MomentaryButton user_btn(PIN_USER_BTN, 1000, true);
#endif

bool radio_init() {
#ifdef COMPANION_WIFI_NTP
  ntp::begin(RTC_TIME_MIN);
#endif
  fallback_clock.begin();
  rtc_clock.begin(Wire);
  pinMode(P_LORA_EN, OUTPUT);
  digitalWrite(P_LORA_EN, HIGH);
  #if defined(P_LORA_SCLK)
  spi.begin(P_LORA_SCLK, P_LORA_MISO, P_LORA_MOSI);
  return radio.std_init(&spi);
#else
  return radio.std_init();
#endif
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);  // create new random identity
}


