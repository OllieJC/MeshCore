#include <helpers/WebConsoleConfig.h>
#if MESH_WEB && MESH_WEB_TLS
#include "WebTls.h"
#include <Utils.h>
#include <bootloader_random.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <nvs.h>
#include "BearIdentity.h"
#include "WebLoginCrypto.h"
#include <memory>

namespace WebTls {
namespace {
br_hmac_drbg_context random;
uint8_t bootSeed[48];
bool seeded;
struct Session {
  br_ssl_server_context server;
  uint8_t input[BR_SSL_BUFSIZE_INPUT], output[2048];
  size_t queued = 0;
};
std::unique_ptr<Session> session;
int socketFd;

// Capture hardware entropy before Arduino starts ADC, Wi-Fi or Bluetooth.
// Ethernet alone does not continuously feed the ESP32 hardware RNG.
__attribute__((constructor(101))) void collectBootSeed() {
  bootloader_random_enable();
  esp_fill_random(bootSeed, sizeof(bootSeed));
  bootloader_random_disable();
}

std::unique_ptr<Identity> current, replacement;

struct PemBuffer {
  size_t capacity;
  std::unique_ptr<uint8_t[]> data;
  explicit PemBuffer(size_t size) : capacity(size), data(new (std::nothrow) uint8_t[size]()) {}
  ~PemBuffer() { if (data) webWipe(data.get(), capacity); }
};

struct Store {
  nvs_handle_t handle{};
  ~Store() { if (handle) nvs_close(handle); }
  bool open() { return nvs_open("mesh-web-tls", NVS_READWRITE, &handle) == ESP_OK; }
  bool save(const uint8_t* pem, size_t size) {
    return nvs_set_blob(handle, "identity", pem, size) == ESP_OK && nvs_commit(handle) == ESP_OK;
  }
};

bool load(const uint8_t ip[4]) {
  Store store;
  if (!store.open()) return false;
  size_t size = 0;
  auto status = nvs_get_blob(store.handle, "identity", nullptr, &size);
  bool first = status == ESP_ERR_NVS_NOT_FOUND;
  if (!first && (status != ESP_OK || !size || size > maxPem)) return false;
  PemBuffer pem(first ? 1200 : size + 1);
  std::unique_ptr<Identity> identity(new (std::nothrow) Identity);
  if (!identity || !pem.data) return false;
  if (first) {
    if (!generate(&random.vtable, ip, pem.data.get(), pem.capacity)) return false;
    size = strlen((char*)pem.data.get());
  } else if (nvs_get_blob(store.handle, "identity", pem.data.get(), &size) != ESP_OK) return false;
  if (!identity->parse(pem.data.get(), size) || (first && !store.save(pem.data.get(), size))) return false;
  current = std::move(identity);
  return true;
}

// Advance at most one socket write and one read per radio-loop iteration.
bool pump() {
  auto& eng = session->server.eng;
  size_t n;
  if (auto p = br_ssl_engine_sendrec_buf(&eng, &n)) {
    int sent = ::send(socketFd, p, n, MSG_DONTWAIT);
    if (sent > 0) br_ssl_engine_sendrec_ack(&eng, sent);
    else if (!sent || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) return false;
  }
  if (auto p = br_ssl_engine_recvrec_buf(&eng, &n)) {
    int received = ::recv(socketFd, p, n, MSG_DONTWAIT);
    if (received > 0) br_ssl_engine_recvrec_ack(&eng, received);
    else if (!received || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) return false;
  }
  return !(br_ssl_engine_current_state(&eng) & BR_SSL_CLOSED);
}
}

bool open(int fd, const uint8_t ip[4]) {
  if (!seeded) {
    br_hmac_drbg_init(&random, &br_sha256_vtable, bootSeed, sizeof(bootSeed));
    webWipe(bootSeed, sizeof(bootSeed));
    seeded = true;
  }
  if (!current && !load(ip)) return false;
  session.reset(new (std::nothrow) Session);
  if (!session) return false;
  auto& server = session->server;
  if (auto ec = br_skey_decoder_get_ec(&current->key)) {
    br_ssl_server_init_minf2g(&server, current->chain.get(), current->count, ec);
  } else {
    br_ssl_server_init_mine2g(&server, current->chain.get(), current->count, br_skey_decoder_get_rsa(&current->key));
  }
  uint8_t seed[32];
  br_hmac_drbg_generate(&random, seed, sizeof(seed));
  br_ssl_engine_inject_entropy(&server.eng, seed, sizeof(seed));
  webWipe(seed, sizeof(seed));
  br_ssl_engine_set_buffers_bidi(&server.eng, session->input, sizeof(session->input), session->output, sizeof(session->output));
  socketFd = fd;
  return br_ssl_server_reset(&server);
}

int handshake() {
  if (!pump()) return -1;
  return (br_ssl_engine_current_state(&session->server.eng) & BR_SSL_SENDAPP) ? 1 : 0;
}

int read(uint8_t* data, size_t size) {
  if (!pump()) return -1;
  auto& eng = session->server.eng;
  size_t n;
  auto p = br_ssl_engine_recvapp_buf(&eng, &n);
  if (!p) return 0;
  if (n > size) n = size;
  memcpy(data, p, n);
  br_ssl_engine_recvapp_ack(&eng, n);
  return n;
}

int write(const uint8_t* data, size_t size) {
  if (!pump()) return -1;
  auto& eng = session->server.eng;
  if (!session->queued) {
    size_t n;
    auto p = br_ssl_engine_sendapp_buf(&eng, &n);
    if (!p) return 0;
    if (n > size) n = size;
    memcpy(p, data, n);
    br_ssl_engine_sendapp_ack(&eng, n);
    br_ssl_engine_flush(&eng, 0);
    session->queued = n;
  }
  // MeshWeb closes immediately after its last acknowledged byte. Drain the
  // encrypted record to TCP before reporting this plaintext chunk written.
  if (br_ssl_engine_current_state(&eng) & BR_SSL_SENDREC) return 0;
  size_t sent = session->queued;
  session->queued = 0;
  return sent;
}

void close() {
  if (session) {
    br_ssl_engine_close(&session->server.eng);
    pump();
    webWipe(session.get(), sizeof(Session));
    session.reset();
  }
  if (replacement) current = std::move(replacement);
}

const char* install(const uint8_t* pem, size_t size) {
  std::unique_ptr<Identity> identity(new (std::nothrow) Identity);
  if (!identity) return "Insufficient memory";
  if (!identity->parse(pem, size)) return "Expected a TLS server certificate and matching unencrypted EC or RSA key in PEM format";
  Store store;
  if (!store.open() || !store.save(pem, size)) return "Could not save certificate";
  replacement = std::move(identity); // The current TLS connection still references the old pair.
  return nullptr;
}

bool fingerprint(char* hex) {
  uint8_t hash[32];
  if (!current) return false;
  br_sha256_context sha;
  br_sha256_init(&sha);
  br_sha256_update(&sha, current->chain[0].data, current->chain[0].data_len);
  br_sha256_out(&sha, hash);
  mesh::Utils::toHex(hex, hash, sizeof(hash));
  return true;
}
}
#endif
