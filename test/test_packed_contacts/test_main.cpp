#include <gtest/gtest.h>
#include <ed_25519.h>
#include <filesystem>
#include <fstream>
#include <tuple>
#include <vector>
#include "../../examples/companion_radio/PackedContacts.h"

// Use the real packet format and verify the sender's signature on the host.
mesh::Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }
bool mesh::Identity::verify(const uint8_t* sig, const uint8_t* data, int size) const {
  return ed25519_verify(sig, data, size, pub_key);
}

namespace fs = std::filesystem;

class Packed : public ::testing::Test {
protected:
  char root[64] = "/tmp/mesh-packed-XXXXXX";
  PackedContacts store{root};
  struct AllowAll : ContactRecoveryFilter {
    bool allowsRecovery(uint8_t, uint8_t) const override { return true; }
  } autoAdd;
  ContactInfo c{};
  std::vector<uint8_t> raw;

  void SetUp() override {
    ASSERT_NE(nullptr, mkdtemp(root));
    fs::create_directory(fs::path(root) / "bl");
    ASSERT_TRUE(store.begin());
    raw = signedAdvert(42);
    ASSERT_TRUE(store.fromAdvert(raw.data(), raw.size(), c, true));
    c.storage_slot = 0;
  }
  static std::vector<uint8_t> signedAdvert(unsigned id) {
    uint8_t seed[32] = {}, priv[64], key[32];
    memcpy(seed, &id, sizeof(id));
    ed25519_create_keypair(key, priv, seed);
    std::vector<uint8_t> packet = {17, 0};
    packet.insert(packet.end(), key, key + 32);
    packet.insert(packet.end(), {1, 0, 0, 0});
    packet.resize(102);
    packet.insert(packet.end(), {0x81, 'n', 'o', 'd', 'e'});
    std::vector<uint8_t> message(packet.begin() + 2, packet.begin() + 38);
    message.insert(message.end(), packet.begin() + 102, packet.end());
    ed25519_sign(packet.data() + 38, message.data(), message.size(), key, priv);
    return packet;
  }
  void TearDown() override { fs::remove_all(root); }
  void blob(const std::vector<uint8_t>& bytes) {
    char prefix[17];
    ContactInfo advertised;
    ASSERT_TRUE(store.fromAdvert(bytes.data(), bytes.size(), advertised, false));
    mesh::Utils::toHex(prefix, advertised.id.pub_key, 8);
    std::ofstream(fs::path(root) / "bl" / prefix, std::ios::binary)
        .write((const char*)bytes.data(), bytes.size());
  }
};

TEST_F(Packed, PreservesSignedAdvertAndLocalOverridesAcrossReboot) {
  c.flags = 0x1f;
  c.lastmod = 901;
  c.sync_since = 54;
  c.gps_lat = 123;
  c.gps_lon = -456;
  c.out_path_len = 0x42;
  memcpy(c.out_path, "abcd", 4);
  ASSERT_TRUE(store.put(c, raw.data(), raw.size()));
  strcpy(c.name, "local name");
  ASSERT_TRUE(store.put(c));
  PackedContacts boot(root);
  ASSERT_TRUE(boot.begin());
  ContactInfo saved;
  uint8_t bytes[MAX_TRANS_UNIT], len;
  ASSERT_TRUE(boot.get(0, saved, bytes, &len));
  EXPECT_EQ(raw, std::vector<uint8_t>(bytes, bytes + len));
  EXPECT_EQ(saved.flags, 0x1f);
  EXPECT_STREQ(saved.name, "local name");
  EXPECT_EQ(saved.gps_lat, 123);
  EXPECT_EQ(saved.gps_lon, -456);
  EXPECT_EQ(saved.sync_since, 54u);
  EXPECT_EQ(saved.lastmod, 901u);
  EXPECT_EQ(saved.out_path_len, 0x42);
  EXPECT_EQ(memcmp(saved.out_path, "abcd", 4), 0);
}

