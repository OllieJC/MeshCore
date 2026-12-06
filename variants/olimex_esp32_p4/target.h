#pragma once

#include <helpers/ESP32Board.h>
#include <helpers/radiolib/CustomSX1276Wrapper.h>
#include <helpers/SensorManager.h>

class OlimexP4Board : public ESP32Board {
public:
  const char* getManufacturerName() const override { return "Olimex ESP32-P4-DevKit (MOD-LoRa868 SX1276)"; }
  uint32_t getIRQGpio() override { return P_LORA_DIO_0; }
  void attachDynamicPrefs(KeyValueStore* prefs);
};

extern OlimexP4Board board;
extern CustomSX1276Wrapper radio_driver;
extern ESP32RTCClock rtc_clock;
extern SensorManager sensors;

bool radio_init();
mesh::LocalIdentity radio_new_identity();
