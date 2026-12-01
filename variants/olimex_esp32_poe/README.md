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
The mesh and management interfaces continue to run while the packet is queued.

`SERVER_RESPONSE_DELAY` sets the minimum wait for login, status and telemetry
replies to 150 ms. `MAX_FLOOD_TX_DELAY_MS` and `MAX_DIRECT_TX_DELAY_MS` cap the
random forwarding windows at 200 ms and 100 ms. Each window starts at zero.
The CLI settings `txdelay` and `direct.txdelay` still scale the window with
packet airtime. Set either factor to zero to disable that forwarding delay.

## Wiring

On the standard ESP32-PoE WROOM, connect Olimex 3.3 V (UEXT pin 1) to the
standalone Wio carrier's 3V3 pin and GND (UEXT pin 2) to Wio GND. Leave Wio VIN
open. Keep the microSD slot empty because it shares the radio's SPI pins.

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

For a diagnostic repeater build, add `-D OLIMEX_OTA_TX_TRACE=1` to the build
flags and capture USB serial at 115200 baud. The first 90 seconds of TX
records include the requested length, expected airtime, elapsed time, DIO1
edges and chip status. In `end`, the high byte is SX1262 status and the low
two bytes are IRQ flags. `ffffffff` means BUSY prevented a status read.
After a TX timeout the trace watches DIO1 for at most one maximum-length
frame plus 250 ms, capped at four seconds, before normal cleanup. This build also queues one local boot probe on an
ordinary reboot so it can be compared with OTA. Only a pending update can
trigger rollback.

Leave any optional battery-sense jumper to GPIO35 open so the Wio can
drive BUSY. The repeater uses the UEXT UART for GPS with ESP32 RX on GPIO36
and TX on GPIO4.

When using USB and Ethernet together on the standard ESP32-PoE, use USB power
and an unpowered Ethernet port. [Olimex hardware notes](https://www.olimex.com/Products/IoT/ESP32/ESP32-POE/open-source-hardware)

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
