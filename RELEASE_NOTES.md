- Network builds with `MESH_NTP=1` use the shared UDP client for validated time replies. The Olimex P4 uses it over Ethernet, and manual sync still wakes idle companion Wi-Fi.
- Repeaters can save full packet bytes with `log level debug`. The Logging tab can change the level. Always-on capture blocks manual start and stop commands.
- The web overview reports used and free filesystem space. Repeater builds with `LOG_ALWAYS=1` support reboot-persistent rotating packet capture and a Logging tab for browsing and downloads.
- ThinkNode M5 companions keep saved contacts and pack the latest signed advert with each one. Recovery from cached adverts respects the auto-add type and hop settings. At `MAX_CONTACTS`, enabling overwrite lets a new contact replace the least recently updated non-favourite. Other ESP32 companion builds can opt in with `MESH_PACKED_CONTACTS=1`.
- Added an Ethernet/Web repeater target for the Olimex ESP32-P4-DevKit and MOD-LoRa868 Rev C, with eRICA-868 RX and TX enable on GPIO18 and GPIO19. [Build and wiring](./variants/olimex_esp32_p4/README.md).
- The P4 raises eRICA TX Enable 5 ms before starting the SX1276 transmitter. It waits for the calculated packet airtime and checks the SX1276 TxDone flag and interrupt before returning to receive.
- The Olimex repeater retries a timed-out OTA radio probe once. `ota result` reports which transmission confirmed the image.
- The Radio section keeps its mesh advert buttons visible with common browser content blockers.
- Companion web chat shows received hop counts and observed repeats. Send Again reuses the original packet hash and restarts the displayed time and repeat count in the browser. Repeater and sensor consoles omit the chat, contact and map assets.
- The web console uses browser-native hashing on HTTPS and a smaller offline fallback on plain HTTP for sign-in and firmware uploads.
- Network CLI commands use `web`, `wifi`, `ntp` and `eth` for status and `set <service> on|off` to persist changes. `set wifi on` also wakes an idle station. Both Wi-Fi switches apply without rebooting. `eth.status` also reports Ethernet status. [Network commands](./docs/cli_commands.md#network-services).
- ESP32 web builds can opt into a BearSSL TLS 1.2 console with `MESH_WEB_TLS=1`. Port 80 redirects to HTTPS. Each node generates a persistent certificate, and Settings accepts a replacement certificate and key. [HTTPS setup](./docs/web_console.md#https).
- The Firmware tab shows one Bash upload example and mentions the Bluetooth PIN only on nodes that accept it.
- The web Terminal recalls the five most recent distinct commands with the up and down arrow keys.
- The Olimex ESP32-PoE repeater now resets the Wio-SX1262 on GPIO0 at startup. Existing repeater builds wired to ESP_EN need the RST jumper moved from EXT1 pin 4 to pin 5. [Wiring guide](./variants/olimex_esp32_poe/README.md#wiring).
- The ThinkNode M5 Bluetooth companion home screen shows Bluetooth connection status and the bold pairing PIN on separate, evenly spaced rows.
- Companion web builds accept `password <value>` in the paired Bluetooth local CLI and signed-in web Terminal to set or change the saved admin password.
- Companion contact cards open from Chat, Contacts and a single click on a map pin. Chat highlights user mentions. They show the saved contact details and support favouriting, deletion, map navigation and direct chat. Get Telemetry saves the returned readings in the browser. Each channel has its own heading and each value has its own row, including generic readings. The full packet and any undecoded LPP bytes appear above the last fetch time. Long-pressing a reading in Firefox for Android keeps the card at screen width.
- The companion web console groups channels and direct messages into conversations, saves chat history in the browser and includes Favourites in Contacts and Map.
- The web console has a Firmware tab with build details and authenticated application uploads on compatible devices. A command-line uploader accepts the admin password or active Bluetooth PIN and verifies the image before reboot. [Firmware guide](./docs/web_console.md#firmware).
- Olimex Ethernet reports driver, link and DHCP status and supports restart and saved on/off settings. It checks the driver every 60 seconds and retries a failed start after 60 seconds. Starts and stops run in the background so the radio loop stays responsive. The web console has independent CLI status and a saved on/off setting.
- Web-console sign-in and direct firmware uploads accept an OpenSSL SHA-512-crypt hash of the admin password or active Bluetooth PIN in a single request. The console uses an 18-hour signed cookie that survives reboots once the node clock is set.
- Wi-Fi and Ethernet builds include a browser console on port 80 with CLI access, radio settings, sensor readings and role-specific repeater or companion views. The sign-in form lists the credentials enabled on the node. [Network console guide](./docs/web_console.md).
- Repeaters resume listening before packet logging and stay awake for delayed
  forwards and active transmissions. Olimex Ethernet builds also accept NTP
  corrections when the clock is ahead. The Olimex repeater schedules server
  replies after 150 ms and caps flood and direct forwarding delays at 200 ms
  and 100 ms respectively.
- **Online OTA for repeater observer builds.** `ota fetch ver <version>`,
  `ota fetch sha <digest>` and `ota fetch start` download a release over HTTPS,
  stage it with the existing SHA-256 gate, and `ota apply` reboots into it with
  the usual boot health check and rollback. No manifest, GitHub API call or
  companion app change is needed. See [ONLINE_OTA.md](./ONLINE_OTA.md).
- The observer only brings up WiFi at `ota fetch start`. Setting the version or
  digest touches no network, the observer's clock and heap gate are reused, the
  station is released when the job ends, and a suspended battery gate refuses or
  aborts a download. A 15-second no-progress timeout stops a stalled server from
  holding the node awake.
- `ota abort` now cancels an in-flight online fetch as well as the LoRa session,
  clears the stored version and digest, and releases the station. A failed fetch
  is terminal for powersaving and reports a real error code, not `err=0`.
- **Release naming changed.** Tags are now `v<version>` instead of
  `filter-v<version>`, release titles say `Firmware <version>`, release app
  assets are `<env>-v<version>.bin`, and the firmware version string is the
  same sha-free `v<version>`. Existing tags, titles and assets were renamed in
  place, so older asset URLs no longer work. Old tag refs remain as aliases and
  branch names are unchanged.
- `OP_INFO` reports one appended feature bit (`0x40`) for online fetch. No OTA
  op codes, report layouts or frozen CLI replies changed.
- The release build and local `build.sh` now produce matching sha-free version
  strings and asset names. `scripts/rename-ota-tags.py`,
  `scripts/rename-ota-assets.py` and `scripts/rename-ota-release-titles.py`
  performed the one-time migration with dry-run reports.
- **Docs:** new `ONLINE_OTA.md`, a README paragraph that describes the fork as
  more than a packet filter, fleet recipes and updated user guides.
