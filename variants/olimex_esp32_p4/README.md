# Olimex ESP32-P4-DevKit Ethernet repeater

The `Olimex_ESP32_P4_SX1276_repeater` target pairs a pre-revision-3 ESP32-P4-DevKit (16 MB flash) with the Olimex MOD-LoRa868 Rev C. Connect the DevKit's pUEXT to the UEXT-PQ, connect the module to the adapter's 10-pin UEXT and attach the 868 MHz antenna. Connect the RJ45 port to a LAN with DHCP.

| UEXT pin | MOD-LoRa868 Rev C | ESP32-P4 GPIO |
| --- | --- | --- |
| 1, 2 | 3.3 V, GND | Power |
| 3, 4 | DIO0, DIO1 | 37, 38 |
| 5, 6 | RESET, DIO2 | 8, 7 |
| 7, 8 | MISO, MOSI | 54, 53 |
| 9, 10 | SCK, NSS | 4, 5 |

The USB serial/JTAG port supplies the CLI. The radio takes the pUEXT UART and I²C pins. The firmware uses the SX1276 RFO output connected to the antenna, with a default of 5 dBm. [DevKit manual](https://github.com/OLIMEX/ESP32-P4-DevKit/blob/main/DOCUMENTS/ESP32-P4-DevKit-user-manual.pdf) · [Module schematic](https://github.com/OLIMEX/LoRa-868-915/blob/main/HARDWARE/MOD-LoRa-Rev-C/MOD-LoRa_Rev_C.pdf)

For an eRICA-868 amplifier, connect EXT1 pin 19 (GPIO18) to amp pad 3 (RX Enable) and EXT1 pin 20 (GPIO19) to amp pad 4 (TX Enable). Use a common ground. On an existing repeater, run `set tx 5` before connecting the radio to the amp's RF input. The amp specifies 5 dBm drive and a 10 dBm absolute maximum input. [eRICA datasheet](https://lprs.co.uk/assets/files/eRICA_Datasheet_V1.0%20Preliminary%20Nov%202019.pdf)

Build and flash from the repository root. Initialise BearSSL for the HTTPS console.

```sh
git submodule update --init lib/MeshBearSSL/upstream
pio run -e Olimex_ESP32_P4_SX1276_repeater -t upload
pio device monitor -b 115200 --eol CR
```

Run `password <new-password>` in the USB console on a new node. Run `eth` for its DHCP address and `web` for listener status. Open `https://<node-ip>/`, compare the certificate with `web fingerprint` over USB, and sign in with that password. The TCP CLI listens on port 23. NTP supplies UTC for web sign-in. Ethernet on/off settings apply after reboot. For later Web updates, upload the application image from this same target. [Web console guide](../../docs/web_console.md)

To check the amplified link, request telemetry from a nearby companion with access to the repeater and verify that the companion receives a fresh reply. Then send `advert.zerohop` from the repeater and check that its last-advert timestamp advances on the companion. These tests exercise a short reply and a longer packet. If probing EXT1, GPIO19 should stay high for the packet airtime, then GPIO18 should return high.

For a timing check, capture GPIO19, the radio SPI bus and DIO0. GPIO19 should rise at least 5 ms before the SPI write that puts the SX1276 into transmit mode (RegOpMode, mode bits `011`). GPIO19 should stay high through TxDone, then go low as the repeater returns to RX.
