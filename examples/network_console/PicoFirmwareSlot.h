#pragma once
#include <LittleFS.h>
#include <PicoOTA.h>

// PicoOTA copies a raw application from LittleFS on reboot.
class PicoFirmwareSlot {
  static constexpr const char* path() { return "/mesh-web-ota.bin"; }
  File image;
  size_t written = 0;
public:
  size_t slotSize() const {
    FSInfo info;
    if (!LittleFS.info(info)) return 0;
    const size_t free = info.totalBytes - info.usedBytes;
    // Leave room for filesystem metadata and the bootloader's instruction file.
    const size_t reserve = 3 * info.blockSize;
    const size_t appSpace = uintptr_t(&_FS_start) - XIP_BASE;
    const size_t available = free > reserve ? free - reserve : 0;
    return available < appSpace ? available : appSpace;
  }
  bool beginWrite(size_t size) {
    if (size < 256 || size > slotSize()) return false;
    written = 0;
    image = LittleFS.open(path(), "w");
    return bool(image);
  }
  bool append(const uint8_t* data, size_t size) {
    // Preserve the board's second-stage flash bootloader.
    if (written < 256) {
      const size_t n = size < 256 - written ? size : 256 - written;
      if (memcmp(data, reinterpret_cast<const void*>(XIP_BASE + written), n)) return false;
    }
    if (image.write(data, size) != size) return false;
    written += size;
    return true;
  }
  bool endWrite() { image.close(); return true; }
  bool setInactiveAsBoot() {
    picoOTA.begin();
    return picoOTA.addFile(path(), 0, XIP_BASE, written) && picoOTA.commit();
  }
  void abortWrite() { image.close(); LittleFS.remove(path()); }
  void cleanOrphan() { if (LittleFS.exists(path())) LittleFS.remove(path()); }
};
