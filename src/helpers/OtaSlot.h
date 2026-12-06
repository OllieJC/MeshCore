#pragma once
#include <stdint.h>
#include <stddef.h>

// The staging slot engine's only view of flash, so the session machine is
// host-testable. The ESP32 implementation wraps esp_ota_*; the nRF52
// implementation stages into Slot B and swaps via the status page; host
// tests inject a RAM-backed fake.
class OtaSlotIo {
public:
  virtual ~OtaSlotIo() {}
  virtual uint32_t slotSize() const = 0;            // inactive slot size, bytes
  virtual uint32_t sourceSize() const = 0;          // running slot size, bytes
  virtual bool beginWrite(uint32_t image_size) = 0; // esp_ota_begin()
  virtual bool append(const uint8_t* data, size_t len) = 0;   // esp_ota_write()
  virtual bool readSource(uint32_t off, uint8_t* out, size_t len) = 0;
  virtual bool readStaged(uint32_t off, uint8_t* out, size_t len) = 0;
  virtual bool endWrite() = 0;                      // esp_ota_end()
  virtual void abortWrite() = 0;                    // esp_ota_abort()
  // Point the bootloader at the inactive slot (esp_ota_set_boot_partition()).
  // The engine calls this for apply (flip forward) and rollback (flip back).
  virtual bool setInactiveAsBoot() = 0;
  // nRF52 swap direction. Defaults forward to setInactiveAsBoot for the ESP32
  // flip; NrfSlotIo overrides both to append a swap job and reset. The staged
  // direction carries the staged and running sizes and digests so the loader
  // journal can prove what it swapped; the previous direction reads them from
  // the journal instead.
  virtual bool requestBootStaged(uint32_t new_size, const uint8_t new_sha[32],
                                 uint32_t old_size, const uint8_t old_sha[32]) {
    (void)new_size;
    (void)new_sha;
    (void)old_size;
    (void)old_sha;
    return setInactiveAsBoot();
  }
  virtual bool requestBootPrevious() { return setInactiveAsBoot(); }
  // nRF52 trial handshake. Defaults are inert for ESP32, which tracks the
  // verdict only through /ota_pend.
  virtual bool confirmRunning() { return true; }
  // Read the SHA the loader expects the running image to match, if the loader
  // left an expectation. Returns false when no expectation is owed.
  virtual bool expectedRunning(uint32_t* size, uint8_t sha[32]) {
    (void)size;
    (void)sha;
    return false;
  }
};

#ifdef ESP32
#include <esp_ota_ops.h>

class Esp32SlotIo : public OtaSlotIo {
  const esp_partition_t* _inactive = esp_ota_get_next_update_partition(nullptr);
  const esp_partition_t* _running = esp_ota_get_running_partition();
  esp_ota_handle_t _handle = 0;
  bool _begun = false;

public:
  uint32_t slotSize() const override { return _inactive && _inactive != _running ? _inactive->size : 0; }
  uint32_t sourceSize() const override { return _running ? _running->size : 0; }

  bool beginWrite(uint32_t image_size) override {
    _begun = false;
    if (!image_size || image_size > slotSize()) return false;
    if (esp_ota_begin(_inactive, OTA_WITH_SEQUENTIAL_WRITES, &_handle) != ESP_OK) {
      _handle = 0;
      return false;
    }
    _begun = true;
    return true;
  }
  bool append(const uint8_t* data, size_t len) override {
    return esp_ota_write(_handle, data, len) == ESP_OK;
  }
  bool readSource(uint32_t off, uint8_t* out, size_t len) override {
    return _running != nullptr && esp_partition_read(_running, off, out, len) == ESP_OK;
  }
  bool readStaged(uint32_t off, uint8_t* out, size_t len) override {
    return _inactive != nullptr && esp_partition_read(_inactive, off, out, len) == ESP_OK;
  }
  bool endWrite() override {
    if (!_begun) return false;
    bool ok = esp_ota_end(_handle) == ESP_OK;
    _handle = 0;
    _begun = false;
    return ok;
  }
  void abortWrite() override {
    if (_handle != 0) {
      esp_ota_abort(_handle);
      _handle = 0;
    }
    _begun = false;
  }
  bool setInactiveAsBoot() override {
    return _inactive != nullptr && esp_ota_set_boot_partition(_inactive) == ESP_OK;
  }
};
#endif
