#include <gtest/gtest.h>
#include <WebLogin.h>

namespace {
// Vectors generated with TweetNaCl.js 1.0.3. Deterministic keys are test-only.
const char* clientKey = "47b57d8ec896d23376caaf0450ad25a8ce2900de1a8edc913249498795d44941";
const char* passwordBox =
  "e1ef5463d2cccfba08cdc740143cf3dc1d8ad1fa2d649f4b40cec440bbb07b3af863114a4fcbecca"
  "ed3e56b24e8941a0ce23f7057f97facabd861d95ebcb809080dc6976c43890b4b0fd416bb6e0f6b3";
const char* pinBox =
  "1a4d3b3d0078eb8d926447aafa88efdfcb751796e363d375ae70c7b24a3114ae3ffcde5bc103caa"
  "0584a8c0721b0e6ab0c242e409c248b3279989e932e370542fb466025a95fd795c4bb72f5a54e9d0b";

class LoginProof : public ::testing::Test {
protected:
  static uint8_t counter;
  WebLogin login;
  JsonDocument challenge, request;
  WebCredentials credentials{"fixture-key",12345};
  char matched[16] = {};

  static bool randomBytes(uint8_t* out, size_t size) {
    while (size--) *out++ = ++counter;
    return true;
  }
  void SetUp() override {
    counter = 0;
    ASSERT_TRUE(login.issue(UINT32_MAX-999, randomBytes, challenge));
    ASSERT_STREQ(challenge["serverPublicKey"], "07a37cbc142093c8b755dc1b10e86cb426374ad16aa853ed0bdfc0b2b86d1c7c");
    request["nonce"] = challenge["nonce"];
    request["clientPublicKey"] = clientKey;
    request["proof"] = passwordBox;
  }
  bool verify(uint32_t now = 0) {
    return login.verify(now, request.as<JsonObjectConst>(), credentials, matched);
  }
};
uint8_t LoginProof::counter;

TEST_F(LoginProof, PasswordProofIsSingleUseAcrossTimerWrap) {
  ASSERT_TRUE(verify());
  EXPECT_STREQ(matched,"fixture-key");
  EXPECT_FALSE(verify());
}

TEST_F(LoginProof, OverlappingChallengeDoesNotInvalidateTheFirst) {
  JsonDocument second;
  ASSERT_TRUE(login.issue(0, randomBytes, second));
  EXPECT_STRNE(challenge["nonce"].as<const char*>(), second["nonce"].as<const char*>());
  EXPECT_TRUE(verify());
}

TEST_F(LoginProof, PinProofPreservesLeadingZeroes) {
  request["proof"] = pinBox;
  ASSERT_TRUE(verify());
  EXPECT_STREQ(matched,"012345");
}

TEST_F(LoginProof, DisabledPinCannotSignIn) {
  credentials.bluetoothPin = 0;
  request["proof"] = pinBox;
  EXPECT_FALSE(verify());
}

TEST_F(LoginProof, RejectsExpiredChallenge) {
  EXPECT_FALSE(verify(29000));
}

TEST_F(LoginProof, BadProofConsumesChallenge) {
  request["proof"] = std::string(160,'0');
  EXPECT_FALSE(verify());
  request["proof"] = passwordBox;
  EXPECT_FALSE(verify());
}

TEST_F(LoginProof, RejectsMalformedKeyAndPlaintextLogin) {
  JsonDocument old;
  old["credential"] = "fixture-key";
  EXPECT_FALSE(login.verify(0,old.as<JsonObjectConst>(),credentials,matched));
  request["clientPublicKey"] = std::string(64,'z');
  EXPECT_FALSE(verify());
}

TEST_F(LoginProof, RejectsLowOrderPublicKey) {
  request["clientPublicKey"] = std::string(64,'0');
  EXPECT_FALSE(verify());
}

TEST_F(LoginProof, CannotIssueWithFailedEntropy) {
  WebLogin fresh;
  JsonDocument empty;
  EXPECT_FALSE(fresh.issue(0, [](uint8_t*,size_t) { return false; }, empty));
  EXPECT_TRUE(empty.isNull());
}
}
