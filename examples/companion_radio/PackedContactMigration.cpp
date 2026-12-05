#if MESH_PACKED_CONTACTS
#include "PackedContacts.h"
#include <helpers/AdvertDataHelpers.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <dirent.h>
#include <unistd.h>

namespace {
struct LegacyContact {
  uint8_t key[32], name[32], type, flags, unused, sync[4], pathLength, timestamp[4], path[MAX_PATH_SIZE],
          modified[4], lat[4], lon[4];
  void unpack(ContactInfo& c) const {
    memcpy(c.id.pub_key, key, sizeof(key));
    memcpy(c.name, name, sizeof(name));
    c.name[sizeof(c.name) - 1] = 0;
    c.type = type;
    c.flags = flags;
    c.out_path_len = pathLength;
    memcpy(c.out_path, path, sizeof(path));
    memcpy(&c.sync_since, sync, 4);
    memcpy(&c.last_advert_timestamp, timestamp, 4);
    memcpy(&c.lastmod, modified, 4);
    memcpy(&c.gps_lat, lat, 4);
    memcpy(&c.gps_lon, lon, 4);
  }
};
static_assert(sizeof(LegacyContact) == 152, "contacts3 layout");

struct Migrated { uint8_t key[PUB_KEY_SIZE]; uint32_t time; };

// Return zero for a missing or invalid advert, and a negative value for an I/O error.
int readAdvert(const char* path, uint8_t* bytes, ContactInfo& advertised) {
  FILE* f = fopen(path, "rb");
  if (!f) return errno == ENOENT || errno == EIO ? 0 : -1;
  size_t n = fread(bytes, 1, MAX_TRANS_UNIT, f);
  // newlib may leave the FILE error flag set without preserving errno. Keep
  // an unreadable source for inspection and continue with other identities.
  bool complete = !ferror(f) && (n < MAX_TRANS_UNIT ? feof(f) : fgetc(f) == EOF && !ferror(f));
  fclose(f);
#ifdef ESP32
  delay(1); // yield between signature checks when migrating a full address book
#endif
  return complete && PackedContacts::fromAdvert(bytes, n, advertised, true) ? n : 0;
}
}

