#pragma once

#include <ctype.h>
#include <string.h>

namespace mesh {

inline const char* skipCLIWhitespace(const char* s) {
  while (isspace((unsigned char)*s)) s++;
  return s;
}

// Normalise in place before dispatch. Only fold the verb and known keyword positions.
inline char* normaliseCommand(char* command, char** reply = nullptr) {
  const char* src = skipCLIWhitespace(command);
  if (reply && strnlen(src, 5) == 5 && src[2] == '|') {
    memcpy(*reply, src, 3);  // Echo the companion command ID with its original case.
    *reply += 3;
    **reply = 0;
    src = skipCLIWhitespace(src + 3);
    command += 3;
  }

  char* dst = command;
  while (*src) {
    while (*src && !isspace((unsigned char)*src)) {
      *dst++ = tolower((unsigned char)*src);
      src++;
    }
    if (!*src) break;
    src++;  // consume one separator before terminating the keyword
    *dst = 0;

    // Keep literal arguments intact, including the separator used to clear a setting.
    static const char* const literal[] = {
      "password", "set guest.password", "set ro.password", "set bridge.secret",
      "set wifi.ssid", "set wifi.pwd", "set owner.info", "room.post", "send", "public",
      "ls", "cat", "rm"
    };
    for (const char* prefix : literal) {
      if (strcmp(command, prefix) == 0) {
        *dst++ = ' ';
        if (dst != src) memmove(dst, src, strlen(src) + 1);
        return command;
      }
    }

    src = skipCLIWhitespace(src);
    if (!*src) break;
    // Anything else is an argument, e.g. a node name, region name or sensor key.
    static const char* const beforeKeyword[] = {
      "get", "set", "gps", "region", "sensor", "log", "clock", "clear", "start", "reset",
      "powersaving", "gps guard", "gps advert", "region list", "set repeat", "set buzzer",
      "set cad", "set radio.rxgain", "set radio.fem.rxgain", "set radio.fem.txgain",
      "set fan", "set allow.read.only", "set advert.loc", "set loop.detect",
      "set bridge.enabled", "set bridge.source", "set ui.gps_action"
    };
    bool keyword = false;
    for (const char* prefix : beforeKeyword) {
      if (strcmp(command, prefix) == 0) {
        keyword = true;
        break;
      }
    }
    *dst++ = ' ';
    if (!keyword) {
      const char* end = src + strlen(src);
      while (end > src && isspace((unsigned char)end[-1])) end--;
      if (dst != src) memmove(dst, src, end - src);
      dst += end - src;
      break;
    }
  }
  *dst = 0;
  return command;
}

}  // namespace mesh
