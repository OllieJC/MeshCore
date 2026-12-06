# Web console

Wi-Fi station and Ethernet builds include the web console by default. Run `wifi` or `eth` in the node CLI to find its IP address, then open `http://<node-ip>/` on the same LAN. Run `web` to check whether the console is listening.

Sign in with the admin password or, when offered, the active Bluetooth pairing PIN. The node needs the correct UTC time for sign-in. Use NTP or set its clock through a local connection. Use HTTP only on a trusted LAN. Anyone who captures the sign-in hash or session cookie can reuse it.

Use **Terminal** for CLI commands and **Settings** to configure the services in your build. Companions also offer chat, contacts and an optional map. See the [network commands and build flags](cli_commands.md#network-services).

On a companion, **Send Again** resends a message with its original packet hash. The node tracks repeats for its eight most recent distinct outgoing chat packets. Select the repeat count to see up to four recent radio observations.

**Overview → Filesystem storage** shows used and free bytes on the mounted node filesystem.
On repeater builds with `LOG_ALWAYS=1`, **Logging** lists rotating files newest first,
plus any saved ad-hoc capture. Select a file to read it, page through its entries,
or download its text. **Refresh** reads the latest file sizes and packets. Choose **Info** for summaries
or **Debug** for full packet bytes, then select **Apply level**. The setting persists
after reboot and also applies to manual captures.

## HTTPS

For TLS 1.2 on an ESP32 web build, run `git submodule update --init lib/MeshBearSSL/upstream` and add `-DMESH_WEB_TLS=1` to the target’s build flags. HTTP then redirects to HTTPS.

The node creates a self-signed certificate on the first HTTPS connection. Before signing in, compare its SHA-256 fingerprint with `web fingerprint` over USB. To install your own certificate and private key, open **Settings → HTTPS certificate**.

## Firmware

On builds that support network updates, open **Firmware** and upload the application `.bin` for the displayed target. Use the merged image for a full USB flash. The tab also provides a command-line upload example. After reboot, check the running version.
