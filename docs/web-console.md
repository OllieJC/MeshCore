# Network console

Open `http://<node-ip>/` from the same LAN for a default build, or `https://<node-ip>/` for an HTTPS build. Opening the optional companion map also loads MapLibre GL JS and map tiles in your browser. The theme follows the browser until you select Light or Dark. The browser hashes the admin password or PIN locally with a fresh random salt. Over plain HTTP, anyone who captures the hash can reuse it for sign-in or firmware uploads until that credential changes. A captured PIN hash also permits offline guessing. HTTP exposes session cookies, commands and replies, so use a trusted LAN. Password changes from the Terminal travel over HTTP. USB provides a local setup option.

Enter the node's admin password or, on a Bluetooth companion, its current six-digit pairing PIN. The sign-in form offers the Bluetooth PIN only when the node accepts one. A display-generated PIN works. Each successful sign-in sets an HTTP-only, same-site cookie for exactly 18 hours. Activity never extends it. Browsers can stay signed in independently across node reboots. The node needs the correct UTC time to check expiry. After a cold start, let the Olimex sync over NTP or set its clock over USB, then reload the page.

The cookie contains the issue and expiry times in Unix seconds and a 256-bit HMAC-SHA-512 tag. The node authenticates both times with its persistent private identity, a web-session-specific prefix and the credential used to sign in. It stores no individual sessions. Changing that credential or replacing the node identity invalidates affected cookies. Signing out deletes this browser's cookie. Anyone who copied it over HTTP can reuse it until expiry while the same credential and identity are in use.

- For a **repeater, room server or sensor**, use the existing admin password. On the Olimex repeater, the existing LAN policy requires setting a password over USB first. Run `eth.status` to find its address.
- On a **companion web build**, run `password <value>` in the paired companion app’s local Bluetooth terminal, the signed-in web **Terminal**, or over USB to set or change the admin password (1 to 15 bytes). On the M5, you can sign in with the displayed Bluetooth PIN first. The command saves immediately and replies `OK`. Enter `password` on its own for usage. For USB setup, use the companion client's local CLI on USB-protocol builds or USB serial at 115200 baud with a carriage return on builds with an unframed USB port. Existing installations keep their saved password.
- A **Wi-Fi observer** uses its existing Wi-Fi settings. The console is reachable while the observer is connected to the LAN. With both brokers off, run `web start` to join the saved network until reboot, then `get wifi.status` for its address.
- For a **Wi-Fi sensor**, build `Xiao_S3_WIO_sensor_wifi`. It uses the ESP32's saved station credentials or the `WIFI_SSID` and `WIFI_PWD` build flags.

The overview shows TX power and local sensor readings. Repeaters also show forwarding controls, radio and packet counters, and filter statistics. The terminal uses the firmware's normal CLI handler. On companions this is the same command set as the app's local CLI. Filesystem rescue commands remain available via USB. On companions, **Chat** lists joined channels and direct conversations beside the selected thread. On phones, select a conversation to read or reply and use **Back** to return to the list. Choose **Message** on a user or room server in Contacts to start a direct conversation. Join a hashtag channel by name or supply a private channel name and 16-byte key in hex.

While Chat is visible, the browser fetches recent traffic and keeps the latest 1,000 messages for that node in local storage. History survives sign-out and node restarts when you return to the same address in the same browser profile. Clearing site data removes it. The node holds eight recent messages in RAM independently of the companion app inbox. If more than eight arrive between visits, the browser can retrieve only the last eight.

In the **Terminal** command field, press ↑ and ↓ to recall the last five distinct commands. Repeating a command moves it to the front. Pressing ↓ past the newest command restores what you were typing. The browser clears this history on reload or sign-out.

**Advert zerohop** sends the node's advert to direct neighbours. **Advert flood** sends a flood advert using the node's normal scope and location policy.

On companions, **Contacts** can filter by device type or **Favourites**. Favourites uses the flag in the node’s contact store. Enter part of a name and select **Search** or press Enter to find case-insensitive matches across all pages of that type. **Reset** clears both filters. Located contacts show latitude and longitude beneath their public key. With Map enabled, **Open in map** opens at that contact and plots its pin while the other locations load. The view stays where you put it. Opening **Map** directly fits all located contacts. Map has the same type and name filters as Contacts, with its own selection. Its count shows how many located nodes match out of all contacts stored on the device, including contacts without coordinates. Changing a map filter updates the existing pins in your browser and keeps your position and zoom. Opening a specific contact clears the map filters. The colour key identifies each pin’s device type. Click a pin to open its contact card.

You can also open a contact card from a name in Contacts, a chat sender, or a direct conversation heading. Chat highlights `@[Name]` mentions as **@Name**. Selecting one in a message looks up that name in Contacts. The card shows the public key, device type, last advert and update, outbound route, coordinates and any telemetry or remote CLI permissions granted to the contact. Room servers can also show the last synced message time. **Open in map** centres the pin. **Open in chat** is available for stored users and room servers with a known public key. **Favourite** and **Unfavourite** update the node’s contact record. **Delete contact** asks for confirmation and keeps the browser’s chat history. Channel messages carry a display name, so the card identifies a name match and offers contact actions only when that name matches a single stored record.

