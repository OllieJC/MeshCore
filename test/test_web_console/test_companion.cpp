#include <gtest/gtest.h>
#include <ArduinoJson.h>
#include <helpers/BaseChatMesh.h>

// The native target omits the device identity crypto backend.
mesh::Identity::Identity() : pub_key{} {}

// The same channel and contact shapes as firmware, with two writable channel slots.
static struct {
  ChannelDetails slots[2] = {};
  int writes = 0, transmissions = 0;
  const char* getNodeName() const { return "Console"; }
  bool getChannel(int i, ChannelDetails& ch) const {
    if (i < 0 || i >= 2) return false;
    ch = slots[i]; return true;
  }
  bool setChannel(int i, const ChannelDetails& ch) {
    if (i < 0 || i >= 2) return false;
    slots[i] = ch; return true;
  }
  void saveChannels() { ++writes; }
  int getNumContacts() const { return 17; }
  bool getContactByIdx(int i, ContactInfo& contact) const {
    if (i < MAX_ANON_CONTACTS || i >= MAX_ANON_CONTACTS + getNumContacts()) return false;
    contact = {};
    snprintf(contact.name, sizeof(contact.name), "Station %d", i - MAX_ANON_CONTACTS);
    contact.type = ADV_TYPE_REPEATER;
    return true;
  }
  bool sendGroupMessage(uint32_t, const mesh::GroupChannel&, const char*, const char*, size_t) {
    ++transmissions; return true;
  }
} the_mesh;
static struct { uint32_t getCurrentTime() const { return 100; } } rtc_clock;

#include "../../examples/network_console/CompanionConsole.h"

class WebCompanion : public ::testing::Test {
protected:
  JsonDocument in, out;
  void SetUp() override { the_mesh = {}; nodeweb::messages = {}; }
  const char* post(const char* path) {
    out.clear();
    return nodeweb::companionApi(path, in.as<JsonObjectConst>(), out);
  }
};

TEST_F(WebCompanion, JoinsPersistWithoutReplacingOrDuplicatingChannels) {
  in["name"] = "#local";
  ASSERT_EQ(post("/api/join"), nullptr);
  EXPECT_EQ(the_mesh.writes, 1);
  ASSERT_EQ(post("/api/join"), nullptr);
  EXPECT_EQ(the_mesh.writes, 1);
  in["name"] = "Club"; in["key"] = "1234";
  EXPECT_NE(post("/api/join"), nullptr);
  in["key"] = "0123456789abcdef0123456789abcdef";
  ASSERT_EQ(post("/api/join"), nullptr);
  EXPECT_STREQ(out["channels"][0]["name"], "#local");
  EXPECT_STREQ(out["channels"][1]["name"], "Club");
  EXPECT_TRUE(out["channels"][1]["key"].isNull());
  in["name"] = "#extra"; in.remove("key");
  EXPECT_NE(post("/api/join"), nullptr);
  EXPECT_EQ(the_mesh.writes, 2);
}

TEST_F(WebCompanion, ViewsMessagesWithoutDrainingAndRejectsOversizeSends) {
  in["name"] = "#local";
  ASSERT_EQ(post("/api/join"), nullptr);
  for (int i = 0; i < 10; ++i) nodeweb::messages.add(i, "Alice", "hello");
  ASSERT_EQ(post("/api/chat"), nullptr);
  ASSERT_EQ(out["messages"].size(), 8u);
  EXPECT_EQ(out["messages"][0]["time"], 2);
  EXPECT_STREQ(out["messages"][0]["source"], "Alice");
  EXPECT_EQ(out["messages"][0]["text"].as<JsonString>().size(), 5u);
  in["since"] = 10; in["channel"] = 0; in["text"] = "hi";
  ASSERT_EQ(post("/api/send"), nullptr);
  EXPECT_EQ(out["messages"].size(), 1u);
  EXPECT_EQ(out["messages"][0]["sent"], true);
  ASSERT_EQ(post("/api/messages"), nullptr);
  EXPECT_STREQ(out["messages"][0]["text"], "hi");
  in["text"] = std::string(MAX_TEXT_LEN, 'a');
  EXPECT_NE(post("/api/send"), nullptr);
  EXPECT_EQ(the_mesh.transmissions, 1);
}

TEST_F(WebCompanion, PaginatesNamedContactsAndSkipsAnonymousSlots) {
  ASSERT_EQ(post("/api/contacts"), nullptr);
  EXPECT_EQ(out["contacts"].size(), 16u);
  EXPECT_STREQ(out["contacts"][0]["name"], "Station 0");
  EXPECT_STREQ(out["contacts"][15]["name"], "Station 15");
  in["offset"] = out["next"].as<int>();
  ASSERT_EQ(post("/api/contacts"), nullptr);
  EXPECT_EQ(out["contacts"].size(), 1u);
  EXPECT_STREQ(out["contacts"][0]["name"], "Station 16");
  EXPECT_EQ(out["next"], -1);
}
