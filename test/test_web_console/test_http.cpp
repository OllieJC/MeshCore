#include <gtest/gtest.h>
#include "../../lib/MeshWeb/src/MeshWeb.h"
#include "../../lib/MeshWeb/src/HttpRequest.h"
#include "../../lib/MeshWeb/src/WebSession.h"
#include <string>

static HttpRequest::Result feed(HttpRequest& req, const std::string& wire) {
  auto result = HttpRequest::Pending;
  for (char c : wire) {
    result = req.feed(c);
    if (result != HttpRequest::Pending) break;
  }
  return result;
}

TEST(WebConsole, DispatchesOnlyAfterTheCompleteJsonBody) {
  HttpRequest req;
  EXPECT_EQ(feed(req, "POST /api HTTP/1.1\r\ncontent-type: application/json\r\n"
                      "Content-Length: 2\r\nCookie: a=1; mesh_session=0123456789abcdef0123456789abcdef\r\n\r\n{"),
            HttpRequest::Pending);
  EXPECT_EQ(req.feed('}'), HttpRequest::Ready);
  EXPECT_STREQ(req.path, "/api");
  EXPECT_STREQ(req.data, "{}");
  EXPECT_STREQ(req.token, "0123456789abcdef0123456789abcdef");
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

TEST(WebConsole, AcceptsOnlyTheWholeNamedCookie) {
  HttpRequest req;
  EXPECT_EQ(feed(req, "GET / HTTP/1.1\r\nCookie: xmesh_session=0123456789abcdef0123456789abcdef; mesh_session=short\r\n\r\n"), HttpRequest::Ready);
  EXPECT_STREQ(req.token, "");
}

TEST(WebConsole, AcceptsEitherExistingCredentialIndependently) {
  const WebCredentials both{"passphrase", 12345};
  const WebCredentials passwordOnly{"passphrase", 0};
  const WebCredentials unconfigured{"", 0};
  EXPECT_TRUE(both.matches("passphrase"));
  EXPECT_TRUE(both.matches("012345"));
  EXPECT_FALSE(both.matches("12345"));
  EXPECT_FALSE(unconfigured.matches("000000"));
  EXPECT_FALSE(unconfigured.matches(""));
  EXPECT_FALSE(passwordOnly.matches("123456"));
}

TEST(WebConsole, SignInPromptOnlyAdvertisesAnActiveBluetoothPin) {
  for (const uint32_t pin : {0u, 12345u}) {
    WebCredentials credentials{"secret", pin};
    JsonDocument prompt;
    credentials.describeLogin(prompt);
    EXPECT_EQ(prompt.size(), 1u);
    ASSERT_TRUE(prompt["bluetoothPinLogin"].is<bool>());
    EXPECT_EQ(prompt["bluetoothPinLogin"].as<bool>(), pin != 0);
    EXPECT_EQ(prompt["bluetoothPinLogin"].as<bool>(), credentials.matches("012345"));
  }
}

TEST(WebConsole, RotatesExpiresAndRevokesTheSessionAcrossMillisRollover) {
  WebSession session;
  uint8_t bytes[16] = {};
  uint32_t now = UINT32_MAX - 3000;
  EXPECT_FALSE(session.accepts(""));
  std::string first = session.create(bytes, now, "secret");
  EXPECT_TRUE(session.accepts(first.c_str()));
  ++bytes[1];
  std::string second = session.create(bytes, now, "secret");
  EXPECT_FALSE(session.accepts(first.c_str()));
  session.expire(now + 3599999);
  EXPECT_TRUE(session.accepts(second.c_str()));
  session.expire(now + 3600000);
  EXPECT_FALSE(session.accepts(second.c_str()));
  session.create(bytes, now, "secret");
  EXPECT_STREQ(session.loginKey(), "secret");
  session.clear();
  EXPECT_STREQ(session.loginKey(), "");
  EXPECT_FALSE(session.accepts(second.c_str()));
}

TEST(WebConsole, LimitsRepeatedFailedLogins) {
  WebSession session;
  for (int i = 0; i < 5; ++i) session.deny(10);
  EXPECT_TRUE(session.throttled(30009));
  EXPECT_FALSE(session.throttled(30010));
  uint8_t bytes[16] = {};
  session.create(bytes, 30010, "secret");
  EXPECT_FALSE(session.throttled(30011));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
