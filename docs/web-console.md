# Network console

Open `http://<node-ip>/` from the same LAN. The node serves the whole page on port 80, including its styles and scripts. The theme follows the browser until you select Light or Dark. The sign-in proof protects the password or PIN against passive capture. HTTP still exposes the session cookie, commands and replies. Someone able to modify the page in transit can change the sign-in JavaScript. Use a trusted LAN. Set or change passwords over USB, since terminal commands and the separate port 23 CLI use cleartext.

Enter the node's admin password or, on a Bluetooth companion, its current six-digit pairing PIN. The sign-in form offers the Bluetooth PIN only when the node accepts one. A display-generated PIN works. Each successful sign-in sets an HTTP-only, same-site cookie for exactly 18 hours. Activity never extends it. Browsers can stay signed in independently across node reboots. The node needs the correct UTC time to check expiry. After a cold start, let the Olimex sync over NTP or set its clock over USB, then reload the page.

The cookie contains the issue and expiry times in Unix seconds and a 256-bit HMAC-SHA-512 tag. The node authenticates both times with its persistent private identity, a web-session-specific prefix and the credential used to sign in. It stores no individual sessions. Changing that credential or replacing the node identity invalidates affected cookies. Signing out deletes this browser's cookie. Anyone who copied it over HTTP can reuse it until expiry while the same credential and identity are in use.

- For a **repeater, room server or sensor**, use the existing admin password. On the Olimex repeater, the existing LAN policy requires setting a password over USB first. Run `eth.status` to find its address.
- On a **companion** without a saved admin password, you can set one with `password <value>` over USB. Use the companion client's local CLI on USB-protocol builds or USB serial at 115200 baud with a carriage return on builds with an unframed USB port. The saved `pass` preference is shared with the server roles. A Bluetooth companion can sign in immediately with its active pairing PIN.
- A **Wi-Fi observer** uses its existing Wi-Fi settings. The console is reachable while the observer is connected to the LAN. With both brokers off, run `web start` to join the saved network until reboot, then `get wifi.status` for its address.
- For a **Wi-Fi sensor**, build `Xiao_S3_WIO_sensor_wifi`. It uses the ESP32's saved station credentials or the `WIFI_SSID` and `WIFI_PWD` build flags.

The overview shows TX power and local sensor readings. Repeaters also show forwarding controls, radio and packet counters, and filter statistics. The terminal uses the firmware's normal CLI handler. On companions this is the same command set as the app's local CLI. Filesystem rescue commands remain available via USB. Companion builds additionally show saved contacts by device type, joined channels and recent channel and direct messages. Join a hashtag channel by name or supply a private channel name and 16-byte key in hex. The firmware retains eight recent messages in RAM independently of its companion app queue.

Run `web` in the CLI to check build support and see whether the console is off, waiting, listening on port 80, or suspended for OTA. On builds that include the console, `set web off` and `set web on` persist across boots. Turning off the web listener leaves the other management interfaces available. Use USB or another management connection to enable it again.

The existing binary companion and Ethernet CLI ports keep serving their clients. On ESP32 builds with Wi-Fi OTA, `start ota` hands port 80 to the existing update server until reboot. Follow the update URL in the CLI reply. Set `-D MESH_WEB=0` to omit the console from a network build.

## JSON API

All API requests use POST with `Content-Type: application/json`. Send the session cookie on every call after login. The request body limit is 640 bytes. All text, including CLI replies, is encoded as JSON.

| Path | Request | Response |
| --- | --- | --- |
| `/api/challenge` | `{}` | Fresh 24-byte nonce and the node's 32-byte public key, both hex |
| `/api/login` | `{"nonce":"…","clientPublicKey":"…","proof":"…"}` | Session cookie and dashboard snapshot |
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

The node creates an X25519 key pair in RAM for each boot. On sign-in it issues a 30-second nonce using the platform random source and retains the last four challenges for overlapping browsers. The browser generates a new X25519 key pair and UTF-8 encodes the entered credential. It computes `SHA-512(nonce_bytes || credential_bytes)`, then encrypts that 64-byte digest with NaCl `box` (X25519-XSalsa20-Poly1305) using the same nonce, the node's public key and the browser's secret key. The login POST contains only the nonce, the browser's public key and the 80-byte authenticated ciphertext, all hex. The browser bundles TweetNaCl locally for use on HTTP LAN addresses.

The node consumes the challenge before opening the box, recomputes the digest with its configured admin password or active six-digit PIN and compares it in constant time. A retry requires a new challenge. Reopen the page after upgrading an older node so the browser uses this sign-in flow.
