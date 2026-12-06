#pragma once

#include "CustomSX1276.h"
#include "RadioLibWrappers.h"

#ifndef USE_SX1276
#define USE_SX1276
#endif

class CustomSX1276Wrapper : public RadioLibWrapper {
#if SX127X_VERIFY_TX_DONE
  uint32_t _earliest_tx_done = 0;
#endif
public:
  CustomSX1276Wrapper(CustomSX1276& radio, mesh::MainBoard& board) : RadioLibWrapper(radio, board) { }

#if SX127X_VERIFY_TX_DONE
  bool startSendRaw(const uint8_t* bytes, int len) override {
    // Read the current modem settings before enabling the amplifier.
    const uint32_t airtime = getEstAirtimeFor(len);
    if (!RadioLibWrapper::startSendRaw(bytes, len)) return false;
    _earliest_tx_done = millis() + airtime;
    return true;
  }

  bool isSendComplete() override {
    // The P4 can see a spurious DIO edge and all-ones SPI reads during TX.
    // The SX1276 clears all IRQs when staging a packet and raises TxDone at its end.
    if (int32_t(millis() - _earliest_tx_done) < 0 ||
        _radio->getIrqFlags() != RADIOLIB_SX127X_CLEAR_IRQ_FLAG_TX_DONE) return false;
    return RadioLibWrapper::isSendComplete();
  }
#endif

  void setParams(float freq, float bw, uint8_t sf, uint8_t cr) override {
    ((CustomSX1276 *)_radio)->setFrequency(freq);
    ((CustomSX1276 *)_radio)->setSpreadingFactor(sf);
    ((CustomSX1276 *)_radio)->setBandwidth(bw);
    ((CustomSX1276 *)_radio)->setCodingRate(cr);
    updatePreamble(sf);
  }

  bool isReceivingPacket() override { 
    return ((CustomSX1276 *)_radio)->isReceiving();
  }
  float getCurrentRSSI() override {
    return ((CustomSX1276 *)_radio)->getRSSI(false);
  }
  float getLastRSSI() const override { return ((CustomSX1276 *)_radio)->getRSSI(); }
  float getLastSNR() const override { return ((CustomSX1276 *)_radio)->getSNR(); }

  float packetScore(float snr, int packet_len) override {
    int sf = ((CustomSX1276 *)_radio)->spreadingFactor;
    return packetScoreInt(snr, sf, packet_len);
  }
  uint8_t getSpreadingFactor() const override { return ((CustomSX1276 *)_radio)->spreadingFactor; }
};
