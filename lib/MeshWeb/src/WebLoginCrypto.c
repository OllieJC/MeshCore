#include <helpers/WebConsoleConfig.h>
#if MESH_WEB || !defined(ARDUINO)
#include "WebLoginCrypto.h"
#include <string.h>

// ESP-IDF provides libsodium on the Olimex. Other network targets use the
// compatible public-domain box primitives and MeshCore's existing SHA-512.
// ESP32 BLE builds also need that smaller backend to fit their OTA slot.
#if defined(ESP_PLATFORM) && !defined(BLE_PIN_CODE) && __has_include(<sodium/crypto_box.h>)
#include <sodium/core.h>
#include <sodium/crypto_box.h>
#include <sodium/crypto_hash_sha512.h>
#include <sodium/crypto_scalarmult.h>
#include <sodium/utils.h>
#define WEB_SODIUM 1
#else
#include "../vendor/tweetnacl/box.inc"
#include "../../ed25519/sha512.h"
#endif

static void wipe(void* memory, size_t size) {
  volatile uint8_t* p = (volatile uint8_t*)memory;
  while (size--) *p++ = 0;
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
  wipe(shared, sizeof(shared)); wipe(key, sizeof(key)); wipe(plain, sizeof(plain));
  return ok;
#endif
}

int webDigestMatches(const uint8_t digest[64], const uint8_t nonce[24], const char* credential) {
  if (!credential) return 0;
  size_t len = strlen(credential);
  if (len == 0 || len > 15) return 0; // MeshCore's credential store is 16 bytes including NUL.
  uint8_t salted[24 + 15], expected[64];
  memcpy(salted, nonce, 24);
  memcpy(salted + 24, credential, len);
#if WEB_SODIUM
  crypto_hash_sha512(expected, salted, 24 + len);
  int match = sodium_memcmp(expected, digest, sizeof(expected)) == 0;
#else
  sha512(salted, 24 + len, expected);
  int match = vn(expected, digest, sizeof(expected)) == 0;
#endif
  wipe(salted, sizeof(salted)); wipe(expected, sizeof(expected));
  return match;
}
#endif
