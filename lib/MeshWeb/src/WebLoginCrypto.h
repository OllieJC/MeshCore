#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

void webWipe(void* memory, size_t size);
int webEqual(const void* a, const void* b, size_t size);
void webSessionMac(uint8_t out[32], const uint8_t key[64], const char* message);
int webBoxPublicKey(uint8_t publicKey[32], const uint8_t secretKey[32]);
int webBoxOpenDigest(uint8_t digest[64], const uint8_t box[80], const uint8_t nonce[24],
                     const uint8_t clientKey[32], const uint8_t secretKey[32]);
int webDigestMatches(const uint8_t digest[64], const uint8_t nonce[24], const char* credential, const uint8_t* imageHash);

#ifdef __cplusplus
}
#endif
