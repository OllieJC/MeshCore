#include <gtest/gtest.h>
#include <map>
#include <string>
#include <vector>
#include <helpers/ChannelDetails.h>
#include <helpers/DynamicConfigSerializer.h>
#include <helpers/KeyedChannel.h>
#include <helpers/sensors/SensorWatch.h>

namespace {
constexpr char m7ojc_rule[] = "#m7ojc wx,sensor,sensors";

class Settings : public KeyValueStore {
public:
  std::map<std::string, std::string> values;
  bool writable = true;
  bool getByKey(const char* key, char* value, size_t max_len) override {
    auto entry = values.find(key);
    return entry != values.end() && cliCopyCommand(value, max_len + 1, entry->second.c_str());
  }
  bool setByKey(const char* key, const char* value) override {
    if (writable) values[key] = value;
    return writable;
  }
};

mesh::GroupChannel channel(const char* name) {
  mesh::GroupChannel ch{};
  deriveChannelKey(name, ch.secret, ch.hash);
  return ch;
}

struct TestNode {
  struct Clock {
    uint32_t getCurrentTimeUnique() { return ++now; }
    uint32_t now = 1000;
  } clock;
  const char* name = "Station";
  mesh::GroupChannel destination{};
  mesh::Packet response;
  bool pool_full = false;
  int sends = 0;
  uint8_t hash_size = 0;

  const char* getNodeName() const { return name; }
  Clock* getRTCClock() { return &clock; }
  mesh::Packet* createGroupDatagram(uint8_t type, const mesh::GroupChannel& ch,
                                    const uint8_t* data, size_t len) {
    EXPECT_EQ(type, PAYLOAD_TYPE_GRP_TXT);
    if (pool_full || len > sizeof(response.payload)) return nullptr;
    destination = ch;
    memcpy(response.payload, data, len);
    response.payload_len = len;
    return &response;
  }
  void sendFloodReply(mesh::Packet* packet, unsigned long delay_ms, uint8_t path_hash_size) {
    EXPECT_EQ(packet, &response);
    EXPECT_EQ(delay_ms, 300U);
    hash_size = path_hash_size;
    ++sends;
  }
};

class WatchTest : public ::testing::Test {
protected:
  Settings store;
  SensorWatch watch;
  TestNode node;
  void SetUp() override { watch.begin(store, m7ojc_rule); }

  std::string cli(const std::string& command) {
    char buffer[CLI_REPLY_BUFFER_MAX + 1] = "ab|";
    buffer[CLI_REPLY_BUFFER_MAX] = '!';
    char* reply = buffer + CLI_REPLY_PREFIX_LEN;
    EXPECT_TRUE(watch.handleCommand(command.c_str(), reply));
    EXPECT_EQ(std::string(buffer, CLI_REPLY_PREFIX_LEN), "ab|");
    EXPECT_EQ(buffer[CLI_REPLY_BUFFER_MAX], '!');
    return reply;
  }

  template<class Formatter>
  bool deliver(const char* name, const std::string& body, Formatter formatter,
               uint8_t type = PAYLOAD_TYPE_GRP_TXT, uint8_t flags = TXT_TYPE_PLAIN) {
    mesh::Packet packet;
    packet.setPathHashSizeAndCount(3, 0);
    std::vector<uint8_t> data(5);
    data[4] = flags << 2;
    data.insert(data.end(), body.begin(), body.end());
    return watch.onGroupData(node, packet, type, channel(name), data.data(), data.size(), formatter);
  }

