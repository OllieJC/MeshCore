#if MESH_PACKED_CONTACTS
#include "PackedContacts.h"
#include <helpers/AdvertDataHelpers.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace {
// File format c4: slot, body size, body, CRC32 (little endian on ESP32).
// An empty body deletes the slot. Only complete CRC-checked records are applied.
struct Header { uint16_t slot, size; };
constexpr size_t overhead = sizeof(Header) + sizeof(uint32_t);
constexpr size_t maxBody = MAX_TRANS_UNIT + 1 + 12 + 32 + 1 + 8 + 4 + MAX_PATH_SIZE;
struct Record {
  Header h;
  uint8_t body[maxBody];
};

uint32_t crc32(uint32_t crc, const void* data, size_t len) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  while (len--) {
    crc ^= *p++;
    for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
  }
  return crc;
}

uint32_t checksum(const Record& r) {
  return ~crc32(crc32(~0u, &r.h, sizeof(r.h)), r.body, r.h.size);
}

bool readRecord(FILE* f, Record& r) {
  uint32_t crc;
  return fread(&r.h, 1, sizeof(r.h), f) == sizeof(r.h) && r.h.size <= sizeof(r.body) &&
         fread(r.body, 1, r.h.size, f) == r.h.size && fread(&crc, 1, sizeof(crc), f) == sizeof(crc) &&
         crc == checksum(r);
}

bool writeRecord(FILE* f, const Record& r) {
  uint32_t crc = checksum(r);
  return fwrite(&r.h, 1, sizeof(r.h), f) == sizeof(r.h) && fwrite(r.body, 1, r.h.size, f) == r.h.size &&
         fwrite(&crc, 1, sizeof(crc), f) == sizeof(crc);
}

struct Reader {
  const uint8_t* p;
  size_t left;
  bool take(void* dest, size_t len) {
    if (len > left) return false;
    memcpy(dest, p, len);
    p += len;
    left -= len;
    return true;
  }
};

size_t pathBytes(uint8_t len) {
  return len == OUT_PATH_UNKNOWN ? 0 : (len & 63) * ((len >> 6) + 1);
}

enum Overrides { Name = 1, Type = 2, Location = 4, Timestamp = 8 };

uint16_t encode(uint8_t* out, const ContactInfo& c, const uint8_t* advert, uint8_t length) {
  ContactInfo advertised{};
  if (length && (!PackedContacts::fromAdvert(advert, length, advertised, false) ||
                 !advertised.id.matches(c.id))) return 0;
  size_t pathLen = pathBytes(c.out_path_len);
  if (pathLen > MAX_PATH_SIZE) return 0;
  uint8_t* p = out;
  auto add = [&](const void* data, size_t len) { memcpy(p, data, len); p += len; };
  *p++ = length;
  if (length) add(advert, length);
  else add(c.id.pub_key, PUB_KEY_SIZE);
  uint8_t mask = 0;
  if (strncmp(c.name, advertised.name, sizeof(c.name))) mask |= Name;
  if (c.type != advertised.type) mask |= Type;
  if (c.gps_lat != advertised.gps_lat || c.gps_lon != advertised.gps_lon) mask |= Location;
  if (c.last_advert_timestamp != advertised.last_advert_timestamp) mask |= Timestamp;
  *p++ = mask;
  *p++ = c.flags;
  *p++ = c.out_path_len;
  add(&c.lastmod, 4);
  add(&c.sync_since, 4);
  add(c.out_path, pathLen);
  if (mask & Type) *p++ = c.type;
  if (mask & Location) { add(&c.gps_lat, 4); add(&c.gps_lon, 4); }
  if (mask & Timestamp) add(&c.last_advert_timestamp, 4);
  if (mask & Name) add(c.name, strnlen(c.name, sizeof(c.name)));
  return p - out;
}

bool decode(const uint8_t* body, uint16_t size, ContactInfo& c) {
  if (!size) return false;
  Reader r{body + 1, size_t(size - 1)};
  unsigned length = body[0];
  c = ContactInfo{};
  if (length) {
    if (length > r.left || !PackedContacts::fromAdvert(r.p, length, c, false)) return false;
    r.p += length;
    r.left -= length;
  } else if (!r.take(c.id.pub_key, PUB_KEY_SIZE)) return false;
  uint8_t mask;
  if (!r.take(&mask, 1) || mask > 15 || !r.take(&c.flags, 1) || !r.take(&c.out_path_len, 1) ||
      !r.take(&c.lastmod, 4) || !r.take(&c.sync_since, 4)) return false;
  size_t pathLen = pathBytes(c.out_path_len);
  if (pathLen > MAX_PATH_SIZE || !r.take(c.out_path, pathLen)) return false;
  if ((mask & Type) && !r.take(&c.type, 1)) return false;
  if ((mask & Location) && (!r.take(&c.gps_lat, 4) || !r.take(&c.gps_lon, 4))) return false;
  if ((mask & Timestamp) && !r.take(&c.last_advert_timestamp, 4)) return false;
  if (mask & Name) {
    memset(c.name, 0, sizeof(c.name));
    if (r.left > sizeof(c.name) || !r.take(c.name, r.left)) return false;
    c.name[sizeof(c.name) - 1] = 0;
  }
  return !r.left;
}
} // namespace