TEST_F(Packed, FullTableEvictsOnlyOldestNonFavouriteAndReusesItsSlot) {
  ContactInfo contacts[MAX_CONTACTS]{};
  for (unsigned i = 0; i < MAX_CONTACTS; ++i) {
    contacts[i] = c;
    contacts[i].id.pub_key[0] = i;
    contacts[i].storage_slot = i;
    contacts[i].flags = 1;
    contacts[i].lastmod = i;
    ASSERT_TRUE(store.put(contacts[i]));
  }
  EXPECT_EQ(-1, store.freeSlot());
  EXPECT_EQ(nullptr, oldestNonFavourite(contacts, MAX_CONTACTS));
  contacts[2].flags = contacts[5].flags = 0;
  contacts[2].lastmod = 100;
  ASSERT_TRUE(store.put(contacts[2]));
  ASSERT_TRUE(store.put(contacts[5]));
  auto* victim = oldestNonFavourite(contacts, MAX_CONTACTS);
  ASSERT_EQ(victim, &contacts[5]);
  c.storage_slot = victim->storage_slot;
  ASSERT_TRUE(store.put(c, raw.data(), raw.size()));
  ASSERT_TRUE(store.begin());
  ContactInfo saved;
  ASSERT_TRUE(store.get(5, saved));
  EXPECT_TRUE(saved.id.matches(c.id));
  ASSERT_TRUE(store.get(0, saved));
  EXPECT_TRUE(saved.isFav());
  EXPECT_EQ(-1, store.freeSlot());
}

TEST_F(Packed, IncompleteReplacementKeepsOldContactAndCanBeRetried) {
  ASSERT_TRUE(store.put(c, raw.data(), raw.size()));
  auto file = fs::path(root) / "c4-0";
  auto first = fs::file_size(file);
  ContactInfo next = c;
  next.id.pub_key[3] ^= 0xff;
  ASSERT_TRUE(store.put(next));
  auto end = fs::file_size(file);
  std::ifstream input(file, std::ios::binary);
  std::string records((std::istreambuf_iterator<char>(input)), {});
  for (size_t cut = first; cut < end; ++cut) {
    std::ofstream(file, std::ios::binary).write(records.data(), cut);
    ASSERT_TRUE(store.begin()) << cut;
    ContactInfo saved;
    ASSERT_TRUE(store.get(0, saved));
    ASSERT_TRUE(saved.id.matches(c.id));
    ASSERT_TRUE(store.put(next));
    ASSERT_TRUE(store.begin());
    uint8_t len = 99;
    ASSERT_TRUE(store.get(0, saved, nullptr, &len));
    EXPECT_TRUE(saved.id.matches(next.id));
    EXPECT_EQ(len, 0);
  }
  ASSERT_TRUE(store.erase(0));
  ASSERT_TRUE(store.begin());
  EXPECT_FALSE(store.occupied(0));
}

TEST_F(Packed, CompactionPreservesOtherSlotsAndInterruptedPromotion) {
  c.storage_slot = 16;
  ASSERT_TRUE(store.put(c, raw.data(), raw.size()));
  c.storage_slot = 0;
  c.id.pub_key[0] ^= 0xff;
  for (int i = 0; i < 180; ++i) { c.lastmod = i; ASSERT_TRUE(store.put(c)); }
  auto file = fs::path(root) / "c4-0";
  EXPECT_LT(fs::file_size(file), 1800u);
  fs::rename(file, file.string() + ".old");
  std::ofstream(file.string() + ".tmp") << "partial";
  ASSERT_TRUE(store.begin());
  ContactInfo saved;
  ASSERT_TRUE(store.get(0, saved));
  EXPECT_EQ(saved.lastmod, 179u);
  uint8_t bytes[MAX_TRANS_UNIT], len;
  ASSERT_TRUE(store.get(16, saved, bytes, &len));
  EXPECT_EQ(raw, std::vector<uint8_t>(bytes, bytes + len));
}

TEST_F(Packed, MigratesLegacyMetadataAndDoesNotResurrectRemovedContacts) {
  std::string row(152, 0);
  memcpy(&row[0], c.id.pub_key, 32);
  memcpy(&row[32], "old name", 8);
  row[64] = 1; row[65] = 0x13; row[71] = char(0xff);
  std::ofstream(fs::path(root) / "contacts3", std::ios::binary).write(row.data(), row.size());
  blob(raw);
  ASSERT_TRUE(store.migrate(autoAdd));
  EXPECT_FALSE(fs::exists(fs::path(root) / "contacts3"));
  ASSERT_TRUE(store.begin());
  ASSERT_TRUE(store.migrate(autoAdd));
  ContactInfo saved;
  uint8_t bytes[MAX_TRANS_UNIT], len;
  ASSERT_TRUE(store.get(0, saved, bytes, &len));
  EXPECT_EQ(saved.flags, 0x13);
  EXPECT_STREQ(saved.name, "old name");
  EXPECT_EQ(raw, std::vector<uint8_t>(bytes, bytes + len));
  ASSERT_TRUE(store.erase(0));
  ASSERT_TRUE(store.begin());
  ASSERT_TRUE(store.migrate(autoAdd));
  EXPECT_FALSE(store.occupied(0));
}