  bool receive(const char* name, const std::string& body,
               uint8_t type = PAYLOAD_TYPE_GRP_TXT, uint8_t flags = TXT_TYPE_PLAIN) {
    return deliver(name, body, [](const char*, char* dest, size_t size) {
      return snprintf(dest, size, "ok");
    }, type, flags);
  }
};

TEST_F(WatchTest, UpgradeKeepsTheThreeOriginalRequests) {
  EXPECT_EQ(cli("sEnSoR.WaTcH"), "sensor.watch on, 1 rule");
  EXPECT_EQ(cli("SENSOR.WATCH LiSt"), "1 #m7ojc wx,sensor,sensors");
  for (auto word : {"Wx", "sEnSoR", "SENSORS"})
    EXPECT_TRUE(receive("#m7ojc", std::string("Alice: ") + word));
  EXPECT_FALSE(receive("#m7ojc", "wx: hello"));
  EXPECT_FALSE(receive("#weather", "Alice: WX"));
  EXPECT_FALSE(receive("#m7ojc", "Alice: sensors please"));
  char reply[CLI_REPLY_MAX];
  EXPECT_FALSE(watch.handleCommand("sensor.watcher on", reply));
  EXPECT_FALSE(watch.handleCommand("pm", reply));
}

TEST_F(WatchTest, ExamplesAreWholeMessageCaseInsensitiveAlternativesOnTheirOwnChannels) {
  EXPECT_EQ(cli("SENSOR.WATCH ADD #M7OJC WX,SENSOR"), "OK - added rule 2");
  EXPECT_EQ(cli("Sensor.Watch Add #Weather WX da7*, wx Bexley* ,Wx M7OJC"), "OK - added rule 3");
  EXPECT_EQ(cli("sensor.watch add #WEATHER wx da7*,wx bexley*,wx m7ojc"), "OK - rule 3 already exists");
  EXPECT_EQ(cli("SENSOR.watch"), "sensor.watch on, 3 rules");
  EXPECT_EQ(cli("Sensor.WaTch LIST 3"), "3 #weather wx da7*,wx bexley*,wx m7ojc");
  for (auto body : {"WX DA7", "Wx dA7 6AB", " wx BeXlEyHeAtH  ", "wX M7oJc"})
    EXPECT_TRUE(receive("#weather", std::string("Alice: ") + body)) << body;
  for (auto body : {"wx", "please wx da7", "wx m7ojc extra", "sensors"})
    EXPECT_FALSE(receive("#weather", std::string("Alice: ") + body)) << body;
  EXPECT_FALSE(receive("#m7ojc", "Alice: wx da7"));
  EXPECT_FALSE(receive("#unknown", "Alice: wx da7"));
}

TEST_F(WatchTest, WildcardsAreBoundedToPlainSingleLineRequests) {
  EXPECT_EQ(cli("sensor.watch add #weather *DA*7,w*x?"), "OK - added rule 2");
  EXPECT_TRUE(receive("#weather", "Alice: A dA Da 7"));
  EXPECT_TRUE(receive("#weather", "Alice: wx?"));
  EXPECT_FALSE(receive("#weather", "Alice: wx!"));
  EXPECT_EQ(cli("sensor.watch add #weather *"), "OK - added rule 3");
  EXPECT_TRUE(receive("#weather", "Alice: anything"));
  EXPECT_FALSE(receive("#weather", "Alice: "));
  EXPECT_FALSE(receive("#weather", "missing sender"));
  EXPECT_FALSE(receive("#weather", "Node: 20 °C\nCO2 500 ppm"));
  EXPECT_FALSE(receive("#weather", "Alice: \r\nWX"));
  EXPECT_FALSE(receive("#weather", "Alice: wx", PAYLOAD_TYPE_GRP_DATA));
  EXPECT_FALSE(receive("#weather", "Alice: wx", PAYLOAD_TYPE_GRP_TXT, TXT_TYPE_CLI_COMMAND));
  const char padded[] = "Alice: Wx\0ignored bytes after padding";
  EXPECT_TRUE(receive("#m7ojc", std::string(padded, sizeof(padded))));
}

TEST_F(WatchTest, HashtagNamesUseTheCompanionChannelByteLimit) {
  std::string name = "#é";
  name.resize(sizeof(ChannelDetails::name) - 1, 'a');
  ASSERT_EQ(cli("sensor.watch add " + name + " wx"), "OK - added rule 2");
  EXPECT_TRUE(receive(name.c_str(), "Alice: WX"));
  EXPECT_EQ(cli("sensor.watch add " + name + "x wx"), "Err - expected #channel (2 to 31 bytes)");
}

TEST_F(WatchTest, OffAndDeletionSurviveReloadAndDoNotRenumberOtherRules) {
  EXPECT_EQ(cli("sENSOR.WATCH aDd #weather wx"), "OK - added rule 2");
  EXPECT_EQ(cli("sENSOR.WATCH oFf"), "OK - sensor.watch off");
  watch.begin(store, m7ojc_rule);
  EXPECT_EQ(cli("sensor.watch"), "sensor.watch off, 2 rules");
  const auto weather = channel("#weather");
  mesh::GroupChannel out[4];
  EXPECT_EQ(watch.searchChannels(weather.hash, out, 4), 0);
  EXPECT_FALSE(receive("#weather", "Alice: wx"));
  EXPECT_EQ(cli("sensor.watch dEl 1"), "OK - deleted rule 1");
  EXPECT_EQ(cli("sensor.watch On"), "OK - sensor.watch on");
  watch.begin(store, m7ojc_rule);
  EXPECT_EQ(cli("sensor.watch LIST"), "2 #weather wx");
  EXPECT_FALSE(receive("#m7ojc", "Alice: wx"));
  EXPECT_TRUE(receive("#weather", "Alice: WX"));
  EXPECT_EQ(cli("sensor.watch deL 2"), "OK - deleted rule 2");
  watch.begin(store, m7ojc_rule);
  EXPECT_EQ(cli("sensor.watch"), "sensor.watch on, 0 rules");
  EXPECT_EQ(cli("sensor.watch list"), "No watch rules");
  EXPECT_EQ(cli("sensor.watch add #other wx"), "OK - added rule 1");
}

TEST_F(WatchTest, InvalidOrUncommittedChangesLeaveTheWorkingRulesIntact) {
  for (auto args : {"add", "add #weather", "add weather wx", "add # wx", "add #weather wx,,pm",
                    "add #weather wx, ", "add #weather ,wx", "del", "del 0", "del 2x",
                    "del 1 extra", "list 9", "on extra", "off extra", "add #weather \"wx"}) {
    EXPECT_EQ(cli(std::string("SENSOR.WATCH ") + args).find("Err"), 0U) << args;
  }
  EXPECT_EQ(cli("sensor.watch add #weather " + std::string(120, 'a')).find("Err"), 0U);
  EXPECT_EQ(cli("sensor.watch add #weather " + std::string(200, 'a')).find("Err"), 0U);
  store.writable = false;
  EXPECT_EQ(cli("sensor.watch del 1").find("Err"), 0U);
  EXPECT_EQ(cli("sensor.watch OFF").find("Err"), 0U);
  EXPECT_EQ(cli("sensor.watch add #weather wx").find("Err"), 0U);
  EXPECT_EQ(cli("sensor.watch list"), "1 #m7ojc wx,sensor,sensors");
  watch.begin(store, m7ojc_rule);
  EXPECT_TRUE(receive("#m7ojc", "Alice: wx"));
}

TEST_F(WatchTest, LoadsExistingRulesAndDeletedDefaultFromMeshCoreSettings) {
  DynamicConfigSerializer saved;
  ASSERT_TRUE(saved.setByKey("enabled", "off"));
  ASSERT_TRUE(saved.setByKey("rule1", "-"));
  ASSERT_TRUE(saved.setByKey("rule2", "#weather wx da7*,wx m7ojc"));
  watch.begin(saved, m7ojc_rule);
  EXPECT_EQ(cli("sensor.watch"), "sensor.watch off, 1 rule");
  EXPECT_EQ(cli("sensor.watch list"), "2 #weather wx da7*,wx m7ojc");
  ASSERT_EQ(cli("sensor.watch on"), "OK - sensor.watch on");
  watch.begin(saved, m7ojc_rule);
  EXPECT_TRUE(receive("#weather", "Alice: Wx M7OJC"));
  EXPECT_FALSE(receive("#m7ojc", "Alice: wx"));
}

TEST_F(WatchTest, ListPaginatesWithoutTruncatingRulesAndReusesOnlyDeletedIDs) {
  const std::string long_spec = "#m7ojc " + std::string(120, 'a');
  EXPECT_EQ(cli("sensor.watch add " + long_spec), "OK - added rule 2");
  store.values["rule3"] = long_spec + " ";  // Oversized even though trimming would make it fit.
  watch.begin(store, m7ojc_rule);
  EXPECT_EQ(cli("sensor.watch list 2"), "2 " + long_spec);
  for (int i = 3; i <= 8; ++i) {
    EXPECT_EQ(cli("sensor.watch add #m7ojc wx" + std::to_string(i)), "OK - added rule " + std::to_string(i));
  }
  EXPECT_EQ(cli("sensor.watch add #m7ojc wx9").find("Err"), 0U);
  EXPECT_EQ(cli("sensor.watch list"), "1 #m7ojc wx,sensor,sensors\nnext=2");
  const auto second = cli("sensor.watch list 2");
  EXPECT_EQ(second.find("2 " + long_spec), 0U);
  ASSERT_NE(second.find("next="), std::string::npos);
  const auto next = second.substr(second.find("next=") + 5);
  EXPECT_NE(cli("sensor.watch list " + next).find("8 #m7ojc wx8"), std::string::npos);
  EXPECT_EQ(cli("sensor.watch del 3"), "OK - deleted rule 3");
  EXPECT_EQ(cli("sensor.watch add #local temp"), "OK - added rule 3");
  EXPECT_EQ(cli("sensor.watch list 8"), "8 #m7ojc wx8");
}

TEST_F(WatchTest, HashCandidatesAreUniqueAndTheFullChannelKeyControlsTheMatch) {
  const auto first = channel("#m7ojc");
  ASSERT_EQ(cli("sensor.watch add #m7ojc wx*"), "OK - added rule 2");
  mesh::GroupChannel out[4];
  EXPECT_EQ(watch.searchChannels(first.hash, out, 0), 0);
  ASSERT_EQ(watch.searchChannels(first.hash, out, 4), 1);
  EXPECT_EQ(memcmp(out[0].secret, first.secret, sizeof(first.secret)), 0);
  EXPECT_EQ(watch.searchChannels(first.hash, out, 4, 1), 1);
  mesh::GroupChannel other = first;
  other.secret[0] ^= 1;
  out[0] = other;
  EXPECT_EQ(watch.searchChannels(first.hash, out, 1, 1), 1);
  ASSERT_EQ(watch.searchChannels(first.hash, out, 4, 1), 2);
  EXPECT_EQ(memcmp(out[0].secret, other.secret, sizeof(other.secret)), 0);
  EXPECT_EQ(memcmp(out[1].secret, first.secret, sizeof(first.secret)), 0);
  int collisions = 0;
  for (int i = 0; i < 10000 && collisions < 4; ++i) {
    const auto name = "#ch" + std::to_string(i);
    const auto candidate = channel(name.c_str());
    if (first.hash[0] != candidate.hash[0] || !memcmp(candidate.secret, first.secret, sizeof(first.secret)))
      continue;
    EXPECT_FALSE(receive(name.c_str(), "Alice: WX"));
    const auto result = cli("sensor.watch add " + name + " pm");
    if (++collisions == 4) {
      EXPECT_EQ(result.find("Err"), 0U);
    } else {
      ASSERT_EQ(result.find("OK"), 0U);
      EXPECT_TRUE(receive(name.c_str(), "Alice: pm"));
      EXPECT_FALSE(receive(name.c_str(), "Alice: wx"));
    }
  }
  ASSERT_EQ(collisions, 4);
  EXPECT_EQ(watch.searchChannels(first.hash, out, 4), 4);
  EXPECT_EQ(watch.searchChannels(first.hash, out, 1), 1);
  EXPECT_EQ(cli("sensor.watch add #m7ojc temp"), "OK - added rule 6");
  ASSERT_EQ(cli("sensor.watch off"), "OK - sensor.watch off");
  EXPECT_EQ(watch.searchChannels(first.hash, out, 4, 1), 1);
}

TEST_F(WatchTest, ApplicationChoosesItsDefaultsAndFormatsOneReplyOnTheRequestChannel) {
  watch.begin(store);
  EXPECT_EQ(cli("sensor.watch"), "sensor.watch on, 0 rules");
  EXPECT_FALSE(receive("#m7ojc", "Alice: wx"));
  watch.begin(store, "#tank level*");
  ASSERT_EQ(cli("sensor.watch add #tank level 2"), "OK - added rule 2");
  int calls = 0;
  auto format = [&](const char* request, char* body, size_t size) {
    ++calls;
    EXPECT_STREQ(request, "LeVeL 2");
    return snprintf(body, size, "Tank 2 is 75%% full");
  };
  EXPECT_FALSE(deliver("#other", "Alice: level 2", format));
  ASSERT_TRUE(deliver("#tank", "Alice:   LeVeL 2  ", format));
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(node.sends, 1);
  EXPECT_EQ(node.hash_size, 3);
  const auto tank = channel("#tank");
  EXPECT_EQ(memcmp(node.destination.secret, tank.secret, sizeof(tank.secret)), 0);
  uint32_t timestamp;
  memcpy(&timestamp, node.response.payload, sizeof(timestamp));
  EXPECT_EQ(timestamp, 1001U);
  EXPECT_EQ(node.response.payload[4], TXT_TYPE_PLAIN << 2);
  EXPECT_EQ(std::string(reinterpret_cast<char*>(node.response.payload + 5), node.response.payload_len - 5),
            "Station: Tank 2 is 75% full");
}

TEST_F(WatchTest, SenderPrefixCountsTowardByteLimitAndOnlyCompleteRepliesAreSent) {
  node.name = "Météo";
  const size_t budget = MAX_TEXT_LEN - strlen(node.name) - 2;
  const std::string unit = "µg/m³";
  std::string reply = std::string(budget - unit.size(), 'x') + unit;
  auto format = [&](const char*, char* body, size_t size) {
    EXPECT_EQ(size, budget + 1);
    return snprintf(body, size, "%s", reply.c_str());
  };
  ASSERT_TRUE(deliver("#m7ojc", "Alice: wx", format));
  EXPECT_EQ(node.response.payload_len, 5 + MAX_TEXT_LEN);
  EXPECT_EQ(std::string(reinterpret_cast<char*>(node.response.payload + 5), MAX_TEXT_LEN),
            std::string(node.name) + ": " + reply);
  reply += 'x';
  EXPECT_FALSE(deliver("#m7ojc", "Alice: wx", format));
  reply.clear();
  EXPECT_FALSE(deliver("#m7ojc", "Alice: wx", format));
  EXPECT_FALSE(deliver("#m7ojc", "Alice: wx", [](const char*, char*, size_t) { return -1; }));
  node.pool_full = true;
  reply = "ok";
  EXPECT_FALSE(deliver("#m7ojc", "Alice: wx", format));
  EXPECT_EQ(node.sends, 1);
}
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
