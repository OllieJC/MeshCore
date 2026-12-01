#include <helpers/WebConsoleConfig.h>
#if MESH_WEB && MESH_WEB_TLS
#include "BearIdentity.h"
#include "WebLoginCrypto.h"
#include <algorithm>
#include <mbedtls/asn1.h>
#include <mbedtls/oid.h>

namespace WebTls {
namespace {
// The BearSSL certificate decoder extracts the public key. Check the leaf's
// TLS server usages as well, using the SDK's bounds-checked DER reader.
struct Der {
  uint8_t* pos;
  uint8_t* end;
  bool take(int tag, Der& field) {
    size_t len;
    if (mbedtls_asn1_get_tag(&pos, end, &len, tag)) return false;
    field.pos = pos;
    pos += len;
    field.end = pos;
    return true;
  }
  bool oid(const char* bytes, size_t size) const {
    return size_t(end - pos) == size && !memcmp(pos, bytes, size);
  }
};

bool serverUsages(br_x509_certificate leaf) {
  constexpr int sequence = MBEDTLS_ASN1_CONSTRUCTED | MBEDTLS_ASN1_SEQUENCE;
  Der cert, tbs, field, extensions;
  Der wire{leaf.data, leaf.data + leaf.data_len};
  if (!wire.take(sequence, cert) || wire.pos != wire.end || !cert.take(sequence, tbs)) return false;
  while (tbs.pos < tbs.end) {
    int tag = *tbs.pos;
    if (!tbs.take(tag, field)) return false;
    if (tag != 0xa3) continue;
    if (tbs.pos != tbs.end || !field.take(sequence, extensions) || field.pos != field.end) return false;
    while (extensions.pos < extensions.end) {
      Der extension, oid, value;
      if (!extensions.take(sequence, extension) || !extension.take(MBEDTLS_ASN1_OID, oid)) return false;
      if (extension.pos < extension.end && *extension.pos == MBEDTLS_ASN1_BOOLEAN &&
          !extension.take(MBEDTLS_ASN1_BOOLEAN, value)) return false;
      if (!extension.take(MBEDTLS_ASN1_OCTET_STRING, value) || extension.pos != extension.end) return false;
      if (oid.oid(MBEDTLS_OID_KEY_USAGE, MBEDTLS_OID_SIZE(MBEDTLS_OID_KEY_USAGE))) {
        mbedtls_asn1_bitstring bits;
        if (mbedtls_asn1_get_bitstring(&value.pos, value.end, &bits) || !bits.len || !(bits.p[0] & 0x80)) return false;
      } else if (oid.oid(MBEDTLS_OID_EXTENDED_KEY_USAGE, MBEDTLS_OID_SIZE(MBEDTLS_OID_EXTENDED_KEY_USAGE))) {
        Der usages, usage;
        if (!value.take(sequence, usages) || value.pos != value.end) return false;
        bool server = false;
        while (usages.pos < usages.end) {
          if (!usages.take(MBEDTLS_ASN1_OID, usage)) return false;
          server |= usage.oid(MBEDTLS_OID_SERVER_AUTH, MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH)) ||
                    usage.oid(MBEDTLS_OID_ANY_EXTENDED_KEY_USAGE, MBEDTLS_OID_SIZE(MBEDTLS_OID_ANY_EXTENDED_KEY_USAGE));
        }
        if (!server) return false;
      }
    }
  }
  return true;
}

bool matches(const br_skey_decoder_context& key, const br_x509_pkey& pub) {
  if (pub.key_type != br_skey_decoder_key_type(&key)) return false;
  if (pub.key_type == BR_KEYTYPE_EC) {
    auto sk = br_skey_decoder_get_ec(&key);
    uint8_t point[BR_EC_KBUF_PUB_MAX_SIZE];
    br_ec_public_key pk;
    if (sk->curve != pub.key.ec.curve) return false;
    size_t n = br_ec_compute_pub(&br_ec_all_m15, &pk, point, sk);
    return n && n == pub.key.ec.qlen && !memcmp(point, pub.key.ec.q, n);
  }
  // Prove the CRT private components can sign for this leaf before saving it.
  auto sk = br_skey_decoder_get_rsa(&key);
  uint8_t signature[512], hash[32] = {}, checked[32];
  size_t size = (sk->n_bitlen + 7) / 8;
  return size && size <= sizeof(signature) && size == pub.key.rsa.nlen &&
         br_rsa_i31_pkcs1_sign(BR_HASH_OID_SHA256, hash, sizeof(hash), sk, signature) &&
         br_rsa_i31_pkcs1_vrfy(signature, size, BR_HASH_OID_SHA256, sizeof(hash), &pub.key.rsa, checked) &&
         !memcmp(hash, checked, sizeof(hash));
}

struct Decode {
  br_pem_decoder_context pem;
  br_x509_decoder_context cert;
  uint8_t* next;
  uint8_t* limit;
  bool overflow = false;
  static void append(void* ctx, const void* data, size_t n) {
    auto& d = *static_cast<Decode*>(ctx);
    if (n > size_t(d.limit - d.next)) { d.overflow = true; return; }
    memcpy(d.next, data, n);
    d.next += n;
  }
  static void privateBytes(void* key, const void* data, size_t n) {
    br_skey_decoder_push(static_cast<br_skey_decoder_context*>(key), data, n);
  }
};
}

