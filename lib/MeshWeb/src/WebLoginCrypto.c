#include <helpers/WebConsoleConfig.h>
#if MESH_WEB || !defined(ARDUINO)
#include "WebLoginCrypto.h"
#include <string.h>

#include "../../ed25519/sha512.h"
#ifdef ESP_PLATFORM
#include <mbedtls/sha512.h>
#include <mbedtls/version.h>
#endif

void webWipe(void* memory, size_t size) {
  volatile uint8_t* p = (volatile uint8_t*)memory;
  while (size--) *p++ = 0;
}

int webEqual(const void* a, const void* b, size_t size) {
  const uint8_t* x = a;
  const uint8_t* y = b;
  volatile uint8_t diff = 0;
  for (size_t i = 0; i < size; ++i) diff |= x[i] ^ y[i];
  return diff == 0;
}

// HMAC-SHA-512 with a 64-byte key and a 32-byte tag.
void webSessionMac(uint8_t out[32], const uint8_t key[64], const char* message) {
  uint8_t digest[64];
  uint8_t pad[128];
  sha512_context state;
  memset(pad, 0x36, sizeof(pad));
  for (size_t i = 0; i < 64; ++i) pad[i] ^= key[i];
  sha512_init(&state);
  sha512_update(&state, pad, sizeof(pad));
  sha512_update(&state, (const uint8_t*)message, strlen(message));
  sha512_final(&state, digest);
  for (size_t i = 0; i < sizeof(pad); ++i) pad[i] ^= 0x36 ^ 0x5c;
  sha512_init(&state);
  sha512_update(&state, pad, sizeof(pad));
  sha512_update(&state, digest, sizeof(digest));
  sha512_final(&state, digest);
  webWipe(pad, sizeof(pad));
  memcpy(out, digest, 32);
  webWipe(&state, sizeof(state));
  webWipe(digest, sizeof(digest));
}

// Ulrich Drepper's SHA-crypt specification, restricted to MeshCore's credential lengths.
void webCryptStart(WebCrypt* w, const char* password, const char* salt, size_t saltLen) {
  const uint8_t* pw = (const uint8_t*)password;
  const uint8_t* s = (const uint8_t*)salt;
  size_t len = strlen(password);
  uint8_t tmp[64];
  sha512_context ctx;
  w->passwordLen = len;
  w->saltLen = saltLen;
  w->round = 0;

  sha512_init(&ctx);
  sha512_update(&ctx, pw, len);
  sha512_update(&ctx, s, saltLen);
  sha512_update(&ctx, pw, len);
  sha512_final(&ctx, tmp);

  sha512_init(&ctx);
  sha512_update(&ctx, pw, len);
  sha512_update(&ctx, s, saltLen);
  sha512_update(&ctx, tmp, len);
  for (size_t n = len; n; n >>= 1) {
    if (n & 1) sha512_update(&ctx, tmp, 64);
    else sha512_update(&ctx, pw, len);
  }
  sha512_final(&ctx, w->digest);

  sha512_init(&ctx);
  for (size_t i = 0; i < len; ++i) sha512_update(&ctx, pw, len);
  sha512_final(&ctx, tmp);
  memcpy(w->passwordBytes, tmp, len);
  sha512_init(&ctx);
  for (unsigned i = 0; i < 16u + w->digest[0]; ++i) sha512_update(&ctx, s, saltLen);
  sha512_final(&ctx, tmp);
  memcpy(w->saltBytes, tmp, saltLen);
  webWipe(&ctx, sizeof(ctx));
  webWipe(tmp, sizeof(tmp));
}

static size_t append(uint8_t* out, const uint8_t* bytes, size_t n) {
  memcpy(out, bytes, n);
  return n;
}

int webCryptStep(WebCrypt* w) {
  uint8_t input[64 + 2 * sizeof(w->passwordBytes) + sizeof(w->saltBytes)];
  for (unsigned i = 0; i < 16 && w->round < 5000; ++i, ++w->round) {
    unsigned odd = w->round & 1;
    size_t n = odd ? append(input, w->passwordBytes, w->passwordLen) : append(input, w->digest, 64);
    if (w->round % 3) n += append(input + n, w->saltBytes, w->saltLen);
    if (w->round % 7) n += append(input + n, w->passwordBytes, w->passwordLen);
    n += odd ? append(input + n, w->digest, 64) : append(input + n, w->passwordBytes, w->passwordLen);
#ifdef ESP_PLATFORM
#if MBEDTLS_VERSION_MAJOR >= 3
    int rc = mbedtls_sha512(input, n, w->digest, 0);
#else
    int rc = mbedtls_sha512_ret(input, n, w->digest, 0);
#endif
#else
    int rc = sha512(input, n, w->digest);
#endif
    if (rc) { webWipe(input, sizeof(input)); return -1; }
  }
  webWipe(input, sizeof(input));
  return w->round == 5000;
}

int webCryptMatches(const WebCrypt* w, const char* encoded) {
  static const char digits[] = "./0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
  const uint8_t* d = w->digest;
  char tag[86];
  // SHA-512-crypt emits triples (0,21,42), (22,43,1), (44,2,23), ...
  for (unsigned i = 0, a = 0; i < 21; ++i, a = (a + 22) % 63) {
    uint32_t v = ((uint32_t)d[a] << 16) | ((uint32_t)d[(a + 21) % 63] << 8) | d[(a + 42) % 63];
    for (unsigned j = 0; j < 4; ++j, v >>= 6) tag[4*i+j] = digits[v & 63];
  }
  tag[84] = digits[d[63] & 63];
  tag[85] = digits[d[63] >> 6];
  int match = webEqual(tag, encoded, sizeof(tag));
  webWipe(tag, sizeof(tag));
  return match;
}
#endif
