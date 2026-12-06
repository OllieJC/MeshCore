#include "target.h"
#include <ETH.h>
#include <helpers/NetworkSetting.h>

OlimexP4Board board;
ESP32RTCClock rtc_clock;
SensorManager sensors;

class EricaRadioHal : public ArduinoHal {
public:
  using ArduinoHal::ArduinoHal;

  void digitalWrite(uint32_t pin, uint32_t value) override {
    ArduinoHal::digitalWrite(pin, value);
    // RadioLib writes TX Enable immediately before it commands the SX1276 into TX.
    if (pin == SX127X_TXEN && value == GpioLevelHigh) {
      delayMicroseconds(ERICA_TX_SETTLE_US);
    }
  }
};

static EricaRadioHal radioHal(SPI, SPISettings(1000000, MSBFIRST, SPI_MODE0));
static Module radioModule(&radioHal, P_LORA_NSS, P_LORA_DIO_0, P_LORA_RESET, P_LORA_DIO_1);
static CustomSX1276 radio(&radioModule);
CustomSX1276Wrapper radio_driver(radio, board);

bool radio_init() {
  rtc_clock.begin();
  return radio.std_init(&SPI);
}

mesh::LocalIdentity radio_new_identity() {
  RadioNoiseListener rng(radio);
  return mesh::LocalIdentity(&rng);
}

void OlimexP4Board::attachDynamicPrefs(KeyValueStore* prefs) {
  if (bootEthernet().active && !ETH.begin(ETH_PHY_IP101, 1, 31, 52, 51, EMAC_CLK_EXT_IN)) {
    Serial.println("Ethernet PHY initialization failed");
  }
}