Identity::~Identity() { webWipe(&key, sizeof(key)); }

bool Identity::parse(const uint8_t* pem, size_t size) {
  if (!size || memchr(pem, 0, size)) return false;
  constexpr char marker[] = "-----BEGIN CERTIFICATE-----";
  size_t slots = 0;
  const uint8_t* end = pem + size;
  for (auto at = pem; at < end;) {
    at = std::search(at, end, marker, marker + sizeof(marker) - 1);
    if (at == end) break;
    ++slots;
    at += sizeof(marker) - 1;
  }
  if (!slots) return false;
  chain.reset(new (std::nothrow) br_x509_certificate[slots]);
  der.reset(new (std::nothrow) uint8_t[size]);
  std::unique_ptr<Decode> d(new (std::nothrow) Decode);
  if (!chain || !der || !d) return false;
  d->next = der.get();
  d->limit = der.get() + size;
  br_pem_decoder_init(&d->pem);
  bool inObject = false, gotKey = false;
  uint8_t* certStart = nullptr;
  const uint8_t lf = '\n';
  // BearSSL treats CR at the end of a BEGIN line as part of the PEM label.
  const uint8_t* at = pem;
  const uint8_t* cr = std::find(at, end, '\r');
  bool finished = false;
  while (!finished) {
    if (at == cr && at != end) {
      if (++at == end || *at != '\n') return false;
      cr = std::find(at, end, '\r');
    }
    if (at == end) finished = br_pem_decoder_push(&d->pem, &lf, 1) != 0;
    else at += br_pem_decoder_push(&d->pem, at, cr - at);
    int event = br_pem_decoder_event(&d->pem);
    if (d->overflow || event == BR_PEM_ERROR) return false;
    if (event == BR_PEM_BEGIN_OBJ) {
      if (inObject) return false;
      inObject = true;
      const char* name = br_pem_decoder_name(&d->pem);
      if (!strcmp(name, "CERTIFICATE")) {
        if (count == slots) return false;
        certStart = d->next;
        br_pem_decoder_setdest(&d->pem, Decode::append, d.get());
      } else {
        if (gotKey || (strcmp(name, "PRIVATE KEY") && strcmp(name, "RSA PRIVATE KEY") && strcmp(name, "EC PRIVATE KEY"))) return false;
        gotKey = true;
        br_skey_decoder_init(&key);
        br_pem_decoder_setdest(&d->pem, Decode::privateBytes, &key);
      }
    } else if (event == BR_PEM_END_OBJ) {
      if (certStart) {
        auto& c = chain[count++];
        c = {certStart, size_t(d->next - certStart)};
        br_x509_decoder_init(&d->cert, nullptr, nullptr);
        br_x509_decoder_push(&d->cert, c.data, c.data_len);
        if (!br_x509_decoder_get_pkey(&d->cert)) return false;
        certStart = nullptr;
      }
      inObject = false;
    }
  }
  if (inObject || !count || !gotKey || br_skey_decoder_last_error(&key) || !serverUsages(chain[0])) return false;
  br_x509_decoder_init(&d->cert, nullptr, nullptr);
  br_x509_decoder_push(&d->cert, chain[0].data, chain[0].data_len);
  auto pub = br_x509_decoder_get_pkey(&d->cert);
  return pub && matches(key, *pub);
}
}
#endif
