# ThinkNode M5 Wi-Fi/BLE home screen

Open the first home page with the M5 joined to Wi-Fi.

1. With Bluetooth disconnected, check the unread count, `Wi-Fi: Connected`,
   the IP address, `BT: Disconnected` and a bold `Pin: 123456` (using the
   node’s actual six digits). Each row should have the same baseline spacing.
   Compare the address with `get wifi.ip`.
2. Connect the companion app over Bluetooth. On the next home-screen refresh,
   check that only the Bluetooth status changes to `BT: Connected`. Disconnect
   again and check that the PIN stays bold and in the same position.
3. Connect over companion TCP with Bluetooth disconnected. The Bluetooth row
   should still read `BT: Disconnected` and the PIN should remain visible.
4. Temporarily disconnect Wi-Fi. Check for `Wi-Fi: Disconnected` followed
   immediately by the Bluetooth and PIN rows. Restore Wi-Fi and check that
   the address returns on its own row once the station has an IP.
