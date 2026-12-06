#pragma once
#ifdef ESP32
#include <esp_spiffs.h>
#elif defined(RP2040_PLATFORM)
#include <LittleFS.h>
#elif defined(NRF52_PLATFORM)
#include <InternalFileSystem.h>
#endif

namespace nodeweb {
inline void storageInfo(JsonDocument& out) {
  size_t total = 0, used = 0;
#ifdef ESP32
  if (esp_spiffs_info(nullptr, &total, &used) != ESP_OK) return;
#elif defined(RP2040_PLATFORM)
  FSInfo info;
  if (!LittleFS.info(info)) return;
  total = info.totalBytes;
  used = info.usedBytes;
#elif defined(NRF52_PLATFORM)
  InternalFS._lockFS();
  auto* fs = InternalFS._getFS();
  size_t blocks = 0;
  auto count = [](void* data, lfs_block_t) -> int { ++*static_cast<size_t*>(data); return 0; };
  if (fs->cfg && lfs_traverse(fs, count, &blocks) == 0) {
    total = fs->cfg->block_count * fs->cfg->block_size;
    used = blocks * fs->cfg->block_size;
  }
  InternalFS._unlockFS();
#endif
  if (total && used <= total) {
    out["storage"]["used"] = used;
    out["storage"]["free"] = total - used;
  }
}
}
