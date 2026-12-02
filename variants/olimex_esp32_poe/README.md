# Olimex ESP32-PoE with Wio-SX1262

All four targets use the external Wio-SX1262 for LoRa. Build with
`pio run -e <target>`. Add `-t upload` to flash over USB.

| PlatformIO target | Interfaces |
| --- | --- |
| `Olimex_ESP32_PoE_SX1262_repeater` | USB and Ethernet repeater CLI |
| `Olimex_ESP32_PoE_companion` | USB and Bluetooth LE |
| `Olimex_ESP32_PoE_companion_ble_ethernet` | USB, Bluetooth LE and Ethernet |
| `Olimex_ESP32_PoE_companion_ethernet` | USB and Ethernet |

## Repeater timing

After an OTA update, the Olimex repeater schedules the radio test packet five
seconds after setup. Other repeater builds default to 250 ms. Set
`OTA_HEALTH_PROBE_DELAY_MS` in the target’s build flags to tune this delay.

`OTA_HEALTH_PROBE_ATTEMPTS` sets the total number of transmit attempts per OTA
boot. The default is one. The Olimex repeater sets it to two, with a one-second
delay after a transmit timeout. Both attempts share the original deadline.
`ota result` records which attempt passed.

`SERVER_RESPONSE_DELAY` sets the minimum wait for login, status and telemetry
replies to 150 ms. `MAX_FLOOD_TX_DELAY_MS` and `MAX_DIRECT_TX_DELAY_MS` cap the
random forwarding windows at 200 ms and 100 ms. Each window starts at zero.
The CLI settings `txdelay` and `direct.txdelay` still scale the window with
packet airtime. Set either factor to zero to disable that forwarding delay.

## Wiring

On the standard ESP32-PoE WROOM, connect Olimex 3.3 V (UEXT pin 1) to the
standalone Wio carrier's 3V3 pin and GND (UEXT pin 2) to Wio GND. Leave Wio VIN
open. Keep the microSD slot empty because it shares the radio's SPI pins.

### Wio-SX1262 default split-header wiring

| Wio signal | Olimex pin |
| --- | --- |
| SCK, MISO, MOSI, NSS | 14, 15, 2, 5 |
| RST, repeater | GPIO0 (EXT1 pin 5) |
| RST, companion targets | ESP_EN (EXT1 pin 4) |
| BUSY, DIO1 | GPIO35, GPIO33 |
| RF_SW (receive enable) | 32 |

To update an existing repeater, power off both boards and move the Wio RST
wire from EXT1 pin 4 to EXT1 pin 5. GPIO0 must be high when the ESP32 samples
its boot pins for normal startup. After boot, the repeater pulls GPIO0 low
for 2 ms, then releases it before initializing the radio. This also resets
the Wio on a software reboot. The companion targets use the shared ESP_EN reset.

To check the wiring after a repeater OTA update, run `ota result` and look for
the new version and `radio transmit check passed`. For a USB install, run
`reboot`, record `stats-packets`, send `advert.zerohop`, and check that
`direct_tx` increases.

For a radio timeout trace, add `-D OLIMEX_OTA_TX_TRACE=1` to the repeater
build flags. The USB console at 115200 baud reports the SX1262 status, IRQs,
device errors and packet length on timeout, or BUSY if the chip cannot be read.

Leave any optional battery-sense jumper to GPIO35 open so the Wio can
drive BUSY. The repeater uses the UEXT UART for GPS with ESP32 RX on GPIO36
and TX on GPIO4.

When using USB and Ethernet together on the standard ESP32-PoE, use USB power
and an unpowered Ethernet port. [Olimex hardware notes](https://www.olimex.com/Products/IoT/ESP32/ESP32-POE/open-source-hardware)

### UEXT repeater wiring on ESP32-PoE Rev I (WROOM)

The `uext-r2` repeater build was tested on the Rev I ESP32-PoE with a
standalone Wio-SX1262. Leave Wio RST and VIN open. Disconnect GPIO32 from
RF_SW and tie RF_SW to Wio 3V3. Use the signal labels on the Wio carrier.

Use the UEXT firmware profile with this harness. Pins 3 and 4 carry the radio
signals, so leave the UEXT UART GPS disconnected.

| Olimex connection | ESP32 signal | Rev I expansion header | Wio-SX1262 |
| --- | --- | --- | --- |
| UEXT 1 | 3.3 V | EXT1 pin 2 | 3V3 |
| UEXT 2 | GND | EXT1 pin 3 | GND |
| UEXT 3 | GPIO4 | EXT1 pin 9 | BUSY |
| UEXT 4 | GPI36 via D4 | EXT2 pin 2 (ESP32 side of D4) | DIO1 |
| UEXT 5 | GPIO16 | EXT2 pin 7 | Free for I²C SCL |
| UEXT 6 | GPIO13 | EXT2 pin 10 | Free for I²C SDA |
| UEXT 7 | GPIO15 | EXT2 pin 8 | MISO |
| UEXT 8 | GPIO2 | EXT1 pin 7 | MOSI |
| UEXT 9 | GPIO14 | EXT2 pin 9 | SCK |
| UEXT 10 | GPIO5 | EXT1 pin 10 | NSS / CS |

D4 sits between UEXT pin 4 and GPI36. To check this connection with power
disconnected, use diode mode with red on EXT2 pin 2 and black on UEXT pin 4.
[Olimex Rev I schematic](https://github.com/OLIMEX/ESP32-POE/blob/master/HARDWARE/ESP32-PoE-hardware-revision-I/ESP32-PoE_Rev_I.pdf).

With both boards powered and RST disconnected, a CLI `reboot` restarted
the ESP32. An M5 received the repeater’s `advert.zerohop` over the air, and
the repeater’s `direct_rx` counter in `stats-packets` increased after the M5
sent a zero-hop advert back.

## Ethernet

On the repeater, open USB serial at 115200 baud with carriage-return line
endings. Run `password <new-password>` to set an admin password, then
`eth.status` to see the DHCP address. Connect with `nc <board-ip> 23` and enter
the password. Use a trusted LAN because the text console sends it in plaintext.

Use `eth.status` over USB to distinguish a stopped driver, a missing link, DHCP in progress and an assigned address. `eth restart` cycles the Ethernet driver and DHCP without rebooting the radio. `set eth off` and `set eth on` persist across boots. Disabling Ethernet drops its network connections. Enable it again over USB or another available management connection.

With Ethernet enabled, the board starts the driver at boot, checks its state every 60 seconds and waits 60 seconds after a failed start before retrying. Driver starts and stops run in a temporary background task so the repeater can continue processing radio packets and status commands. A missing cable or a pending DHCP lease leaves a running driver alone. Use `eth.status` to see a start or stop in progress, or the last driver error.

The Ethernet companion targets serve the binary companion protocol on TCP port 5000.

## Fixed repeater location

Set coordinates with `set lat <degrees>` and `set lon <degrees>`. Run
`gps advert prefs` to include them in adverts. Check that `gps advert` returns
`> prefs`, then use `advert.zerohop` for a local test. Use `gps advert none`
to stop including the coordinates.

## Ethernet time sync

Ethernet builds sync by default using DHCP option 42 or `pool.ntp.org` if DHCP
supplies no NTP server. On the repeater, use `ntp` to check, `ntp sync`
to request a sync, or `set ntp off` and `set ntp on` to save your preference.