TEST_F(Packed, DamagedLegacyListOnlyRecoversVerifiedNamedAdverts) {
  std::ofstream(fs::path(root) / "contacts3") << "incomplete";
  blob(raw);
  auto bad = raw;
  bad[38] ^= 1;
  std::ofstream(fs::path(root) / "bl/FFFFFFFFFFFFFFFF", std::ios::binary).write((const char*)bad.data(), bad.size());
  ASSERT_TRUE(store.migrate(autoAdd));
  EXPECT_EQ(store.freeSlot(), 1);
  ContactInfo saved;
  ASSERT_TRUE(store.get(0, saved));
  EXPECT_TRUE(saved.id.matches(c.id));
  EXPECT_FALSE(saved.isFav());
  EXPECT_TRUE(fs::exists(fs::path(root) / "bl/FFFFFFFFFFFFFFFF"));
}

TEST_F(Packed, ExplicitRecoveryRestoresCachedAdvertFromEmptyLegacyListOnlyOnce) {
  std::ofstream(fs::path(root) / "contacts3", std::ios::binary).close();
  blob(raw);
  ASSERT_TRUE(store.migrate(autoAdd, true));
  ContactInfo saved;
  ASSERT_TRUE(store.get(0, saved));
  EXPECT_TRUE(saved.id.matches(c.id));
  ASSERT_TRUE(store.erase(0));
  blob(raw);
  ASSERT_TRUE(store.begin());
  ASSERT_TRUE(store.migrate(autoAdd, true));
  EXPECT_FALSE(store.occupied(0));
}

TEST_F(Packed, SmallerBuildLeavesOversizedLegacyStoreIntact) {
  std::ofstream legacy(fs::path(root) / "contacts3", std::ios::binary);
  for (unsigned i = 0; i <= MAX_CONTACTS; ++i) {
    uint8_t row[152] = {};
    memcpy(row, c.id.pub_key, PUB_KEY_SIZE);
    row[PUB_KEY_SIZE - 1] ^= i;
    row[64] = 1;
    legacy.write((const char*)row, sizeof(row));
  }
  legacy.close();
  blob(raw);
  EXPECT_FALSE(store.migrate(autoAdd));
  EXPECT_EQ(store.freeSlot(), 0);
  EXPECT_TRUE(fs::exists(fs::path(root) / "contacts3"));
  EXPECT_FALSE(fs::exists(fs::path(root) / "c4-ready"));
  EXPECT_FALSE(fs::is_empty(fs::path(root) / "bl"));
}

TEST_F(Packed, CompletedMigrationDoesNotDeleteARecreatedLegacyFile) {
  ASSERT_TRUE(store.migrate(autoAdd));
  std::ofstream(fs::path(root) / "contacts3") << "newer legacy file";
  ASSERT_TRUE(store.migrate(autoAdd));
  EXPECT_EQ(fs::file_size(fs::path(root) / "contacts3"), 17u);
}

TEST_F(Packed, UnknownFormatIsLeftUntouched) {
  std::ofstream(fs::path(root) / "c4-ready") << '5';
  blob(raw);
  EXPECT_FALSE(store.migrate(autoAdd, true));
  EXPECT_EQ(store.freeSlot(), 0);
  EXPECT_FALSE(fs::is_empty(fs::path(root) / "bl"));
}

