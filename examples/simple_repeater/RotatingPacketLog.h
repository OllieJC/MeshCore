#pragma once
#if LOG_ALWAYS
#include "PacketLogDetail.h"

#ifndef LOG_ALWAYS_FILECOUNT
#define LOG_ALWAYS_FILECOUNT 16
#endif
#ifndef LOG_ALWAYS_FILESIZE
#define LOG_ALWAYS_FILESIZE (16 * 1024)
#endif
static_assert(LOG_ALWAYS_FILECOUNT >= 1 && LOG_ALWAYS_FILECOUNT <= 16, "Choose 1 to 16 packet log files");
static_assert(LOG_ALWAYS_FILESIZE >= 256 && LOG_ALWAYS_FILESIZE <= 16384, "Choose 256 to 16384 bytes per log");

class RotatingPacketLog {
  // Each slot identifies its contents independently. Boot never needs a write cursor
  // in a second file, and a browser can detect when its selected file was recycled.
  struct Header { uint32_t id, complement; };
  FILESYSTEM* fs = nullptr;
  uint32_t ids[LOG_ALWAYS_FILECOUNT] = {};
  uint32_t latest = 0, errors = 0;
  PacketLogFlag mode{"/log_always"};
  bool sealed = false;

  static unsigned slot(uint32_t id) { return (id - 1) % LOG_ALWAYS_FILECOUNT; }
  static void name(unsigned index, char (&path)[16]) { snprintf(path, sizeof(path), "/pktlog%02u", index); }
  bool valid(uint32_t id) const { return id && ids[slot(id)] == id; }
public:
  void begin(FILESYSTEM* store) {
    fs = store;
    mode.load(fs);
    for (unsigned i = 0; i < LOG_ALWAYS_FILECOUNT; ++i) {
      char path[16]; name(i, path);
      if (!fs->exists(path)) continue;
      File f = fsOpenRead(fs, path);
      Header h;
      if (f && f.read((uint8_t*)&h, sizeof(h)) == sizeof(h) && h.id && h.id == ~h.complement && slot(h.id) == i) {
        ids[i] = h.id;
        if (h.id > latest) {
          latest = h.id;
          uint8_t last;
          sealed = f.size() > sizeof(h) && (!f.seek(f.size()-1) || f.read(&last, 1) != 1 || last != '\n');
        }
      }
      f.close();
    }
  }

  uint32_t failedWrites() const { return errors; }
  bool writeLine(const char* line, size_t len) {
    if (append(line, len)) return true;
    ++errors;
    return false;
  }
  static constexpr size_t recordCapacity = LOG_ALWAYS_FILESIZE - sizeof(Header);
  bool always() const { return mode.get(); }
  uint32_t newest() const { return latest; }
  bool setAlways(bool on) { return mode.set(fs, on); }

  bool append(const char* line, size_t len) {
    if (!len || len > recordCapacity) return false;
    char path[16];
    if (latest && !sealed) {
      name(slot(latest), path);
#if defined(NRF52_PLATFORM) || defined(STM32_PLATFORM)
      File f = fs->open(path, FILE_O_WRITE);
#else
      File f = fs->open(path, "a");
#endif
      if (!f) return false;
      if (f.size() >= sizeof(Header) && f.size() <= LOG_ALWAYS_FILESIZE - len) {
        sealed = f.write((const uint8_t*)line, len) != len;
        f.close();
        return !sealed;
      }
      f.close();
    }
    if (latest == UINT32_MAX) return false;
    const uint32_t id = latest + 1;
    const unsigned index = slot(id);
    name(index, path);
    File f = fsOpenWrite(fs, path);
    if (!f) return false;
    ids[index] = 0;
    Header h{id, ~id};
    if (f.write((const uint8_t*)&h, sizeof(h)) != sizeof(h)) { f.close(); sealed = true; return false; }
    latest = ids[index] = id;
    sealed = f.write((const uint8_t*)line, len) != len;
    f.close();
    return !sealed;
  }

  // ID zero exposes the existing ad-hoc capture, with no header.
  bool read(uint32_t id, uint32_t offset, char* dst, size_t capacity, uint32_t& size, size_t& count) {
    if (id && !valid(id)) return false;
    char path[16] = "/packet_log";
    if (id) name(slot(id), path);
    if (!fs->exists(path)) return false;
    File f = fsOpenRead(fs, path);
    const size_t header = id ? sizeof(Header) : 0;
    if (!f || f.size() < header) return false;
    size = f.size() - header;
    if (offset > size) return false;
    count = size - offset;
    if (count > capacity) count = capacity;
    bool ok = !count || (f.seek(header + offset) && f.read((uint8_t*)dst, count) == (int)count);
    f.close();
    return ok;
  }

  bool clear() {
    for (unsigned i = 0; i < LOG_ALWAYS_FILECOUNT; ++i) {
      char path[16]; name(i, path);
      if (fs->exists(path) && !fs->remove(path)) return false;
      ids[i] = 0;
    }
    // Do not reuse an ID while the web console may still be reading it.
    sealed = true;
    return true;
  }
};
#endif
