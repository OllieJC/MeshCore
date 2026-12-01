#include <gtest/gtest.h>
#include "../../lib/MeshWeb/src/MeshWeb.h"
#include "../../lib/MeshWeb/src/HttpRequest.h"
#include "../../lib/MeshWeb/src/WebSession.h"
#include <WebLogin.h>
#include <string>

static HttpRequest::Result feed(HttpRequest& req, const std::string& wire) {
  auto result = HttpRequest::Pending;
  for (char c : wire) {
    result = req.feed(c);
    if (result != HttpRequest::Pending) break;
  }
  return result;
}

// Independent HMAC-SHA-512 vector for secret bytes 1..64 and the test password.
static const char cookie[] = "1800000000.1800064800."
  "DD38690339EFB7DF3C4C1F83B63A597849FA8D54A3C33FCD855879877FD60E98";

TEST(WebConsole, DispatchesOnlyAfterTheCompleteJsonBody) {
  HttpRequest req;
  EXPECT_EQ(feed(req, std::string("POST /api HTTP/1.1\r\ncontent-type: application/json\r\n"
                      "Content-Length: 2\r\nCookie: a=1; mesh_session=") + cookie + "\r\n\r\n{"),
            HttpRequest::Pending);
  EXPECT_EQ(req.feed('}'), HttpRequest::Ready);
  EXPECT_STREQ(req.path, "/api");
  EXPECT_STREQ(req.data, "{}");
  EXPECT_STREQ(req.token, cookie);
  req.reset();
  EXPECT_EQ(feed(req, "GET / HTTP/1.1\r\n\r\n"), HttpRequest::Ready);
  EXPECT_STREQ(req.token, "");
  EXPECT_STREQ(req.path, "/");
  EXPECT_FALSE(req.post);
}

TEST(WebConsole, RejectsUnsupportedBodiesAndAmbiguousFraming) {
  for (const char* headers : {"Content-Type: text/plain\r\nContent-Length: 2",
      "Content-Type: application/json\r\nContent-Length: 2\r\nContent-Length: 2",
      "Content-Type: application/json\r\nContent-Length: 2\r\nTransfer-Encoding: chunked",
      "Content-Type: application/json\r\nContent-Length: 641",
      "Content-Type: application/json\r\nContent-Length: -1", "Content-Length: 0"}) {
    HttpRequest req;
    EXPECT_EQ(feed(req, std::string("POST /api HTTP/1.1\r\n") + headers + "\r\n\r\n{}"), HttpRequest::Invalid);
  }
  HttpRequest req;
  EXPECT_EQ(feed(req, "GET / HTTP/1.1\r\nX-Too-Long: "+std::string(650,'x')), HttpRequest::Invalid);
}

TEST(WebConsole, CertificateImportRequiresTlsAndBoundedBinaryFraming) {
  HttpRequest req;
  const std::string headers = "POST /api/tls/certificate HTTP/1.1\r\nContent-Type: application/octet-stream\r\nContent-Length: ";
#if MESH_WEB_TLS
  EXPECT_EQ(feed(req, headers + "8192\r\n\r\n"), HttpRequest::Upload);
  EXPECT_EQ(req.used, 0u);
#else
  EXPECT_EQ(feed(req, headers + "8192\r\n\r\n"), HttpRequest::Invalid);
#endif
  req.reset();
  EXPECT_EQ(feed(req, headers + "8193\r\n\r\n"), HttpRequest::Invalid);
  req.reset();
  EXPECT_EQ(feed(req, headers + "0\r\n\r\n"), HttpRequest::Invalid);
  req.reset();
  EXPECT_EQ(feed(req, headers + "1024\r\nX-Password-Hash: fixture\r\n\r\n"), HttpRequest::Invalid);
#if MESH_WEB_TLS
  req.reset();
  EXPECT_EQ(feed(req, "POST /api/tls/certificate HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}"),
            HttpRequest::Invalid);
#endif
}

TEST(WebConsole, AcceptsOnlyTheWholeNamedCookie) {
  HttpRequest req;
  EXPECT_EQ(feed(req, std::string("GET / HTTP/1.1\r\nCookie: xmesh_session=") + cookie + "; mesh_session=short\r\n\r\n"), HttpRequest::Ready);
  EXPECT_STREQ(req.token, "");
}

TEST(WebConsole, SignInPromptOnlyAdvertisesAnActiveBluetoothPin) {
  for (const uint32_t pin : {0u, 12345u}) {
    WebCredentials credentials{"secret", pin};
    JsonDocument prompt;
    credentials.describeLogin(prompt);
    EXPECT_EQ(prompt.size(), 1u);
    ASSERT_TRUE(prompt["bluetoothPinLogin"].is<bool>());
    EXPECT_EQ(prompt["bluetoothPinLogin"].as<bool>(), pin != 0);
    char formatted[16];
    EXPECT_EQ(credentials.formatPin(formatted), pin != 0);
    if (pin) EXPECT_STREQ(formatted, "012345");
  }
}

static WebCredentials node() {
  return {"secret", 12345, 1800000000, [](uint8_t (&secret)[64]) {
    for (size_t i = 0; i < sizeof(secret); ++i) secret[i] = i + 1;
    return true;
  }};
}

TEST(WebConsole, AcceptsSignedCookieAfterRestartUntilExactAbsoluteExpiry) {
  auto running = node();
  WebSession::Token token;
  ASSERT_TRUE(WebSession::issue(token, running, running.password));
  EXPECT_STREQ(token, cookie);
  auto restarted = node();
  EXPECT_TRUE(WebSession::accepts(token, restarted));
  --restarted.epoch;
  EXPECT_FALSE(WebSession::accepts(token, restarted));
  restarted.epoch += WebSession::lifetime;
  WebSession::Token second;
  ASSERT_TRUE(WebSession::issue(second, restarted, restarted.password));
  EXPECT_TRUE(WebSession::accepts(token, restarted));
  ++restarted.epoch;
  EXPECT_FALSE(WebSession::accepts(token, restarted));
  EXPECT_TRUE(WebSession::accepts(second, restarted));
}

