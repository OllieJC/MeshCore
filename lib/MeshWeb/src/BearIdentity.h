#pragma once
#include <bearssl.h>
#include <memory>

namespace WebTls {
struct Identity {
  br_skey_decoder_context key{};
  std::unique_ptr<br_x509_certificate[]> chain;
  std::unique_ptr<uint8_t[]> der;
  size_t count = 0;
  ~Identity();
  bool parse(const uint8_t* pem, size_t size);
};

bool generate(const br_prng_class** rng, const uint8_t ip[4], uint8_t* pem, size_t capacity);
}
