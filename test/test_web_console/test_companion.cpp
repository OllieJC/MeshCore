#include <gtest/gtest.h>
#include <ArduinoJson.h>
#include <helpers/BaseChatMesh.h>
#include "../../examples/companion_radio/AdminPassword.h"

// The native target omits the device identity crypto backend.
mesh::Identity::Identity() : pub_key{} {}

// The same channel and contact shapes as firmware, with two writable channel slots.
static struct {
  ChannelDetails slots[2] = {};
  ContactInfo peer{};
  bool duplicate = false, removed = false;
  int contactWrites = 0;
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
    const int n = i - MAX_ANON_CONTACTS;
    contact.type = n == 1 ? ADV_TYPE_CHAT : ADV_TYPE_REPEATER;
    if (duplicate && n == 2) strcpy(contact.name, "Station 1");
    contact.id.pub_key[0] = n;
    contact.flags = n <= 2 ? 1 : 0;
    contact.gps_lat = n == 0 ? 0 : 51000000;
    return true;
  }
  ContactInfo* lookupContactByPubKey(const uint8_t* key, int length) {
    return !removed && length == PUB_KEY_SIZE && !memcmp(key, peer.id.pub_key, length) ? &peer : nullptr;
  }
  bool deleteContactByKey(const uint8_t* key) {
    if (removed || !lookupContactByPubKey(key, PUB_KEY_SIZE)) return false;
    removed = true; return true;
  }
  void setContactFavourite(ContactInfo& c, bool fav) {
    if (c.isFav() != fav) { c.flags = (c.flags & ~1) | fav; ++contactWrites; }
  }
  bool send(uint8_t type, uint32_t time, const char* text, ChatPacketHash* hash) {
    mesh::Packet pkt;
    pkt.header = type << PH_TYPE_SHIFT;
    memcpy(pkt.payload, &time, 4);
    size_t size = strlen(text);
    memcpy(pkt.payload + 4, text, size);
    pkt.payload_len = 4 + size;
    if (!hash->accept(pkt)) return false;
    ++transmissions;
    return true;
  }
  int sendMessage(const ContactInfo&, uint32_t time, uint8_t, const char* text, uint32_t&, uint32_t&, ChatPacketHash* hash) {
    return send(PAYLOAD_TYPE_TXT_MSG, time, text, hash) ? MSG_SEND_SENT_DIRECT : MSG_SEND_FAILED;
  }
  bool sendGroupMessage(uint32_t time, const mesh::GroupChannel&, const char*, const char* text, size_t, ChatPacketHash* hash) {
    return send(PAYLOAD_TYPE_GRP_TXT, time, text, hash);
  }
} the_mesh;
static struct { uint32_t getCurrentTimeUnique() const { return 100; } } rtc_clock;

namespace nodeweb { uint32_t webBootId() { return 123; } }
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
  strcpy(the_mesh.peer.name, "Alice");
  for (int i = 0; i < 10; ++i) nodeweb::messages.addDirect(i, the_mesh.peer, "hello");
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

TEST_F(WebCompanion, AddressesMessagesByPeerAndChannelIdentityAcrossBoots) {
  in["name"] = "#local";
  ASSERT_EQ(post("/api/join"), nullptr);
  const auto channel = out["channels"][0]["thread"].as<std::string>();
  ASSERT_EQ(channel.size(), 17u);
  in.clear(); in["channel"] = 0; in["thread"] = "stale"; in["text"] = "hello";
  EXPECT_NE(post("/api/send"), nullptr);
  in["thread"] = channel;
  ASSERT_EQ(post("/api/send"), nullptr);
  EXPECT_EQ(out["messages"][0]["thread"], channel);
  in["peer"] = std::string(64, '0');
  EXPECT_NE(post("/api/send"), nullptr);  // Ambiguous recipient.
  in.remove("channel"); in.remove("thread"); in["since"] = 1;
  strcpy(the_mesh.peer.name, "#local");
  ASSERT_EQ(post("/api/send"), nullptr);
  EXPECT_EQ(out["messages"].size(), 1u);
  EXPECT_EQ(out["messages"][0]["thread"], "d" + std::string(64, '0'));
  EXPECT_EQ(out["messages"][0]["sent"], true);
  EXPECT_EQ(out["bootId"], 123);
  in["peer"] = std::string(64, 'a');
  EXPECT_NE(post("/api/send"), nullptr);
  in["peer"] = std::string(64, 'x');
  EXPECT_NE(post("/api/send"), nullptr);
  EXPECT_EQ(the_mesh.transmissions, 2);
  in["since"] = 2; in["bootId"] = 122;
  ASSERT_EQ(post("/api/messages"), nullptr);
  EXPECT_EQ(out["messages"].size(), 2u);
  in["bootId"] = 123;
  ASSERT_EQ(post("/api/messages"), nullptr);
  EXPECT_EQ(out["messages"].size(), 0u);
}