Under **Settings → Map**, you can hide the tab or change its MapLibre CDN directory and light and dark style URLs for this browser. Map opens with OpenFreeMap Bright in light mode and OpenFreeMap Dark in dark mode. In Auto, it follows your system theme. Switching themes keeps the current view. The browser loads MapLibre from `https://unpkg.com/maplibre-gl@^6.20.0/dist/` when you open Map. A custom CDN must serve the MapLibre distribution, including its ES module, worker and CSS, with cross-origin access. Each style URL must serve a MapLibre style JSON document. Clear a field and save to restore its default.

On Wi-Fi builds, **Settings** also saves the station SSID, password, idle timeout and always-on voltage on the node. Leave the password blank to keep it, or select **Use an open network** to clear it. Restart the companion or sensor to use changed credentials. An MQTT observer applies its saved network through its existing worker.

An idle timeout of `0` keeps Wi-Fi on. The M5 defaults to five minutes since the last Wi-Fi request. Web requests and incoming companion TCP frames count as activity. A battery reading above 4.1 V keeps Wi-Fi on or wakes it. At or below the threshold the timeout applies. A companion can also be woken with `wifi wake` over USB or Bluetooth, or by restarting it. An M5 long-press NTP sync wakes the station. Observer broker connections and firmware uploads retain their station while in use. The build defaults are `WIFI_IDLE_MINUTES` and `WIFI_ALWAYS_ON_MV`. Olimex defaults to zero minutes. Its wired Ethernet interface runs independently.

The authenticated `POST /api/contacts` accepts optional JSON fields `type` (1 user, 2 repeater, 3 room server, 4 sensor), `gps` and `favourite` (booleans), and `offset`. The response includes the unfiltered stored contact count in `total`, up to 16 matches with their favourite flags, decimal-degree `lat` and `lon` when known, and a `next` cursor. Pass that cursor with the same filters until it is `-1`. A stored pair of zeroes represents an unknown location.

Run `web` in the CLI to check build support and see whether the console is off, waiting, listening on its configured port, or suspended for OTA. On builds that include the console, `set web off` and `set web on` persist across boots. Turning off the web listener leaves the other management interfaces available. Use USB or another management connection to enable it again.

The existing binary companion and Ethernet CLI ports keep serving their clients. On ESP32 builds with Wi-Fi OTA, `start ota` hands port 80 to the existing update server until reboot. Follow the update URL in the CLI reply. Set `-D MESH_WEB=0` to omit the console from a network build.

## Optional HTTPS on ESP32

This branch uses BearSSL for TLS 1.2, including EC key generation and signing. Initialize the pinned upstream library once, then build using the device's existing OTA target.

```bash
git submodule update --init lib/MeshBearSSL/upstream
FIRMWARE_VERSION=web-bearssl3 PLATFORMIO_BUILD_FLAGS=-DMESH_WEB_TLS=1 \
  bash build.sh build-firmware Olimex_ESP32_PoE_SX1262_repeater
```

For a ThinkNode M5, use `ThinkNode_M5_companion_radio_wifi_ble` in the same command. Existing HTTPS builds and BearSSL use the same stored certificate and private key.

The console and its authenticated firmware uploader listen on port 443. Opening an HTTP link on port 80 redirects to HTTPS on port 443, preserving the hostname, path and query string. Use the HTTPS URL directly for sign-in and firmware uploads. The default build still uses HTTP. The flag controls the web console only. The separate Ethernet CLI retains its existing transport.

On the first HTTPS connection, the node generates a random ECDSA P-256 key and a self-signed certificate for the IP address you reached. The pair persists in ESP32 NVS across reboots and normal OTA updates. Before signing in for the first time, compare the SHA-256 fingerprint in the browser's certificate viewer with `web fingerprint` over USB. The generated certificate keeps its original IP if DHCP assigns a different one.

Open **Settings → HTTPS certificate → Certification information** for an OpenSSL example that creates a self-signed certificate. You can also install a certificate from your own CA. Select a PEM certificate for the hostname or IP you will use and its matching unencrypted EC or RSA private key. A chain starts with the server certificate, followed by its intermediates. The combined upload limit is 8 KiB including the separator. The node validates and saves the pair before switching certificates on the next connection. Clients must trust the issuing CA. On the standard Olimex partition layout the private key is stored in flash without encryption.

## Firmware

Open **Firmware** to see the running version, build date, board and PlatformIO target. Choose the application `.bin` for that exact target and select **Install and reboot**. Use the application image produced by `build.sh`. Keep `-merged.bin` for a full USB flash. Keep the tab open through the restart. After the upload, the browser checks which firmware is running and reloads the console from the node. If the restart interrupts the final upload reply, the browser still checks the running firmware. If an older upload page stays on **Verifying image…** or shows an old Map after the version changes, reload the whole page. On ESP32 repeaters, the page checks the running image against the uploaded file. **Last OTA result** gives the tested version and the reason for a rollback. Any admin can reopen Firmware later or run `ota result` in the terminal. Older firmware can report its running image but may have no saved boot result.

