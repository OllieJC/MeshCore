#pragma once
#include "PersistUtil.h"
#include <MeshCore.h>
#include <Utils.h>

// A missing (or incomplete) marker selects the default on existing installations.
class PacketLogFlag {
  const char* path;
  bool enabled = false;
public:
  explicit PacketLogFlag(const char* name) : path(name) {}
  void load(FILESYSTEM* fs) {
    if (!fs->exists(path)) { enabled = false; return; }
    File f = fsOpenRead(fs, path);
    uint8_t byte;
    enabled = f && f.size() == 1 && f.read(&byte, 1) == 1 && byte == 1;
    f.close();
  }
  bool get() const { return enabled; }
  bool set(FILESYSTEM* fs, bool on) {
    if (on == enabled) return true;
    if (on) {
      File f = fsOpenWrite(fs, path);
      const uint8_t byte = 1;
      bool ok = f && f.write(&byte, 1) == 1;
      f.close();
      if (!ok) return false;
    } else if (!fs->remove(path)) return false;
    enabled = on;
    return true;
  }
};

class PacketLogFrame {
  uint8_t bytes[MAX_TRANS_UNIT];
  size_t size = 0;
public:
  static constexpr size_t summaryCapacity = 192;
  static constexpr size_t lineCapacity = summaryCapacity + 5 + MAX_TRANS_UNIT * 2 + 1;

  void capture(const uint8_t* raw, int len) {
    size = len > 0 && (size_t)len <= sizeof(bytes) ? (size_t)len : 0;
    if (size) memcpy(bytes, raw, size);
  }

  // Normal slots take the whole line. For very small configured slots, continue
  // on byte boundaries and label each continuation with its byte offset.
  template<typename Sink>
  void write(char (&line)[lineCapacity], size_t n, size_t limit, Sink emit) const {
    memcpy(line+n, " raw=", 5);
    n += 5;
    size_t offset = 0;
    do {
      size_t count = (limit - n - 1) / 2;
      if (count > size - offset) count = size - offset;
      mesh::Utils::toHex(line+n, bytes+offset, count);
      n += 2*count;
      line[n++] = '\n';
      if (!emit(line, n)) return;
      offset += count;
      if (offset < size) n = snprintf(line, sizeof(line), "  raw+%u=", (unsigned)offset);
    } while (offset < size);
  }
};
