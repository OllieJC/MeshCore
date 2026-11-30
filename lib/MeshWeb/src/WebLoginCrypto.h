#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

void webWipe(void* memory, size_t size);
int webEqual(const void* a, const void* b, size_t size);
void webSessionMac(uint8_t out[32], const uint8_t key[64], const char* message);

// SHA-512-crypt with the OpenSSL default of 5000 rounds. MeshCore credentials
// fit in 15 bytes; crypt salts fit in 16. No SHA context is held across loops.
typedef struct {
  uint8_t digest[64], passwordBytes[15], saltBytes[16];
  uint8_t passwordLen, saltLen;
  uint16_t round;
} WebCrypt;
void webCryptStart(WebCrypt* work, const char* password, const char* salt, size_t saltLen);
int webCryptStep(WebCrypt* work);
int webCryptMatches(const WebCrypt* work, const char* encoded);

#ifdef __cplusplus
}
#endif