TEST_F(WebCompanion, FavouritesCombineWithLocationAndType) {
  in["favourite"] = true;
  ASSERT_EQ(post("/api/contacts"), nullptr);
  EXPECT_EQ(out["total"], 17);
  EXPECT_EQ(out["contacts"].size(), 3u);
  in["gps"] = true; in["type"] = ADV_TYPE_REPEATER;
  ASSERT_EQ(post("/api/contacts"), nullptr);
  ASSERT_EQ(out["contacts"].size(), 1u);
  EXPECT_EQ(out["contacts"][0]["favourite"], true);
  EXPECT_STREQ(out["contacts"][0]["name"], "Station 2");
  in["favourite"] = "yes";
  EXPECT_NE(post("/api/contacts"), nullptr);
}

TEST(Companion, UsesTheIncomingTransportForPasswordCommandsWhenBluetoothAndWifiAreConnected) {
  struct TestPort : BaseSerialInterface {
    bool connected = false, pending = false;
    void enable() override {}
    void disable() override {}
    bool isEnabled() const override { return true; }
    bool isConnected() const override { return connected; }
    bool isWriteBusy() const override { return false; }
    size_t writeFrame(const uint8_t[], size_t n) override { return n; }
    size_t checkRecvFrame(uint8_t dest[]) override {
      if (!pending) return 0;
      pending = false;
      dest[0] = 1;
      return 1;
    }
  } wifi, ble;
  MultiSerialInterface ports;
  ports.addInterface(InterfaceType::WiFi, &wifi);
  ports.addInterface(InterfaceType::Bluetooth, &ble);
  ports.enable();
  EXPECT_FALSE(ports.isConnected());
  wifi.connected = true;
  EXPECT_TRUE(ports.isConnected());
  EXPECT_FALSE(ports.isConnected(InterfaceType::Bluetooth));
  ble.connected = true;
  EXPECT_TRUE(ports.isConnected(InterfaceType::Bluetooth));
  uint8_t frame[1];
  ble.pending = true;
  ASSERT_EQ(ports.checkRecvFrame(frame), 1u);
  EXPECT_TRUE(canSetAdminPassword(ports.lastInput()));
  wifi.pending = true;
  ASSERT_EQ(ports.checkRecvFrame(frame), 1u);
  EXPECT_FALSE(canSetAdminPassword(ports.lastInput()));
  ports.disable();
  EXPECT_FALSE(ports.isConnected(InterfaceType::Bluetooth));
}

TEST_F(WebCompanion, CardNameLookupRequiresOneExactMatchAndWritesRequireAFullKey) {
  in["name"] = "Station 1";
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_STREQ(out["contact"]["name"], "Station 1");
  EXPECT_TRUE(out["contact"]["id"].as<std::string>().size() == 64);
  the_mesh.duplicate = true;
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_TRUE(out["contact"].isNull());
  EXPECT_EQ(out["ambiguous"], true);
  in["name"] = "Station";
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_TRUE(out["contact"].isNull());
  in["action"] = "delete";
  EXPECT_NE(post("/api/contact"), nullptr);
  in.clear(); in["id"] = std::string(62, '0'); in["action"] = "delete";
  EXPECT_NE(post("/api/contact"), nullptr);
  EXPECT_FALSE(the_mesh.removed);
}