ESP32 builds stream the application into the inactive OTA partition. Repeaters use the existing battery gate, SHA-256 verification and radio-health rollback. A transfer that stalls for 15 seconds is cancelled. An incomplete image, wrong target or checksum failure leaves the current firmware running. An ESP32 board without a second application partition shows build information only. Pico W uses PicoOTA and requires enough free LittleFS space for the raw image. Its stock 512 KiB filesystem is smaller than the current Wi-Fi companion application, so that configuration needs a USB UF2 update. nRF52 Ethernet builds offer build information and use their existing USB or Bluetooth DFU update path.

### Direct upload

The **Upload from the command line** section of the Firmware tab includes standalone Bash commands with the current node address. They use curl, shasum and an OpenSSL with `passwd -6` support. On macOS, if the system LibreSSL lacks that option, use Homebrew OpenSSL.

```sh
node=https://10.20.21.70  # Use http:// for a plain HTTP build.
image=firmware.bin
hash=$(openssl passwd -6 -noverify) &&
sha=$(shasum -a 256 "$image" | awk '{print $1}') &&
curl --insecure --fail-with-body -H 'Expect:' -H 'Content-Type: application/octet-stream' \
  -H "X-Password-Hash: $hash" -H "X-Firmware-SHA256: $sha" \
  --data-binary "@$image" "$node/api/firmware/upload"
```

For HTTPS the example includes `--insecure`, which skips certificate verification. Omit it if curl trusts the certificate, or replace it with `--cacert node-cert.pem` for your self-signed certificate. OpenSSL prompts locally for the admin password. On Bluetooth builds that accept PIN sign-in, you can also enter the active Bluetooth PIN. The upload endpoint accepts the raw application binary with its exact Content-Length. It checks the file’s SHA-256 separately from authentication and restarts the node after verification.

You can also run `python3 scripts/web-ota.py <node-url> firmware.bin` from the checkout. It uses the same OpenSSL executable on your PATH. For automation, `--password-stdin` reads one credential line from standard input.

A successful upload returns HTTP 200 with `{"rebooting":true}` after verification and boot selection. A connection loss after verification can coincide with the reboot. Check the running version before retrying.

## JSON API

JSON requests use POST with `Content-Type: application/json`. Send the session cookie on every call after login. The request body limit is 640 bytes. All text, including CLI replies, is encoded as JSON.

| Path | Request | Response |
| --- | --- | --- |
| `/api/login` | Empty or `{}`, with `X-Password-Hash` header | Session cookie and dashboard snapshot |
| `/api/firmware` | `{}` | Running version, build date, board, target, maximum upload size in bytes and whether the active Bluetooth PIN is accepted (`bluetoothPinLogin`) |
| `/api/state` | `{}` | Build role, name, board, radio settings, readings and role-specific statistics |
| `/api` | `{"commands":["set tx 10","get tx"],"state":true}` | Ordered CLI `replies` and optional updated dashboard in one response |
| `/api/logout` | `{}` | Deletes this browser's cookie |
| `/api/chat` | `{"since":0}` | Joined channels with stable thread IDs, recent messages, cursor and boot ID |
| `/api/channels`, `/api/join` | `{}` or `{"name":"#local"}` with optional `key` | Updated channel list |
| `/api/messages` | `{"since":12,"bootId":1234}` | Recent messages and next `cursor`. A different boot ID returns the current window |
| `/api/send` | `{"channel":0,"text":"Hello","since":12}` | Updated messages after queuing a transmission. Optionally include the channel’s `thread` to detect a changed slot. For a direct message, use the recipient’s full hex public key in `peer` in place of `channel` |
| `/api/contact` | `{"id":"<full public key>"}` or `{"name":"Robin"}` | Stored contact details or `contact: null`. An ambiguous name returns `ambiguous: true`. With a full key, send `"action":"favourite"` and a boolean `favourite`, or `"action":"delete"`. Deletion returns the updated stored count. |
| `/api/contacts` | `{"offset":0}` | Total stored, up to 16 contacts and the next offset, or `-1` at the end |

CLI batches accept up to eight lines of up to 159 bytes each. The firmware validates the batch shape, then runs the commands in order with normal CLI semantics. CLI errors are returned in the corresponding reply. Malformed requests and unsupported actions return a JSON `error`. A signed-out request to a protected API returns HTTP 401. That response and a successful logout include a `bluetoothPinLogin` boolean for the sign-in form. Repeated failed logins return HTTP 429 during a 30-second cooldown.

### Sign-in exchange

Use the same `X-Password-Hash` header for login and direct uploads. Its value is the default OpenSSL SHA-512-crypt string, `$6$<salt>$<digest>`, using 5,000 rounds. The browser generates a 16-character random salt for every login. The verifier accepts salts of 1–16 characters from the crypt alphabet (`./0-9A-Za-z`) and the standard 86-character digest.

```sh
hash=$(openssl passwd -6 -noverify) &&
curl --fail-with-body -c cookies.txt -X POST -H "X-Password-Hash: $hash" "$node/api/login"
```
