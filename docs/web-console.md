# Network console

Open `http://<node-ip>/` from the same LAN. The node serves the whole page on port 80, including its styles and scripts. The theme follows the browser until you select Light or Dark. The browser hashes the admin password or PIN locally with a fresh random salt. Over plain HTTP, anyone who captures the hash can reuse it for sign-in or firmware uploads until that credential changes. A captured PIN hash also permits offline guessing. HTTP exposes session cookies, commands and replies, so use a trusted LAN. Set or change passwords over USB, since terminal commands and the separate port 23 CLI use cleartext.

Enter the node's admin password or, on a Bluetooth companion, its current six-digit pairing PIN. The sign-in form offers the Bluetooth PIN only when the node accepts one. A display-generated PIN works. Each successful sign-in sets an HTTP-only, same-site cookie for exactly 18 hours. Activity never extends it. Browsers can stay signed in independently across node reboots. The node needs the correct UTC time to check expiry. After a cold start, let the Olimex sync over NTP or set its clock over USB, then reload the page.

The cookie contains the issue and expiry times in Unix seconds and a 256-bit HMAC-SHA-512 tag. The node authenticates both times with its persistent private identity, a web-session-specific prefix and the credential used to sign in. It stores no individual sessions. Changing that credential or replacing the node identity invalidates affected cookies. Signing out deletes this browser's cookie. Anyone who copied it over HTTP can reuse it until expiry while the same credential and identity are in use.

- For a **repeater, room server or sensor**, use the existing admin password. On the Olimex repeater, the existing LAN policy requires setting a password over USB first. Run `eth.status` to find its address.
- On a **companion** without a saved admin password, you can set one with `password <value>` over USB. Use the companion client's local CLI on USB-protocol builds or USB serial at 115200 baud with a carriage return on builds with an unframed USB port. The saved `pass` preference is shared with the server roles. A Bluetooth companion can sign in immediately with its active pairing PIN.
- A **Wi-Fi observer** uses its existing Wi-Fi settings. The console is reachable while the observer is connected to the LAN. With both brokers off, run `web start` to join the saved network until reboot, then `get wifi.status` for its address.
- For a **Wi-Fi sensor**, build `Xiao_S3_WIO_sensor_wifi`. It uses the ESP32's saved station credentials or the `WIFI_SSID` and `WIFI_PWD` build flags.

The overview shows TX power and local sensor readings. Repeaters also show forwarding controls, radio and packet counters, and filter statistics. The terminal uses the firmware's normal CLI handler. On companions this is the same command set as the app's local CLI. Filesystem rescue commands remain available via USB. Companion builds additionally show saved contacts by device type, joined channels and recent channel and direct messages. Join a hashtag channel by name or supply a private channel name and 16-byte key in hex. The firmware retains eight recent messages in RAM independently of its companion app queue.

Run `web` in the CLI to check build support and see whether the console is off, waiting, listening on port 80, or suspended for OTA. On builds that include the console, `set web off` and `set web on` persist across boots. Turning off the web listener leaves the other management interfaces available. Use USB or another management connection to enable it again.

The existing binary companion and Ethernet CLI ports keep serving their clients. On ESP32 builds with Wi-Fi OTA, `start ota` hands port 80 to the existing update server until reboot. Follow the update URL in the CLI reply. Set `-D MESH_WEB=0` to omit the console from a network build.

## Firmware

Open **Firmware** to see the running version, build date, board and PlatformIO target. Choose the application `.bin` for that exact target and select **Install and reboot**. Use the application image produced by `build.sh`. Keep `-merged.bin` for a full USB flash. Keep the tab open to see which firmware returns after reboot. On ESP32 repeaters, the page checks the running image against the uploaded file. **Last OTA result** gives the tested version and the reason for a rollback. Any admin can reopen Firmware later or run `ota result` in the terminal. Older firmware can report its running image but may have no saved boot result.

ESP32 builds stream the application into the inactive OTA partition. Repeaters use the existing battery gate, SHA-256 verification and radio-health rollback. A transfer that stalls for 15 seconds is cancelled. An incomplete image, wrong target or checksum failure leaves the current firmware running. An ESP32 board without a second application partition shows build information only. Pico W uses PicoOTA and requires enough free LittleFS space for the raw image. Its stock 512 KiB filesystem is smaller than the current Wi-Fi companion application, so that configuration needs a USB UF2 update. nRF52 Ethernet builds offer build information and use their existing USB or Bluetooth DFU update path.

