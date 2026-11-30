#include "WebFirmware.h"
#include <string.h>

void FirmwareTargetCheck::feed(const uint8_t* bytes, size_t count, const char* target) {
  const size_t len = strlen(target);
  if (!len || len > sizeof(recent) || found) return;
  while (count--) {
    const uint8_t c = *bytes++;
    if (!c && seen >= len) {
      const size_t start = (next + sizeof(recent) - len) % sizeof(recent);
      const size_t first = len < sizeof(recent) - start ? len : sizeof(recent) - start;
      if (!memcmp(recent + start, target, first) && !memcmp(recent, target + first, len - first)) {
        found = true;
        return;
      }
    }
    recent[next++] = c;
    if (next == sizeof(recent)) next = 0;
    if (seen < len) ++seen;
  }
}

bool FirmwareTargetCheck::espAppHeader(size_t offset, const uint8_t* bytes, size_t count) {
  // ESP image header, then the app descriptor magic after the first segment header.
  static const uint8_t appMagic[] = {0x32, 0x54, 0xcd, 0xab};
  for (size_t i = 0; i < count && offset + i < 36; ++i) {
    size_t pos = offset + i;
    if ((!pos && bytes[i] != 0xe9) || (pos >= 32 && bytes[i] != appMagic[pos-32])) return false;
  }
  return true;
}
