#include <helpers/WebConsoleConfig.h>
#if MESH_WEB || !defined(ARDUINO)
#include "WebLogin.h"
#include "WebLoginCrypto.h"

namespace {
template<size_t N> void putHex(JsonDocument& out, const char* field, const uint8_t (&bytes)[N]) {
  static const char digits[] = "0123456789abcdef";
  char hex[2*N+1];
  for (size_t i = 0; i < N; ++i) {
    hex[2*i] = digits[bytes[i] >> 4];
    hex[2*i+1] = digits[bytes[i] & 15];
  }
  hex[2*N] = 0;
  out[field] = hex;
}

int digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

template<size_t N> bool getHex(JsonVariantConst value, uint8_t (&out)[N]) {
  JsonString s = value.as<JsonString>();
  if (!s || s.size() != 2*N) return false;
  for (size_t i = 0; i < N; ++i) {
    int hi = digit(s.c_str()[2*i]), lo = digit(s.c_str()[2*i+1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = (hi << 4) | lo;
  }
  return true;
}
}

void WebLogin::expire(uint32_t now) {
  for (auto& slot : slots)
    if (slot.pending && now - slot.issued >= 30000) slot.pending = false;
}

bool WebLogin::issue(uint32_t now, RandomBytes random, JsonDocument& out) {
  if (!initialized) {
    if (!random(secret, sizeof(secret)) || !webBoxPublicKey(publicKey, secret)) return false;
    initialized = true;
  }
  auto& slot = slots[next];
  slot.pending = false;
  if (!random(slot.nonce, sizeof(slot.nonce))) return false;
  slot.issued = now;
  slot.pending = true;
  next = (next + 1) % (sizeof(slots)/sizeof(slots[0]));
  putHex(out, "nonce", slot.nonce);
  putHex(out, "serverPublicKey", publicKey);
  return true;
}

bool WebLogin::verify(uint32_t now, JsonObjectConst input, const WebCredentials& credentials,
                      char (&matched)[16]) {
  matched[0] = 0;
  uint8_t nonce[24];
  if (!getHex(input["nonce"], nonce)) return false;
  expire(now);
  for (auto& slot : slots) {
    if (!slot.pending || memcmp(slot.nonce, nonce, sizeof(nonce)) != 0) continue;
    slot.pending = false;
    uint8_t clientKey[32], box[80], digest[64];
    if (input.size() != 3 || !getHex(input["clientPublicKey"], clientKey) ||
        !getHex(input["proof"], box) || !webBoxOpenDigest(digest, box, nonce, clientKey, secret)) return false;
    if (webDigestMatches(digest, nonce, credentials.password)) {
      strcpy(matched, credentials.password);
      return true;
    }
    if (credentials.bluetoothPin) {
      snprintf(matched, sizeof(matched), "%06lu", (unsigned long)credentials.bluetoothPin);
      if (webDigestMatches(digest, nonce, matched)) return true;
      memset(matched, 0, sizeof(matched));
    }
    return false;
  }
  return false;
}
#endif
