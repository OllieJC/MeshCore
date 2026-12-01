#include <helpers/WebConsoleConfig.h>
#if MESH_WEB && MESH_WEB_TLS
#include "WebTls.h"
#include <Utils.h>
#include <bootloader_random.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <nvs.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/oid.h>
#include <mbedtls/pem.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/ssl.h>
#include <mbedtls/sha256.h>
#include <mbedtls/x509_crt.h>
#include <memory>

namespace WebTls {
namespace {
mbedtls_ctr_drbg_context random;
uint8_t bootSeed[48];
bool seeded;
mbedtls_ssl_context ssl;
mbedtls_ssl_config config;
int socketFd;

// Capture hardware entropy before Arduino starts ADC, Wi-Fi or Bluetooth.
// Ethernet alone does not continuously feed the ESP32 hardware RNG.
__attribute__((constructor(101))) void collectBootSeed() {
  bootloader_random_enable();
  esp_fill_random(bootSeed, sizeof(bootSeed));
  bootloader_random_disable();
}

int entropy(void*, uint8_t* out, size_t len) {
  esp_fill_random(out, len);
  return 0;
}

struct Identity {
  mbedtls_x509_crt cert{};
  mbedtls_pk_context key{};
  ~Identity() { mbedtls_x509_crt_free(&cert); mbedtls_pk_free(&key); }

  bool parse(const uint8_t* pem, size_t size) {
    return size && !memchr(pem, 0, size) &&
           !mbedtls_x509_crt_parse(&cert, pem, size + 1) &&
           !mbedtls_pk_parse_key(&key, pem, size + 1, nullptr, 0) &&
           (mbedtls_pk_can_do(&key, MBEDTLS_PK_ECDSA) || mbedtls_pk_can_do(&key, MBEDTLS_PK_RSA)) &&
           !mbedtls_x509_crt_check_key_usage(&cert, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) &&
           !mbedtls_x509_crt_check_extended_key_usage(&cert, MBEDTLS_OID_SERVER_AUTH, MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH)) &&
           !mbedtls_pk_check_pair(&cert.pk, &key);
  }
};
std::unique_ptr<Identity> current, replacement;

struct PemBuffer {
  size_t capacity;
  std::unique_ptr<uint8_t[]> data;
  explicit PemBuffer(size_t size) : capacity(size), data(new (std::nothrow) uint8_t[size]()) {}
  ~PemBuffer() { if (data) mbedtls_platform_zeroize(data.get(), capacity); }
};

bool generate(const uint8_t ip[4], PemBuffer& pem) {
  Identity identity;
  mbedtls_x509write_cert crt;
  mbedtls_x509write_crt_init(&crt);
  mbedtls_x509write_crt_set_md_alg(&crt, MBEDTLS_MD_SHA256);
  mbedtls_x509write_crt_set_subject_key(&crt, &identity.key);
  mbedtls_x509write_crt_set_issuer_key(&crt, &identity.key);
  mbedtls_mpi serial;
  mbedtls_mpi_init(&serial);
  // DER GeneralNames containing one iPAddress (RFC 5280).
  const uint8_t san[] = {0x30, 6, 0x87, 4, ip[0], ip[1], ip[2], ip[3]};
  bool ok = !mbedtls_pk_setup(&identity.key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) &&
    !mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(identity.key), mbedtls_ctr_drbg_random, &random) &&
    !mbedtls_mpi_fill_random(&serial, 16, mbedtls_ctr_drbg_random, &random) &&
    !mbedtls_x509write_crt_set_serial(&crt, &serial) &&
    !mbedtls_x509write_crt_set_subject_name(&crt, "CN=MeshCore") &&
    !mbedtls_x509write_crt_set_issuer_name(&crt, "CN=MeshCore") &&
    !mbedtls_x509write_crt_set_validity(&crt, "20200101000000", "20491231235959") &&
    !mbedtls_x509write_crt_set_extension(&crt, MBEDTLS_OID_SUBJECT_ALT_NAME,
      MBEDTLS_OID_SIZE(MBEDTLS_OID_SUBJECT_ALT_NAME), 0, san, sizeof(san)) &&
    !mbedtls_x509write_crt_pem(&crt, pem.data.get(), pem.capacity, mbedtls_ctr_drbg_random, &random);
  if (ok) {
    size_t offset = strlen((char*)pem.data.get());
    // The SDK's generic PEM key writer reserves 5.6 KiB of stack for RSA.
    // Write our P-256 key into the unused end of the same heap buffer.
    uint8_t* keyPem = pem.data.get() + offset;
    size_t room = pem.capacity - offset, written;
    int der = mbedtls_pk_write_key_der(&identity.key, keyPem, room);
    ok = der > 0 && !mbedtls_pem_write_buffer("-----BEGIN EC PRIVATE KEY-----\n", "-----END EC PRIVATE KEY-----\n",
                                               keyPem + room - der, der, keyPem, room, &written);
  }
  mbedtls_mpi_free(&serial);
  mbedtls_x509write_crt_free(&crt);
  return ok;
}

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
    if (!generate(ip, pem)) return false;
    size = strlen((char*)pem.data.get());
  } else if (nvs_get_blob(store.handle, "identity", pem.data.get(), &size) != ESP_OK) return false;
  if (!identity->parse(pem.data.get(), size) || (first && !store.save(pem.data.get(), size))) return false;
  current = std::move(identity);
  return true;
}

