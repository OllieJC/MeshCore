#include <helpers/WebConsoleConfig.h>
#if MESH_WEB && MESH_WEB_TLS
#include "BearIdentity.h"
#include "BearCertificateTemplate.h"
#include "WebLoginCrypto.h"

namespace WebTls {
bool generate(const br_prng_class** rng, const uint8_t ip[4], uint8_t* pem, size_t capacity) {
  using namespace CertTemplate;
  // Leave four bytes in front for the outer SEQUENCE, and room after for the signature.
  uint8_t cert[4 + sizeof(tbs) + algorithmSize + 3 + 72];
  uint8_t* body = cert + 4;
  memcpy(body, tbs, sizeof(tbs));
  (*rng)->generate(rng, body + serialOffset, 16);
  body[serialOffset] = (body[serialOffset] & 0x3f) | 0x40; // Positive, full-length DER INTEGER.
  memcpy(body + ipOffset, ip, 4);

  uint8_t scalar[32], keyDer[128];
  br_ec_private_key sk;
  br_ec_public_key pk;
  bool ok = br_ec_keygen(rng, &br_ec_all_m15, &sk, scalar, BR_EC_secp256r1) == sizeof(scalar) &&
            br_ec_compute_pub(&br_ec_all_m15, &pk, body + publicKeyOffset, &sk) == 65;
  if (ok) {
    uint8_t hash[32];
    br_sha256_context sha;
    br_sha256_init(&sha);
    br_sha256_update(&sha, body, sizeof(tbs));
    br_sha256_out(&sha, hash);
    uint8_t* bits = body + sizeof(tbs) + algorithmSize;
    memcpy(body + sizeof(tbs), body + algorithmOffset, algorithmSize);
    const size_t sig = br_ecdsa_i31_sign_asn1(&br_ec_all_m15, &br_sha256_vtable, hash, &sk, bits + 3);
    bits[0] = 3; // BIT STRING, zero unused bits.
    bits[1] = sig + 1;
    bits[2] = 0;
    size_t size = sizeof(tbs) + algorithmSize + 3 + sig;
    // Use the shortest definite length even for a signature with leading zeros.
    uint8_t* start = size > 255 ? cert : cert + 1;
    start[0] = 0x30;
    start[1] = size > 255 ? 0x82 : 0x81;
    if (size > 255) cert[2] = size >> 8;
    cert[3] = size & 255;
    size += body - start;
    const size_t keySize = br_encode_ec_raw_der(nullptr, &sk, &pk);
    const size_t certChars = br_pem_encode(nullptr, start, size, "CERTIFICATE", 0);
    ok = sig && keySize <= sizeof(keyDer) &&
         certChars + br_pem_encode(nullptr, keyDer, keySize, "EC PRIVATE KEY", 0) < capacity;
    if (ok) {
      br_pem_encode(pem, start, size, "CERTIFICATE", 0);
      br_encode_ec_raw_der(keyDer, &sk, &pk);
      br_pem_encode(pem + certChars, keyDer, keySize, "EC PRIVATE KEY", 0);
    }
  }
  webWipe(scalar, sizeof(scalar));
  webWipe(keyDer, sizeof(keyDer));
  return ok;
}
}
#endif
