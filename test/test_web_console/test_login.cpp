#include <gtest/gtest.h>
#include <WebLogin.h>

namespace {
// Generated with openssl passwd -6 -stdin -salt <salt>.
const char adminHash[] = "$6$mXx/5w.G$BCs81AXbkoIpYnq5VdaFSu2i8sFRP7BvCDN3v52ia26xPUI0hfayvgxufGoA.0bLlIc1xJ5KbIAVlDfW4vmVT0";
const char pinHash[] = "$6$CSgMgK941nNsD8./$M33KDtASkcXECMKgFNje8JPwwKjAUJx./9yim7l4K2xRtHhRlxBefG6Wx5G3ngiYBQJjectjmgJCjKUcNwntp.";
const char maxHash[] = "$6$.$JHVPblk7M5I/kZNnIqH4btAHZZJA7KXoy.KF9pi9pJFOsL04/xdENNZbVYio/fXZzea0SnazG.OdnknDk48bN0";
const char utf8Hash[] = "$6$salt$weSp/r6PYdsbqcnZ3KF64ninjG3BmlE2jt8O1ZVVbbhaOlYpgQnfCoguD3dlzl7RSHEDcLiehK4QGX7dcE5Qc.";
const char otherSalt[] = "$6$randomsalt$X8uOMTz1hciFgphTw2xYeS7o.tHwE2GvrGHY0HxNXNAXAhUG1oD6xFs2S7KXDZ7.aqpt1XspuLmtSdr7MfwJ80";

WebLogin::Result finish(WebLogin& login, const char* hash, const WebCredentials& credentials, char (&matched)[16]) {
  while (login.active()) {
    const auto result = login.step(hash, credentials, matched);
    if (result != WebLogin::Pending) return result;
  }
  return WebLogin::Denied;
}
}

TEST(WebLogin, AcceptsOpenSslHashesWithDifferentClientSalts) {
  WebCredentials creds{"fixture-key", 0};
  WebLogin login;
  char matched[16] = {};
  for (const char* hash : {adminHash, otherSalt, adminHash}) {
    ASSERT_TRUE(login.start(hash, creds));
    EXPECT_EQ(login.step(hash, creds, matched), WebLogin::Pending);
    EXPECT_EQ(finish(login, hash, creds, matched), WebLogin::Accepted);
    EXPECT_STREQ(matched, "fixture-key");
  }
}

TEST(WebLogin, VerifiesMaximumLengthAndUtf8Passwords) {
  WebLogin login;
  char matched[16] = {};
  for (auto fixture : {std::make_pair("1234567890abcde", maxHash), std::make_pair("pound£", utf8Hash)}) {
    WebCredentials creds{fixture.first, 0};
    ASSERT_TRUE(login.start(fixture.second, creds));
    EXPECT_EQ(finish(login, fixture.second, creds, matched), WebLogin::Accepted);
  }
}

TEST(WebLogin, PinWorksOnlyWhileActiveAndPreservesLeadingZeros) {
  WebLogin login;
  char matched[16] = {};
  for (const char* password : {"fixture-key", ""}) {
    WebCredentials creds{password, 12345};
    ASSERT_TRUE(login.start(pinHash, creds));
    EXPECT_EQ(finish(login, pinHash, creds, matched), WebLogin::Accepted);
    EXPECT_STREQ(matched, "012345");
    ASSERT_TRUE(login.start(pinHash, creds));
    creds.bluetoothPin = 0;
    EXPECT_EQ(finish(login, pinHash, creds, matched), WebLogin::Denied);
  }
}

TEST(WebLogin, RejectsWrongOrChangedCredentialsAndCancelsWork) {
  WebLogin login;
  char matched[16] = {};
  WebCredentials creds{"fixture-key", 0};
  ASSERT_TRUE(login.start(adminHash, creds));
  creds.password = "different";
  EXPECT_EQ(finish(login, adminHash, creds, matched), WebLogin::Denied);
  ASSERT_TRUE(login.start(adminHash, creds));
  EXPECT_EQ(finish(login, adminHash, creds, matched), WebLogin::Denied);
  ASSERT_TRUE(login.start(adminHash, creds));
  login.clear();
  EXPECT_FALSE(login.active());
}

TEST(WebLogin, RejectsMalformedHashesBeforeDoingAnyRounds) {
  WebLogin login;
  WebCredentials creds{"fixture-key", 0};
  const std::string tag(86, 'A');
  for (const std::string& hash : std::initializer_list<std::string>{"fixture-key", "$6$x$short",
       "$5$x$"+tag, "$6$$"+tag, "$6$abcdefghijklmnopq$"+tag, "$6$x$"+tag+"A",
       "$6$rounds=99999999$x$"+tag, "$6$x$"+std::string(85, 'A')+"!"}) {
    EXPECT_FALSE(login.start(hash.c_str(), creds));
    EXPECT_FALSE(login.active());
  }
}