bool PackedContacts::fromAdvert(const uint8_t* b, size_t len, ContactInfo& c, bool verify) {
  // The companion stores flood-format adverts with transport codes stripped.
  if (!b || len < 2 || b[0] != ((PAYLOAD_TYPE_ADVERT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD) ||
      !mesh::Packet::isValidPathLen(b[1])) return false;
  const size_t head = 2 + pathBytes(b[1]);
  const size_t fixed = head + PUB_KEY_SIZE + 4 + SIGNATURE_SIZE;
  if (len <= fixed || len - fixed > MAX_ADVERT_DATA_SIZE) return false;
  const uint8_t* app = b + fixed;
  unsigned fields = 1 + ((app[0] & ADV_LATLON_MASK) ? 8 : 0) + ((app[0] & ADV_FEAT1_MASK) ? 2 : 0) +
                        ((app[0] & ADV_FEAT2_MASK) ? 2 : 0);
  if (fields >= len - fixed || !(app[0] & ADV_NAME_MASK)) return false;
  AdvertDataParser parser(app, len - fixed);
  if (!parser.isValid() || !parser.hasName() || parser.getType() == ADV_TYPE_NONE) return false;
  c = ContactInfo{};
  c.id = mesh::Identity(b + head);
  if (verify) {
    uint8_t signedData[PUB_KEY_SIZE + 4 + MAX_ADVERT_DATA_SIZE];
    memcpy(signedData, b + head, PUB_KEY_SIZE + 4);
    memcpy(signedData + PUB_KEY_SIZE + 4, app, len - fixed);
    if (!c.id.verify(b + head + PUB_KEY_SIZE + 4, signedData, PUB_KEY_SIZE + 4 + len - fixed)) return false;
  }
  memcpy(&c.last_advert_timestamp, b + head + PUB_KEY_SIZE, 4);
  c.lastmod = c.last_advert_timestamp; // fallback for advert-only recovery
  c.out_path_len = OUT_PATH_UNKNOWN;
  strncpy(c.name, parser.getName(), sizeof(c.name) - 1);
  c.type = parser.getType();
  c.gps_lat = parser.getIntLat();
  c.gps_lon = parser.getIntLon();
  return true;
}

void PackedContacts::path(char* out, unsigned group, const char* suffix) const {
  snprintf(out, 96, "%s/c4-%x%s", root, group, suffix);
}

bool PackedContacts::scan(unsigned g) {
  char name[96], bak[96];
  path(name, g);
  path(bak, g, ".old");
  if (access(name, F_OK) && errno == ENOENT && !access(bak, F_OK) && rename(bak, name)) return false;
  for (unsigned i = g; i < MAX_CONTACTS; i += groups) offsets[i] = 0;
  ends[g] = live[g] = 0;
  repair[g] = false;
  FILE* f = fopen(name, "rb");
  if (!f) return errno == ENOENT;
  Record r;
  bool ok = true;
  uint16_t sizes[(MAX_CONTACTS + groups - 1) / groups] = {};
  while (true) {
    int ch = fgetc(f);
    if (ch == EOF) { ok = !ferror(f); break; }
    ungetc(ch, f);
    if (!readRecord(f, r)) {
      // A short last append leaves the previous version live. Never append past it.
      repair[g] = feof(f) || (fgetc(f) == EOF && !ferror(f));
      ok = repair[g];
      break;
    }
    if (r.h.slot >= MAX_CONTACTS || r.h.slot % groups != g) { ok = false; break; }
    auto& previous = sizes[r.h.slot / groups];
    live[g] -= previous;
    previous = r.h.size ? overhead + r.h.size : 0;
    live[g] += previous;
    offsets[r.h.slot] = r.h.size ? ends[g] + 1 : 0;
    ends[g] += overhead + r.h.size;
  }
  fclose(f);
  return ok;
}

bool PackedContacts::begin() {
  ready = false;
  dirty.reset();
  bool ok = true;
  for (unsigned g = 0; g < groups; ++g) if (!scan(g)) ok = false;
  return ready = ok;
}

int PackedContacts::freeSlot() const {
  if (ready) for (int i = 0; i < MAX_CONTACTS; ++i) if (!occupied(i)) return i;
  return -1;
}

bool PackedContacts::read(unsigned slot, uint8_t* data, uint16_t& size) const {
  if (!occupied(slot)) return false;
  char name[96];
  path(name, slot % groups);
  FILE* f = fopen(name, "rb");
  if (!f) return false;
  Record r;
  bool ok = !fseek(f, offsets[slot] - 1, SEEK_SET) && readRecord(f, r) && r.h.slot == slot && r.h.size;
  fclose(f);
  if (ok) { size = r.h.size; memcpy(data, r.body, size); }
  return ok;
}

bool PackedContacts::get(unsigned slot, ContactInfo& c, uint8_t* advert, uint8_t* length) const {
  uint8_t body[maxBody];
  uint16_t size;
  if (!read(slot, body, size) || !decode(body, size, c)) return false;
  c.storage_slot = slot;
  if (length) *length = body[0];
  if (advert) memcpy(advert, body + 1, body[0]);
  return true;
}

bool PackedContacts::compact(unsigned g) {
  char name[96], tmp[96], bak[96];
  path(name, g); path(tmp, g, ".tmp"); path(bak, g, ".old");
  FILE* src = fopen(name, "rb");
  if (!src) return false;
  FILE* dst = fopen(tmp, "wb");
  if (!dst) { fclose(src); return false; }
  Record r;
  bool ok = true;
  for (unsigned i = g; ok && i < MAX_CONTACTS; i += groups) {
    if (occupied(i)) ok = !fseek(src, offsets[i] - 1, SEEK_SET) && readRecord(src, r) &&
                          r.h.slot == i && writeRecord(dst, r);
  }
  fclose(src);
  if (fclose(dst)) ok = false;
  if (!ok) return false;
  // Read back every live slot before replacing the only committed generation.
  dst = fopen(tmp, "rb");
  if (!dst) return false;
  for (unsigned i = g; ok && i < MAX_CONTACTS; i += groups) {
    if (occupied(i)) ok = readRecord(dst, r) && r.h.slot == i;
  }
  ok = ok && fgetc(dst) == EOF && !ferror(dst);
  fclose(dst);
  if (!ok || (unlink(bak) && errno != ENOENT) || rename(name, bak)) return false;
  if (rename(tmp, name)) { ready = scan(g); return false; }
  ready = scan(g);
  if (ready) unlink(bak);
  return ready;
}

bool PackedContacts::append(unsigned slot, const uint8_t* body, uint16_t size) {
  if (!ready || slot >= MAX_CONTACTS) return false;
  unsigned g = slot % groups;
  if (repair[g] || ends[g] - live[g] > std::max(uint32_t(1024), live[g] / 2)) {
    if (!compact(g)) return false;
  }
  char name[96];
  path(name, g);
  Record r;
  uint32_t previous = 0;
  if (occupied(slot)) {
    uint16_t oldSize;
    if (!read(slot, r.body, oldSize)) return false;
    if (oldSize == size && !memcmp(r.body, body, size)) return true;
    previous = overhead + oldSize;
  } else if (!size) return true;
  r.h = {uint16_t(slot), size};
  if (size) memcpy(r.body, body, size);
  FILE* f = fopen(name, "ab");
  if (!f) return false;
  bool ok = writeRecord(f, r);
  if (fclose(f)) ok = false;
  if (!ok) {
    ready = scan(g);
    if (!ready) return false;
    if (!size) return !occupied(slot);
    uint16_t committed;
    return read(slot, r.body, committed) && committed == size && !memcmp(r.body, body, size);
  }
  offsets[slot] = size ? ends[g] + 1 : 0;
  ends[g] += overhead + size;
  live[g] = live[g] - previous + (size ? overhead + size : 0);
  return true;
}

bool PackedContacts::put(const ContactInfo& c, const uint8_t* advert, uint8_t length) {
  if (!c.type || c.isEmptySlot()) return false;
  uint8_t saved[MAX_TRANS_UNIT];
  if (!advert && occupied(c.storage_slot)) {
    ContactInfo previous;
    if (!get(c.storage_slot, previous, saved, &length)) return false;
    if (previous.id.matches(c.id)) advert = saved;
    else length = 0; // reusing the slot for a manually added contact
  }
  uint8_t body[maxBody];
  uint16_t size = encode(body, c, advert, length);
  if (!size || !append(c.storage_slot, body, size)) return false;
  dirty[c.storage_slot] = false;
  return true;
}

bool PackedContacts::erase(unsigned slot) {
  if (!append(slot, nullptr, 0)) return false;
  dirty[slot] = false;
  return true;
}
#endif
