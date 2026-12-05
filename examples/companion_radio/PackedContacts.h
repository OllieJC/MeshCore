#pragma once

#if MESH_PACKED_CONTACTS
#if defined(ARDUINO) && !defined(ESP32)
#error "Packed contact storage requires ESP32 SPIFFS"
#endif
#include <bitset>
#include <helpers/ContactInfo.h>

class ContactRecoveryFilter {
public:
  virtual bool allowsRecovery(uint8_t type, uint8_t hops) const = 0;
};

// ESP32 VFS. Each slot owns its contact and optional signed advert. Only offsets
// live in RAM; replacing a full slot commits the eviction in the same record.
class PackedContacts {
  static constexpr unsigned groups = 16;
  const char* root;
  uint32_t offsets[MAX_CONTACTS] = {}; // file offset + 1, zero for an empty slot
  uint32_t ends[groups] = {}, live[groups] = {};
  bool repair[groups] = {};
  bool ready = false;
  std::bitset<MAX_CONTACTS> dirty;

  void path(char* out, unsigned group, const char* suffix = "") const;
  bool scan(unsigned group);
  bool compact(unsigned group);
  bool append(unsigned slot, const uint8_t* data, uint16_t size);
  bool read(unsigned slot, uint8_t* data, uint16_t& size) const;

public:
  explicit PackedContacts(const char* directory) : root(directory) {}
  bool begin();
  // Opt in for repairs when old firmware has rewritten a damaged contact list.
  bool migrate(const ContactRecoveryFilter& filter, bool recoverCachedAdverts = false);
  void disable() { ready = false; }
  bool occupied(unsigned slot) const { return slot < MAX_CONTACTS && offsets[slot]; }
  void markDirty(unsigned slot) { if (slot < MAX_CONTACTS) dirty[slot] = true; }
  bool isDirty(unsigned slot) const { return slot < MAX_CONTACTS && dirty[slot]; }
  int freeSlot() const;
  bool get(unsigned slot, ContactInfo& contact, uint8_t* advert = nullptr, uint8_t* length = nullptr) const;
  bool put(const ContactInfo& contact, const uint8_t* advert = nullptr, uint8_t length = 0);
  bool erase(unsigned slot);
  static bool fromAdvert(const uint8_t* advert, size_t len, ContactInfo& contact, bool verify);
};
#endif
