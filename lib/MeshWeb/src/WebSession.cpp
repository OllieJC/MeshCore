#include <helpers/WebConsoleConfig.h>
#if MESH_WEB || !defined(ARDUINO)
#include "WebSession.h"
#include "WebLoginCrypto.h"
#include <Utils.h>

namespace WebSession {
namespace {
constexpr size_t prefixLength = tokenLength - 64;

bool timestamp(const char* field, uint32_t& epoch) {
  uint64_t value = 0;
  for (size_t i = 0; i < 10; ++i) {
    if (field[i] < '0' || field[i] > '9') return false;
    value = value * 10 + (field[i] - '0');
  }
  epoch = static_cast<uint32_t>(value);
  return value == epoch && field[10] == '.';
}

bool tag(char* hex, const char* token, const WebCredentials& credentials, const char* entry) {
  if (!entry || !*entry || strlen(entry) >= 16 || !credentials.readSecret) return false;
  // The fixed-width timestamps delimit the variable-length credential at the end.
  static const char domain[] = "MeshCore/web-session/v1:";
  char message[sizeof(domain) + prefixLength + 15];
  snprintf(message, sizeof(message), "%s%.*s%s", domain, (int)prefixLength, token, entry);
  uint8_t secret[64] = {}, mac[32];
  bool ok = credentials.readSecret(secret) && !mesh::Utils::isZeroes(secret, sizeof(secret));
  if (ok) {
    webSessionMac(mac, secret, message);
    mesh::Utils::toHex(hex, mac, sizeof(mac));
  }
  webWipe(secret, sizeof(secret));
  webWipe(message, sizeof(message));
  return ok;
}
}

bool issue(Token& token, const WebCredentials& credentials, const char* entry) {
  uint32_t now = credentials.epoch;
  if (!now || now > UINT32_MAX - lifetime) return false;
  snprintf(token, prefixLength + 1, "%010lu.%010lu.", (unsigned long)now, (unsigned long)(now + lifetime));
  return tag(token + prefixLength, token, credentials, entry);
}

bool accepts(const char* token, const WebCredentials& credentials) {
  if (!token || strlen(token) != tokenLength) return false;
  uint32_t iat, exp;
  if (!timestamp(token, iat) || !timestamp(token + 11, exp) || !iat ||
      credentials.epoch < iat || credentials.epoch >= exp || exp - iat != lifetime) return false;
  char mac[65];
  auto matches = [&](const char* entry) {
    return tag(mac, token, credentials, entry) && webEqual(mac, token + prefixLength, 64);
  };
  if (matches(credentials.password)) return true;
  char pin[16];
  return credentials.formatPin(pin) && matches(pin);
}
}
#endif