TEST_F(Packed, RecoveryKeepsFavouritesIfMigrationMarkerIsMissing) {
  for (unsigned slot = 0; slot < MAX_CONTACTS; ++slot) {
    ContactInfo fav = c;
    fav.id.pub_key[12] ^= 0x80;
    memcpy(fav.id.pub_key, &slot, sizeof(slot));
    fav.flags = 1;
    fav.lastmod = 0;
    fav.storage_slot = slot;
    ASSERT_TRUE(store.put(fav));
  }
  blob(raw);
  ASSERT_TRUE(store.migrate(autoAdd, true));
  ASSERT_TRUE(store.begin());
  for (unsigned slot = 0; slot < MAX_CONTACTS; ++slot) {
    ContactInfo saved;
    ASSERT_TRUE(store.get(slot, saved));
    EXPECT_TRUE(saved.isFav());
    EXPECT_EQ(memcmp(saved.id.pub_key, &slot, sizeof(slot)), 0);
  }
}

class LegacyCapacity : public Packed, public ::testing::WithParamInterface<std::tuple<unsigned, bool>> {};

TEST_P(LegacyCapacity, SavedContactsHavePriorityOverUnlistedAdverts) {
  const auto [percent, recover] = GetParam();
  const unsigned listed = MAX_CONTACTS * percent / 100;
  std::ofstream legacy(fs::path(root) / "contacts3", std::ios::binary);
  std::vector<std::vector<uint8_t>> adverts;
  for (unsigned i = 0; i <= MAX_CONTACTS; ++i) {
    auto advert = signedAdvert(i);
    blob(advert);
    if (i >= listed) continue;
    uint8_t row[152] = {};
    memcpy(row, advert.data() + 2, PUB_KEY_SIZE);
    row[64] = 2;  // locally edited type
    row[65] = i % 2;
    row[71] = OUT_PATH_UNKNOWN;
    legacy.write((const char*)row, sizeof(row));
    adverts.push_back(advert);
  }
  legacy.close();
  ASSERT_TRUE(store.migrate(autoAdd, recover));
  ASSERT_TRUE(store.begin());
  for (unsigned i = 0; i < MAX_CONTACTS; ++i) {
    ASSERT_EQ(store.occupied(i), recover || i < listed) << i;
    if (i >= listed) continue;
    ContactInfo saved;
    uint8_t bytes[MAX_TRANS_UNIT], len;
    ASSERT_TRUE(store.get(i, saved, bytes, &len));
    EXPECT_EQ(adverts[i], std::vector<uint8_t>(bytes, bytes + len));
    EXPECT_EQ(saved.type, 2);
    EXPECT_EQ(saved.flags, i % 2);
  }
}
INSTANTIATE_TEST_SUITE_P(AddressBooks, LegacyCapacity,
                         ::testing::Combine(::testing::Values(40u, 50u, 100u), ::testing::Bool()));

struct RecoveryCase { uint8_t type, hops; bool accepted; };
class FilteredRecovery : public Packed, public ::testing::WithParamInterface<RecoveryCase> {};

TEST_P(FilteredRecovery, AppliesTypeAndHopSettingsOnlyToUnlistedAdverts) {
  struct Filter : ContactRecoveryFilter {
    uint8_t type;
    bool allowsRecovery(uint8_t t, uint8_t hops) const override { return t == type && hops < 2; }
  } filter;
  const auto [type, hops, accepted] = GetParam();
  filter.type = type;
  uint8_t row[152] = {};
  row[0] = 12; row[64] = 2; row[65] = 1; row[71] = OUT_PATH_UNKNOWN;
  std::ofstream(fs::path(root) / "contacts3", std::ios::binary).write((const char*)row, sizeof(row));
  auto packet = raw;  // signed user advert, two-byte path hashes
  packet[1] = 0x40 | hops;
  packet.insert(packet.begin() + 2, 2 * hops, 0xab);
  blob(packet);
  ASSERT_TRUE(store.migrate(filter, true));
  ASSERT_TRUE(store.begin());
  ContactInfo saved;
  ASSERT_TRUE(store.get(0, saved));
  EXPECT_EQ(saved.id.pub_key[0], 12);
  EXPECT_TRUE(saved.isFav());
  ASSERT_EQ(store.occupied(1), accepted);
  if (accepted) {
    ASSERT_TRUE(store.get(1, saved));
    EXPECT_TRUE(saved.id.matches(c.id));
  }
}

INSTANTIATE_TEST_SUITE_P(Recovery, FilteredRecovery, ::testing::Values(
    RecoveryCase{2, 0, false}, RecoveryCase{1, 2, false}, RecoveryCase{1, 1, true}));

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
