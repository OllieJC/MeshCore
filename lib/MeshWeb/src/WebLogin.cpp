#include <helpers/WebConsoleConfig.h>
#if MESH_WEB || !defined(ARDUINO)
#include "WebLogin.h"

void WebLogin::clear() {
  webWipe(entry, sizeof(entry));
  webWipe(&work, sizeof(work));
}

bool WebLogin::start(const char* hash, const WebCredentials& credentials) {
  static const char alphabet[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
  if (!hash || strncmp(hash, "$6$", 3)) return false;
  const char* salt = hash + 3;
  const size_t len = strspn(salt, alphabet);
  if (!len || len > 16 || salt[len] != '$' || strlen(salt + len + 1) != 86 ||
      strspn(salt + len + 1, alphabet) != 86) return false;
  checkingPin = !credentials.password || !*credentials.password || strlen(credentials.password) >= sizeof(entry);
  if (checkingPin) {
    if (!credentials.formatPin(entry)) return false;
  } else strcpy(entry, credentials.password);
  webCryptStart(&work, entry, salt, len);
  return true;
}

WebLogin::Result WebLogin::step(const char* hash, const WebCredentials& credentials, char (&matched)[16]) {
  int done = webCryptStep(&work);
  if (!done) return Pending;
  char pin[16] = {};
  credentials.formatPin(pin);
  const char* current = checkingPin ? pin : credentials.password;
  Result result = Denied;
  if (done > 0 && current && !strcmp(entry, current) && webCryptMatches(&work, hash + 4 + work.saltLen)) {
    strcpy(matched, entry);
    result = Accepted;
  } else if (done > 0 && !checkingPin && pin[0]) {
    checkingPin = true;
    strcpy(entry, pin);
    webCryptStart(&work, entry, hash + 3, work.saltLen);
    result = Pending;
  }
  webWipe(pin, sizeof(pin));
  if (result != Pending) clear();
  return result;
}
#endif