### Direct upload

The **Upload from the command line** section of the Firmware tab includes standalone Bash commands with the current node address. They use curl, shasum and an OpenSSL with `passwd -6` support. On macOS, if the system LibreSSL lacks that option, use Homebrew OpenSSL.

```sh
node=http://10.20.21.70
image=firmware.bin
hash=$(openssl passwd -6 -noverify) &&
sha=$(shasum -a 256 "$image" | awk '{print $1}') &&
curl --fail-with-body -H 'Expect:' -H 'Content-Type: application/octet-stream' \
  -H "X-Password-Hash: $hash" -H "X-Firmware-SHA256: $sha" \
  --data-binary "@$image" "$node/api/firmware/upload"
```

OpenSSL prompts locally for the admin password or active Bluetooth PIN. The upload endpoint accepts the raw application binary with its exact Content-Length. It checks the file’s SHA-256 separately from authentication and restarts the node after verification.

The optional checkout helper uses Python 3 and the same OpenSSL executable on your PATH. For automation, `--password-stdin` reads one credential line from standard input.

```sh
python3 scripts/web-ota.py http://10.20.21.70 firmware.bin
python3 scripts/web-ota.py --password-stdin http://10.20.21.70 firmware.bin < /run/secrets/meshcore_admin
```

With an existing signed-in session in a curl cookie jar, the same endpoint accepts:

```sh
image=Olimex_ESP32_PoE_SX1262_repeater-VERSION.bin
digest=$(shasum -a 256 "$image" | cut -d ' ' -f 1)
curl --fail-with-body --cookie cookies.txt -H 'Expect:' \
  -H 'Content-Type: application/octet-stream' -H "X-Firmware-SHA256: $digest" \
  --data-binary "@$image" http://10.20.21.70/api/firmware/upload
```

A successful upload returns HTTP 200 with `{"rebooting":true}` after verification and boot selection. A connection loss after verification can coincide with the reboot. Check the running version before retrying.

## JSON API

JSON requests use POST with `Content-Type: application/json`. Send the session cookie on every call after login. The request body limit is 640 bytes. All text, including CLI replies, is encoded as JSON.

| Path | Request | Response |
| --- | --- | --- |
| `/api/login` | Empty or `{}`, with `X-Password-Hash` header | Session cookie and dashboard snapshot |
| `/api/firmware` | `{}` | Running version, build date, board, target and maximum upload size in bytes |
| `/api/state` | `{}` | Build role, name, board, radio settings, readings and role-specific statistics |
| `/api` | `{"commands":["set tx 10","get tx"],"state":true}` | Ordered CLI `replies` and optional updated dashboard in one response |
| `/api/logout` | `{}` | Deletes this browser's cookie |
| `/api/chat` | `{"since":0}` | Channels and messages after the cursor |
| `/api/channels`, `/api/join` | `{}` or `{"name":"#local"}` with optional `key` | Updated channel list |
| `/api/messages` | `{"since":12}` | Recent messages and next `cursor` |
| `/api/send` | `{"channel":0,"text":"Hello","since":12}` | Updated messages after queuing a channel transmission |
| `/api/contacts` | `{"offset":0}` | Up to 16 contacts and the next offset, or `-1` at the end |

CLI batches accept up to eight lines of up to 159 bytes each. The firmware validates the batch shape, then runs the commands in order with normal CLI semantics. CLI errors are returned in the corresponding reply. Malformed requests and unsupported actions return a JSON `error`. A signed-out request to a protected API returns HTTP 401. That response and a successful logout include a `bluetoothPinLogin` boolean for the sign-in form. Repeated failed logins return HTTP 429 during a 30-second cooldown.

### Sign-in exchange

Use the same `X-Password-Hash` header for login and direct uploads. Its value is the default OpenSSL SHA-512-crypt string, `$6$<salt>$<digest>`, using 5,000 rounds. The browser generates a 16-character random salt for every login. The verifier accepts salts of 1–16 characters from the crypt alphabet (`./0-9A-Za-z`) and the standard 86-character digest.

```sh
hash=$(openssl passwd -6 -noverify) &&
curl --fail-with-body -c cookies.txt -X POST -H "X-Password-Hash: $hash" "$node/api/login"
```