int socketResult(int n, int retry) {
  if (n >= 0) return n;
  return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? retry : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}
int sendBytes(void*, const uint8_t* data, size_t size) {
  return socketResult(::send(socketFd, data, size, MSG_DONTWAIT), MBEDTLS_ERR_SSL_WANT_WRITE);
}
int receiveBytes(void*, uint8_t* data, size_t size) {
  return socketResult(::recv(socketFd, data, size, MSG_DONTWAIT), MBEDTLS_ERR_SSL_WANT_READ);
}
int ioResult(int n) {
  if (n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
  return n > 0 ? n : -1;
}
}

bool open(int fd, const uint8_t ip[4]) {
  if (!seeded) {
    mbedtls_ctr_drbg_init(&random);
    if (mbedtls_ctr_drbg_seed(&random, entropy, nullptr, bootSeed, sizeof(bootSeed))) {
      mbedtls_ctr_drbg_free(&random);
      return false;
    }
    mbedtls_platform_zeroize(bootSeed, sizeof(bootSeed));
    seeded = true;
  }
  if (!current && !load(ip)) return false;
  mbedtls_ssl_init(&ssl);
  mbedtls_ssl_config_init(&config);
  if (mbedtls_ssl_config_defaults(&config, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                  MBEDTLS_SSL_PRESET_DEFAULT)) return false;
  mbedtls_ssl_conf_min_version(&config, MBEDTLS_SSL_MAJOR_VERSION_3, MBEDTLS_SSL_MINOR_VERSION_3);
  static const int suites[] = {MBEDTLS_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
                               MBEDTLS_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256, 0};
  mbedtls_ssl_conf_ciphersuites(&config, suites);
  mbedtls_ssl_conf_rng(&config, mbedtls_ctr_drbg_random, &random);
  if (mbedtls_ssl_conf_own_cert(&config, &current->cert, &current->key) || mbedtls_ssl_setup(&ssl, &config)) return false;
  socketFd = fd;
  mbedtls_ssl_set_bio(&ssl, nullptr, sendBytes, receiveBytes, nullptr);
  return true;
}

int handshake() {
  int n = mbedtls_ssl_handshake_step(&ssl);
  if (n) return ioResult(n);
  return ssl.state == MBEDTLS_SSL_HANDSHAKE_OVER ? 1 : 0;
}

int read(uint8_t* data, size_t size) { return ioResult(mbedtls_ssl_read(&ssl, data, size)); }
int write(const uint8_t* data, size_t size) { return ioResult(mbedtls_ssl_write(&ssl, data, size)); }

void close() {
  if (ssl.state == MBEDTLS_SSL_HANDSHAKE_OVER) mbedtls_ssl_close_notify(&ssl);
  mbedtls_ssl_free(&ssl);
  mbedtls_ssl_config_free(&config);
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
  if (!current || mbedtls_sha256_ret(current->cert.raw.p, current->cert.raw.len, hash, 0)) return false;
  mesh::Utils::toHex(hex, hash, sizeof(hash));
  return true;
}
}
#endif