bool PackedContacts::migrate(const ContactRecoveryFilter& filter, bool recoverCachedAdverts) {
  char legacy[96], marker[96], directory[96], blob[128];
  snprintf(legacy, sizeof(legacy), "%s/contacts3", root);
  snprintf(marker, sizeof(marker), "%s/c4-ready", root);
  snprintf(directory, sizeof(directory), "%s/bl", root);

  FILE* f = fopen(marker, "rb");
  if (f) {
    int version = fgetc(f);
    bool empty = feof(f);
    fclose(f);
    if (version == '4') return true;
    if (!empty) return false;  // leave an unknown format untouched
  } else if (errno != ENOENT) return false;

  // The legacy list is authoritative. Recover additional signed adverts only
  // for a damaged list or an explicitly requested first-boot recovery.
  unsigned count = 0;
  bool recover = true;
  uint8_t bytes[MAX_TRANS_UNIT];
  ContactInfo c{}, advertised;
  f = fopen(legacy, "rb");
  if (f) {
    LegacyContact row;
    bool ok = true;
    size_t n;
    // A smaller build must reject an oversized address book before reclaiming
    // any of its signed adverts. Empty slots are not persistent contacts.
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return false; }
    long size = ftell(f);
    if (size < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return false; }
    if (size_t(size) / sizeof(row) > MAX_CONTACTS) {
      unsigned needed = 0;
      while (fread(&row, 1, sizeof(row), f) == sizeof(row)) {
        row.unpack(c);
        if (row.type && !c.isEmptySlot() && ++needed > MAX_CONTACTS) { fclose(f); return false; }
      }
      if (ferror(f) || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return false; }
    }
    while ((n = fread(&row, 1, sizeof(row), f)) == sizeof(row)) {
      if (!row.type) continue;
      row.unpack(c);
      if (c.isEmptySlot()) continue;
      c.storage_slot = count++;
      char prefix[17];
      mesh::Utils::toHex(prefix, c.id.pub_key, 8);
      snprintf(blob, sizeof(blob), "%s/%s", directory, prefix);
      int len = readAdvert(blob, bytes, advertised);
      if (len < 0) { ok = false; break; }
      if (len && !advertised.id.matches(c.id)) len = 0;
      // On a retry the raw file may already have been reclaimed. put() keeps
      // the checked advert for the same key in the already migrated slot.
      if (!put(c, len ? bytes : nullptr, len) || !get(c.storage_slot, advertised) ||
          !advertised.id.matches(c.id)) { ok = false; break; }
      if (len && unlink(blob) && errno != ENOENT) { ok = false; break; }
    }
    recover = count < MAX_CONTACTS && (n != 0 || recoverCachedAdverts);
    if (ferror(f)) ok = false;
    fclose(f);
    if (!ok) return false;
  } else if (errno != ENOENT) return false;

  DIR* dir = opendir(directory);
  if (!dir && errno != ENOENT) return false;
  bool ok = true;
  const char* stage = "listing legacy adverts";
  if (dir) {
    // SPIFFS garbage collection may move entries while files are reclaimed.
    // Take a list of names before changing the directory.
    using Name = char[17];
    size_t namesCount = 0;
    std::unique_ptr<Name[]> names;
    for (unsigned pass = 0; pass < 2 && ok; ++pass) {
      size_t found = 0;
      for (;;) {
        errno = 0;
        auto* entry = readdir(dir);
        // ESP-IDF 4.x can report a previous file's EOF as EIO at directory
        // end. Its VFS clears that error after reporting it once.
        if (!entry && errno == EIO) {
          errno = 0;
          entry = readdir(dir);
        }
        if (!entry) { ok = !errno; break; }
        const char* name = entry->d_name;
        if (strlen(name) != 16 || strspn(name, "0123456789abcdefABCDEF") != 16) continue;
        if (pass) {
          if (found >= namesCount) { ok = false; break; }
          memcpy(names[found], name, sizeof(Name));
        }
        ++found;
      }
      if (!pass && ok && found) {
        namesCount = found;
        names.reset(new (std::nothrow) Name[namesCount]);
        if (!names) ok = false;
        rewinddir(dir);
      } else if (found != namesCount) ok = false;
    }
    closedir(dir);
    if (ok) stage = "reading committed contacts";
    std::unique_ptr<Migrated[]> known;
    std::bitset<MAX_CONTACTS> favourites;
    if (recover && namesCount) {
      known.reset(new (std::nothrow) Migrated[MAX_CONTACTS]{});
      if (!known) ok = false;
      for (unsigned i = 0; ok && i < MAX_CONTACTS; ++i) {
        if (!occupied(i)) continue;
        ok = get(i, c);
        if (ok) {
          memcpy(known[i].key, c.id.pub_key, PUB_KEY_SIZE);
          known[i].time = c.lastmod;
          favourites[i] = c.isFav();
        }
      }
    }
    for (size_t i = 0; ok && i < namesCount; ++i) {
      snprintf(blob, sizeof(blob), "%s/%s", directory, names[i]);
      stage = "reading cached advert";
      int len = readAdvert(blob, bytes, c);
      if (len < 0) { ok = false; break; }
      if (!len) continue; // leave damaged or unreadable records available for inspection
      if (recover && filter.allowsRecovery(c.type, mesh::Packet::getPathHashCount(bytes[1]))) {
        int target = -1, oldest = -1;
        bool exists = false;
        for (unsigned i = 0; i < MAX_CONTACTS; ++i) {
          if (!occupied(i)) { if (target < 0) target = i; continue; }
          if (c.id.matches(known[i].key)) { exists = true; break; }
          // Contacts with surviving local metadata take precedence during recovery.
          if (i >= count && !favourites[i] && (oldest < 0 || known[i].time < known[oldest].time ||
              (known[i].time == known[oldest].time && memcmp(known[i].key, known[oldest].key, PUB_KEY_SIZE) < 0))) oldest = i;
        }
        if (!exists) {
          if (target < 0 && oldest >= 0 && (c.lastmod > known[oldest].time ||
              (c.lastmod == known[oldest].time && memcmp(c.id.pub_key, known[oldest].key, PUB_KEY_SIZE) > 0))) target = oldest;
          if (target >= 0) {
            stage = "writing recovered contact";
            c.storage_slot = target;
            if (!put(c, bytes, len) || !get(target, advertised) || !advertised.id.matches(c.id)) { ok = false; break; }
            memcpy(known[target].key, c.id.pub_key, PUB_KEY_SIZE);
            known[target].time = c.lastmod;
          }
        }
      }
      stage = "removing migrated advert";
      if (unlink(blob) && errno != ENOENT) ok = false;
    }
  }
  if (!ok) {
    printf("Contact migration stopped while %s (errno %d)\n", stage, errno);
    return false;
  }
  f = fopen(marker, "wb");
  if (!f) return false;
  ok = fputc('4', f) != EOF;
  if (fclose(f)) ok = false;
  if (ok) unlink(legacy);
  return ok;
}
#endif