TEST(WebConsole, RejectsEditedTimesSignatureWrongNodeAndUnusableClock) {
  auto credentials = node();
  for (size_t offset : {0, 10, 15, 21, 22, 85}) {
    std::string edited = cookie;
    edited[offset] ^= 1;
    EXPECT_FALSE(WebSession::accepts(edited.c_str(), credentials));
  }
  // Move both timestamps together so the lifetime and current-time checks still pass.
  credentials.epoch += 20;
  auto shifted = std::string("1800000010.1800064810.") + (cookie + 22);
  EXPECT_FALSE(WebSession::accepts(shifted.c_str(), credentials));
  EXPECT_FALSE(WebSession::accepts("0123456789abcdef0123456789abcdef", credentials));
  credentials.readSecret = [](uint8_t (&out)[64]) { memset(out, 1, sizeof(out)); return true; };
  EXPECT_FALSE(WebSession::accepts(cookie, credentials));
  credentials = node();
  WebSession::Token token;
  for (uint32_t invalid : {0u, UINT32_MAX}) {
    credentials.epoch = invalid;
    EXPECT_FALSE(WebSession::issue(token, credentials, credentials.password));
    EXPECT_FALSE(WebSession::accepts(cookie, credentials));
  }
  credentials = node();
  credentials.readSecret = nullptr;
  EXPECT_FALSE(WebSession::issue(token, credentials, credentials.password));
  EXPECT_FALSE(WebSession::accepts(cookie, credentials));
}

TEST(WebConsole, CredentialChangeInvalidatesOnlyItsOwnCookies) {
  auto credentials = node();
  WebSession::Token pin;
  ASSERT_TRUE(WebSession::issue(pin, credentials, "012345"));
  credentials.password = "changed";
  EXPECT_TRUE(WebSession::accepts(pin, credentials));
  EXPECT_FALSE(WebSession::accepts(cookie, credentials));
  credentials.bluetoothPin = 0;
  EXPECT_FALSE(WebSession::accepts(pin, credentials));
}

TEST(WebConsole, LimitsRepeatedFailedLogins) {
  WebLogin login;
  for (int i = 0; i < 5; ++i) login.deny(10);
  EXPECT_TRUE(login.throttled(30009));
  EXPECT_FALSE(login.throttled(30010));
  login.allow();
  EXPECT_FALSE(login.throttled(11));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

TEST(WebConsole, StreamsOnlyTheFirmwareEndpointAfterCompleteHeaders) {
  const std::string checksum(64, 'a');
  const std::string headers = " HTTP/1.1\r\nContent-Type: application/octet-stream\r\n"
      "Content-Length: 1340000\r\nX-Firmware-SHA256: " + checksum + "\r\n";
  HttpRequest req;
  EXPECT_EQ(feed(req, "POST /api/firmware/upload" + headers + "X-Password-Hash: $6$fixture\r\n"), HttpRequest::Pending);
  EXPECT_EQ(feed(req, "\r\n"), HttpRequest::Upload);
  EXPECT_STREQ(req.passwordHash, "$6$fixture");
  EXPECT_EQ(req.length, 1340000u);
  req.reset();
  EXPECT_STREQ(req.passwordHash, "");
  EXPECT_EQ(feed(req, "POST /api/state" + headers + "\r\n"), HttpRequest::Invalid);
  req.reset();
  EXPECT_EQ(feed(req, "POST /api/firmware/upload" + headers + "X-Firmware-SHA256: " + checksum + "\r\n\r\n"), HttpRequest::Invalid);
  req.reset();
  EXPECT_EQ(feed(req, "POST /api/firmware/upload" + headers + "Transfer-Encoding: chunked\r\n\r\n"), HttpRequest::Invalid);
}

TEST(WebConsole, ChecksTargetAndApplicationHeaderAcrossReadBoundaries) {
  FirmwareTargetCheck check;
  const char data[] = "other_target_suffix\0Olimex_repeater";
  for (auto c : data) check.feed(reinterpret_cast<const uint8_t*>(&c), 1, "Olimex_repeater");
  EXPECT_TRUE(check.matched());
  check.reset();
  check.feed(reinterpret_cast<const uint8_t*>(data), sizeof(data), "Olimex");
  EXPECT_FALSE(check.matched());
  uint8_t header[36] = {0xe9};
  EXPECT_FALSE(check.espAppHeader(0, header, sizeof(header)));
  memcpy(header + 32, "\x32\x54\xcd\xab", 4);
  EXPECT_TRUE(check.espAppHeader(0, header, 33));
  EXPECT_TRUE(check.espAppHeader(33, header + 33, 3));
}

TEST(WebConsole, AcceptsBodylessLoginAndBoundsTheCredentialHeader) {
  const std::string path = "POST /api/login HTTP/1.1\r\n";
  HttpRequest req;
  EXPECT_EQ(feed(req, path+"X-Password-Hash: example\r\n\r\n"), HttpRequest::Ready);
  EXPECT_STREQ(req.passwordHash, "example");
  req.reset();
  EXPECT_EQ(feed(req, path+"X-Password-Hash: a\r\nX-Password-Hash: b\r\n\r\n"), HttpRequest::Invalid);
  req.reset();
  EXPECT_EQ(feed(req, path+"X-Password-Hash: "+std::string(107,'x')+"\r\n\r\n"), HttpRequest::Invalid);
}
