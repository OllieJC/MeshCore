#pragma once
// ConsolePage.h is private to the embedded web library. Build targets used by
// the node and the embedded page are exported separately.
#include "ConsoleTarget.h"

#if defined(RP2040_PLATFORM) || (defined(ESP32) && !defined(WEB_REPEATER))
#include <SHA256.h>
#include <new>
#ifdef RP2040_PLATFORM
#include "PicoFirmwareSlot.h"
#else
#include <helpers/OtaSlot.h>
#endif
#endif

namespace nodeweb {
#if defined(ESP32) && defined(WEB_REPEATER)
static uint32_t webStage;
inline bool ownsStage() {
  auto& ota = the_mesh.firmwareUpdater();
  return webStage && ota.sessionId() == webStage && ota.localStageActive();
}
inline const WebFirmware* firmware() {
  static const WebFirmware backend = {
    MESH_WEB_TARGET, []() -> size_t { return the_mesh.firmwareUpdater().slotSize(); },
    [](size_t size, const uint8_t* digest, char* error) {
      if (the_mesh.firmwareFetchActive()) { strcpy(error, "An OTA fetch is active"); return false; }
      auto& ota = the_mesh.firmwareUpdater();
      if (!ota.beginLocalStage(size, digest, "web", error)) return false;
      webStage = ota.sessionId();
      return true;
    },
    [](uint8_t* data, size_t len) { return ownsStage() && the_mesh.firmwareUpdater().appendLocalStage(data, len); },
    []() {
      auto& ota = the_mesh.firmwareUpdater();
      return ownsStage() && ota.finishLocalStage(nullptr) && ota.selectForBoot(nullptr);
    },
    []() { if (ownsStage()) the_mesh.firmwareUpdater().cancelLocalStage(); webStage = 0; },
    []() { board.reboot(); }
  };
  return &backend;
}
#elif defined(ESP32) || defined(RP2040_PLATFORM)
#ifdef RP2040_PLATFORM
static PicoFirmwareSlot webSlot;
#else
static Esp32SlotIo webSlot;
#endif
// Allocate the streaming checksum only while writing an image.
struct UploadHash { SHA256 hash; uint8_t expected[32]; };
static UploadHash* uploadHash;
inline const WebFirmware* firmware() {
#ifdef RP2040_PLATFORM
  static const bool cleaned = (webSlot.cleanOrphan(), true);
  (void)cleaned;
#endif
  static const WebFirmware backend = {
    MESH_WEB_TARGET,
    []() -> size_t { return webSlot.slotSize(); },
    [](size_t size, const uint8_t* digest, char*) {
      uploadHash = new (std::nothrow) UploadHash;
      if (!uploadHash) return false;
      if (!webSlot.beginWrite(size)) { delete uploadHash; uploadHash = nullptr; return false; }
      memcpy(uploadHash->expected, digest, 32);
      return true;
    },
    [](uint8_t* data, size_t len) {
      if (!webSlot.append(data, len)) return false;
      uploadHash->hash.update(data, len);
      return true;
    },
    []() {
      uint8_t digest[32];
      uploadHash->hash.finalize(digest, sizeof(digest));
      if (memcmp(digest, uploadHash->expected, sizeof(digest)) || !webSlot.endWrite() || !webSlot.setInactiveAsBoot()) return false;
      delete uploadHash; uploadHash = nullptr;
      return true;
    },
    []() { webSlot.abortWrite(); delete uploadHash; uploadHash = nullptr; },
    []() { board.reboot(); }
  };
  return &backend;
}
#else
inline const WebFirmware* firmware() { return nullptr; }
#endif
}
