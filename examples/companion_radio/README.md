# Companion contact storage

ThinkNode M5 companion builds keep each saved contact and its latest signed advert together in SPIFFS. Other ESP32 SPIFFS companions can opt in with `-D MESH_PACKED_CONTACTS=1`. The build's `MAX_CONTACTS` and the user's auto-add, hop and overwrite settings still apply.

On first boot the firmware imports the saved address book, including favourites, permissions, routes and manually added contacts. A healthy list keeps its membership. If the list is missing or ends mid-record, recovery fills spare slots with the newest eligible signed adverts. A repair build can set `-D MESH_RECOVER_CACHED_ADVERTS=1` to request that recovery after an empty or rewritten list. Unreadable legacy adverts stay on disk.

The new format uses CRC-checked records in 16 files. An interrupted migration resumes on boot. Older firmware reads the legacy format, so keep a pre-upgrade filesystem backup if you plan to downgrade.
