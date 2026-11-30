#include <helpers/WebConsoleConfig.h>
#if MESH_WEB || !defined(ARDUINO)
#include "WebLoginCrypto.h"
#include <string.h>

// ESP-IDF provides libsodium on the Olimex. Other network targets use the
// compatible public-domain box primitives and MeshCore's existing SHA-512.
// ESP32 BLE builds also need that smaller backend to fit their OTA slot.
#if defined(ESP_PLATFORM) && !defined(BLE_PIN_CODE) && __has_include(<sodium/crypto_box.h>)
#include <sodium/core.h>
#include <sodium/crypto_auth_hmacsha512.h>
#include <sodium/crypto_box.h>
#include <sodium/crypto_hash_sha512.h>
#include <sodium/crypto_scalarmult.h>
#include <sodium/utils.h>
#define WEB_SODIUM 1
#else
#include "../vendor/tweetnacl/box.inc"
#include "../../ed25519/sha512.h"
#endif

void webWipe(void* memory, size_t size) {
  volatile uint8_t* p = (volatile uint8_t*)memory;
  while (size--) *p++ = 0;
}

int webEqual(const void* a, const void* b, size_t size) {
#if WEB_SODIUM
  return sodium_memcmp(a, b, size) == 0;
#else
  return vn(a, b, size) == 0;
#endif
}

// HMAC-SHA-512 with a 64-byte key and a 32-byte tag.
void webSessionMac(uint8_t out[32], const uint8_t key[64], const char* message) {
  uint8_t digest[64];
#if WEB_SODIUM
  crypto_auth_hmacsha512_state state;
  crypto_auth_hmacsha512_init(&state, key, 64);
  crypto_auth_hmacsha512_update(&state, (const uint8_t*)message, strlen(message));
  crypto_auth_hmacsha512_final(&state, digest);
#else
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
#endif
  memcpy(out, digest, 32);
  webWipe(&state, sizeof(state));
  webWipe(digest, sizeof(digest));
}

int webBoxPublicKey(uint8_t publicKey[32], const uint8_t secretKey[32]) {
#if WEB_SODIUM
  if (sodium_init() < 0) return 0;
#endif
  return crypto_scalarmult_base(publicKey, secretKey) == 0;
}

int webBoxOpenDigest(uint8_t digest[64], const uint8_t box[80], const uint8_t nonce[24],
                     const uint8_t clientKey[32], const uint8_t secretKey[32]) {
#if WEB_SODIUM
  return crypto_box_open_easy(digest, box, 80, nonce, clientKey, secretKey) == 0;
#else
  // NaCl's original API pads the first 16 ciphertext and 32 plaintext bytes.
  // Reject non-contributory X25519 keys, as libsodium's box API does.
  uint8_t shared[32], key[32], padded[96] = {0}, plain[96];
  static const uint8_t zero[32] = {0};
  crypto_scalarmult(shared, secretKey, clientKey);
  int ok = crypto_verify_32(shared, zero) != 0;
  if (ok) {
    crypto_core_hsalsa20(key, zero, shared, sigma);
    memcpy(padded + 16, box, 80);
    ok = crypto_secretbox_open(plain, padded, sizeof(padded), nonce, key) == 0;
    if (ok) memcpy(digest, plain + 32, 64);
  }
  webWipe(shared, sizeof(shared)); webWipe(key, sizeof(key)); webWipe(plain, sizeof(plain));
  return ok;
#endif
}

int webDigestMatches(const uint8_t digest[64], const uint8_t nonce[24], const char* credential, const uint8_t* imageHash) {
  if (!credential) return 0;
  size_t len = strlen(credential);
  if (len == 0 || len > 15) return 0; // MeshCore's credential store is 16 bytes including NUL.
  uint8_t salted[24 + 15 + 32], expected[64];
  memcpy(salted, nonce, 24);
  memcpy(salted + 24, credential, len);
  if (imageHash) { memcpy(salted + 24 + len, imageHash, 32); len += 32; }
#if WEB_SODIUM
  crypto_hash_sha512(expected, salted, 24 + len);
#else
  sha512(salted, 24 + len, expected);
#endif
  int match = webEqual(expected, digest, sizeof(expected));
  webWipe(salted, sizeof(salted)); webWipe(expected, sizeof(expected));
  return match;
}
#endif
