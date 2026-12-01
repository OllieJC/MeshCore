# ThinkNode M5 Wi-Fi/BLE companion

The Bluetooth companion home screen shows `BT: Connected` or `BT: Disconnected`
with the bold six-digit pairing PIN on the next line.

On the `ThinkNode_M5_companion_radio_wifi_ble` build, tap the user button to
reach **Time**, immediately before **Hibernate**. The page shows the node's
clock in 24-hour format and the date as `yyyy-mm-dd`, both using its saved
`tz.offset` in hours. Opening the page takes a snapshot. The display holds
that time and date until you reopen the page or long-press for a sync.
The clock keeps running when Wi-Fi disconnects.

NTP is on by default. It uses the DHCP time server when supplied and falls
back to `pool.ntp.org`. On the Time page, **ntp sync: long press** requests a
fresh sync and updates the displayed time when a reply arrives. If Wi-Fi is
down, the request waits for a connection. Automatic NTP replies keep the
clock accurate without redrawing the page.

Run `ntp` in the terminal to check the last reply. `set ntp off` and
`set ntp on` persist across restarts. Turning NTP off hides the button hint and
leaves the clock visible.
