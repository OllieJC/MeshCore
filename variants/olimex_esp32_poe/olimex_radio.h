#pragma once

#ifdef USE_SX1262
#define RADIO_CLASS CustomSX1262
#define WRAPPER_CLASS CustomSX1262Wrapper
#define SX126X_DIO2_AS_RF_SWITCH true
#ifndef SX126X_DIO3_TCXO_VOLTAGE
#define SX126X_DIO3_TCXO_VOLTAGE 1.8  // Wio TCXO. Set to 0 for the Rev E crystal.
#endif
#define SX126X_CURRENT_LIMIT 140
#define SX126X_RX_BOOSTED_GAIN 1
#else
#define USE_SX1276
#define RADIO_CLASS CustomSX1276
#define WRAPPER_CLASS CustomSX1276Wrapper
#define SX127X_FORCE_RFO 1
#endif

#if OLIMEX_WIO_SPLIT
#define P_LORA_BUSY 35
#define P_LORA_DIO_1 33
#define SX126X_RXEN 32
#define P_LORA_RESET RADIOLIB_NC
#else
#define P_LORA_DIO_1 36  // UEXT 4 on both radios
#ifdef USE_SX1262
#define P_LORA_BUSY 4    // UEXT 3
#else
#define P_LORA_DIO_0 4   // UEXT 3
#endif

#if OLIMEX_UEXT_FREE_I2C
#define P_LORA_RESET RADIOLIB_NC
#else
#define P_LORA_RESET 16
// UEXT pins 5/6 are reserved for the radio. Use the expansion header for I2C.
#define PIN_BOARD_SDA 32
#define PIN_BOARD_SCL 33
#endif
#endif
