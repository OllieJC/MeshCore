#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

int webBoxPublicKey(uint8_t publicKey[32], const uint8_t secretKey[32]);
int webBoxOpenDigest(uint8_t digest[64], const uint8_t box[80], const uint8_t nonce[24],
                     const uint8_t clientKey[32], const uint8_t secretKey[32]);
int webDigestMatches(const uint8_t digest[64], const uint8_t nonce[24], const char* credential);

#ifdef __cplusplus
}
#endif
