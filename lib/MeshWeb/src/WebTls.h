#pragma once

#include <stddef.h>
#include <stdint.h>

namespace WebTls {
constexpr size_t maxPem = 8192;
constexpr char endpoint[] = "/api/tls/certificate";

bool open(int fd, const uint8_t ip[4]);
int handshake(); // 1 when complete, 0 to retry, negative on failure.
int read(uint8_t* data, size_t size);
int write(const uint8_t* data, size_t size);
void close();
const char* install(const uint8_t* pem, size_t size);
bool fingerprint(char* hex); // 65 bytes for the SHA-256 fingerprint in hex.
}