TEST_F(WebCompanion, CardShowsStoredDetailsAndAppliesOnlyKeyedActions) {
  auto& peer = the_mesh.peer;
  strcpy(peer.name,"Robin"); peer.type = ADV_TYPE_CHAT; peer.flags = 0x12;
  peer.gps_lat = 51123456; peer.lastmod = 12; peer.last_advert_timestamp = 10;
  peer.out_path_len = 0x41; peer.out_path[0] = 0xAB; peer.out_path[1] = 0xCD;
  in["id"] = std::string(64,'0');
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_STREQ(out["contact"]["name"],"Robin");
  EXPECT_STREQ(out["contact"]["path"],"ABCD");
  EXPECT_EQ(out["contact"]["hops"],1);
  EXPECT_EQ(out["contact"]["updated"],12);
  EXPECT_EQ(out["contact"]["flags"],0x12);
  in["action"] = "favourite"; in["favourite"] = "true";
  EXPECT_NE(post("/api/contact"), nullptr);
  in["favourite"] = true;
  ASSERT_EQ(post("/api/contact"), nullptr);
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_EQ(peer.flags,0x13);
  EXPECT_EQ(out["contact"]["favourite"],true);
  EXPECT_EQ(the_mesh.contactWrites,1);
  in["favourite"] = false;
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_EQ(peer.flags,0x12);
  peer.type = ADV_TYPE_NONE;
  in["action"] = "delete";
  EXPECT_NE(post("/api/contact"), nullptr);
  peer.type = ADV_TYPE_CHAT;
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_TRUE(the_mesh.removed); EXPECT_TRUE(out["contact"].isNull());
  in.remove("action");
  ASSERT_EQ(post("/api/contact"), nullptr);
  EXPECT_TRUE(out["contact"].isNull());
}

TEST_F(WebCompanion, ResendVerifiesOriginalPacketAndDoesNotAppendHistory) {
  in["name"] = "#local";
  ASSERT_EQ(post("/api/join"), nullptr);
  in.clear(); in["channel"] = 0; in["text"] = "hi";
  ASSERT_EQ(post("/api/send"), nullptr);
  const auto hash = out["messages"][0]["hash"].as<std::string>();
  in["resend"] = hash; in["time"] = 100;
  ASSERT_EQ(post("/api/send"), nullptr);
  EXPECT_EQ(out["cursor"], 1);
  in["time"] = 99;
  EXPECT_NE(post("/api/send"), nullptr);
  EXPECT_EQ(the_mesh.transmissions, 2);
}

TEST_F(WebCompanion, CountsOverheardRelaysBeforeDeduplicationAndPreservesHash) {
  mesh::Packet p;
  p.header = (PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
  p.payload[0] = 42; p.payload_len = 1;
  ChatPacketHash hash;
  ASSERT_TRUE(hash.accept(p));
  nodeweb::messages.track(hash, OUT_PATH_UNKNOWN);
  nodeweb::messages.heard(p, 0); // No relay has touched this flood.
  p.setPathHashSizeAndCount(2, 7);
  p.path[12] = 0xab; p.path[13] = 0xcd; p._snr = -12;
  for (uint32_t i = 1; i <= 8; ++i) nodeweb::messages.heard(p, i);
  p.payload[0] ^= 1;
  nodeweb::messages.heard(p, 9);
  ASSERT_EQ(post("/api/chat"), nullptr);
  const auto tx = out["heard"][0];
  EXPECT_EQ(tx["count"], 8);
  EXPECT_EQ(tx["recent"].size(), 4u);
  EXPECT_EQ(tx["recent"][0]["time"], 5);
  EXPECT_EQ(tx["recent"][3]["hops"], 7);
  EXPECT_EQ(tx["recent"][3]["snr"], -3);
  EXPECT_STRCASEEQ(tx["recent"][3]["relay"], "ABCD");
  in["heardRevision"] = out["heardRevision"].as<unsigned>(); in["bootId"] = 123;
  ASSERT_EQ(post("/api/messages"), nullptr);
  EXPECT_TRUE(out["heard"].isNull());
}
