#pragma once

#include <helpers/ESP32Board.h>
#if defined(USE_SX1276)
#include <helpers/radiolib/CustomSX1276Wrapper.h>
#else
#include <helpers/radiolib/CustomSX1262Wrapper.h>
#endif
#include <helpers/sensors/EnvironmentSensorManager.h>

class OlimexPoEBoard : public ESP32Board {
public:
#if defined(USE_SX1276)
  const char* getManufacturerName() const override { return "Olimex ESP32-PoE (MOD-LoRa SX1276)"; }
  uint32_t getIRQGpio() override { return P_LORA_DIO_0; }
#else
  const char* getManufacturerName() const override { return "Olimex ESP32-PoE (SX1262)"; }
#endif
#ifdef ETHERNET_ENABLED
  void attachDynamicPrefs(KeyValueStore* prefs);
  void loop() override;
  bool handleCommand(const char* command, uint32_t timestamp, char* reply) override;
#endif
};

extern OlimexPoEBoard board;
extern WRAPPER_CLASS radio_driver;
extern ESP32RTCClock rtc_clock;
extern EnvironmentSensorManager sensors;

bool radio_init();
mesh::LocalIdentity radio_new_identity();
