#pragma once
#include <ArduinoJson.h>

// A small independent window. Opening a browser must never drain the app inbox.
struct WebMessages {
  struct Entry {
    uint32_t time;
    char source[32], text[MAX_TEXT_LEN + 1];
    uint8_t peer[PUB_KEY_SIZE];
    bool direct, sent;
    int8_t hops;
    uint8_t hash[MAX_HASH_SIZE];

    void received(const mesh::Packet* pkt) {
      // Direct routing consumes its path in transit. The receiver cannot infer a hop count.
      hops = pkt->isRouteDirect() ? -1 : pkt->getPathHashCount();
    }
  };
  static constexpr unsigned capacity = 8;
  Entry entries[capacity] = {};
  uint32_t latest = 0;

  // Independent of inbox traffic. Keep total observations and the last four paths per send.
  struct Observation {
    uint32_t time;
    uint8_t hops, width, relay[3];
    int8_t snr;
  };
  struct Transmission {
    uint32_t id, count;
    uint8_t hash[MAX_HASH_SIZE], route;
    Observation recent[4];
  };
  Transmission sentPackets[capacity] = {};
  uint32_t nextTx = 0, revision = 0;

  void track(const ChatPacketHash& hash, uint8_t route) {
    for (auto& tx : sentPackets) {
      if (tx.id && !memcmp(tx.hash, hash.bytes, MAX_HASH_SIZE)) {
        tx.route = route;
        return;
      }
    }
    auto& tx = sentPackets[nextTx++ % capacity];
    tx.id = nextTx;
    tx.count = 0;
    tx.route = route;
    memcpy(tx.hash, hash.bytes, MAX_HASH_SIZE);
    ++revision;
  }

  void sent(Entry& e, const ChatPacketHash& hash, uint8_t route = OUT_PATH_UNKNOWN) {
    memcpy(e.hash, hash.bytes, MAX_HASH_SIZE);
    track(hash, route);
  }

  void heard(const mesh::Packet& pkt, uint32_t now) {
    const auto type = pkt.getPayloadType();
    if (!nextTx || (type != PAYLOAD_TYPE_GRP_TXT && type != PAYLOAD_TYPE_TXT_MSG)) return;
    const auto hops = pkt.getPathHashCount();
    if (pkt.isRouteFlood() && !hops) return;
    uint8_t hash[MAX_HASH_SIZE];
    pkt.calculatePacketHash(hash);
    for (auto& tx : sentPackets) {
      if (!tx.id || memcmp(tx.hash, hash, sizeof(hash))) continue;
      // A repeated direct packet has consumed at least one hop of the original route.
      if (pkt.isRouteFlood() != (tx.route == OUT_PATH_UNKNOWN) ||
          (pkt.isRouteDirect() && hops >= (tx.route & 63))) return;
      auto& obs = tx.recent[tx.count++ % 4];
      obs.time = now;
      obs.snr = pkt._snr;
      obs.width = pkt.isRouteFlood() ? pkt.getPathHashSize() : 0;
      obs.hops = obs.width ? hops : (tx.route & 63) - hops;
      if (obs.width) memcpy(obs.relay, pkt.path + (hops - 1) * obs.width, obs.width);
      ++revision;
      return;
    }
  }

  void readHeard(uint32_t since, JsonDocument& out) const {
    out["heardRevision"] = revision;
    if (since == revision) return;
    JsonArray updates = out["heard"].to<JsonArray>();
    for (const auto& tx : sentPackets) {
      if (!tx.id || !tx.count) continue;
      auto item = updates.add<JsonObject>();
      char hash[MAX_HASH_SIZE * 2 + 1];
      mesh::Utils::toHex(hash, tx.hash, MAX_HASH_SIZE);
      item["hash"] = hash;
      item["id"] = tx.id;
      item["count"] = tx.count;
      JsonArray details = item["recent"].to<JsonArray>();
      for (uint32_t i = tx.count > 4 ? tx.count - 4 : 0; i < tx.count; ++i) {
        const auto& obs = tx.recent[i % 4];
        auto detail = details.add<JsonObject>();
        detail["time"] = obs.time;
        detail["hops"] = obs.hops;
        detail["snr"] = obs.snr / 4.0f;
        if (obs.width) {
          char relay[7];
          mesh::Utils::toHex(relay, obs.relay, obs.width);
          detail["relay"] = relay;
        }
      }
    }
  }

  // Groups use a fingerprint so renaming or reusing a slot cannot mix conversations.
  static constexpr size_t groupIdSize = 8;
  static void groupId(uint8_t* id, const mesh::GroupChannel& channel) {
    mesh::Utils::sha256(id, groupIdSize, channel.secret, sizeof(channel.secret));
  }
  static void threadId(char* dest, bool direct, const uint8_t* id) {
    dest[0] = direct ? 'd' : 'c';
    mesh::Utils::toHex(dest + 1, id, direct ? PUB_KEY_SIZE : groupIdSize);
  }
  static void channelThread(char* dest, const mesh::GroupChannel& channel) {
    uint8_t id[groupIdSize];
    groupId(id, channel);
    threadId(dest, false, id);
  }

  Entry& append(uint32_t time, const char* source, const char* text, bool sent, size_t length) {
    Entry& e = entries[latest++ % capacity];
    e.time = time;
    e.sent = sent;
    e.hops = -2;
    snprintf(e.source, sizeof(e.source), "%.*s", int(sizeof(e.source) - 1), source);
    snprintf(e.text, sizeof(e.text), "%.*s", int(length), text);
    return e;
  }
  Entry& addDirect(uint32_t time, const ContactInfo& peer, const char* text, bool sent = false) {
    Entry& e = append(time, peer.name, text, sent, MAX_TEXT_LEN);
    e.direct = true;
    memcpy(e.peer, peer.id.pub_key, PUB_KEY_SIZE);
    return e;
  }
  Entry& addChannel(uint32_t time, const ChannelDetails& channel, const char* text, bool sent = false, size_t length = MAX_TEXT_LEN) {
    Entry& e = append(time, channel.name, text, sent, length);
    e.direct = false;
    groupId(e.peer, channel.channel);
    return e;
  }

  void read(uint32_t since, JsonDocument& out) const {
    JsonArray list = out["messages"].to<JsonArray>();
    uint32_t start = latest > capacity ? latest - capacity : 0;
    if (since > start && since <= latest) start = since;
    for (uint32_t i = start; i < latest; ++i) {
      const Entry& e = entries[i % capacity];
      JsonObject row = list.add<JsonObject>();
      char thread[2 + PUB_KEY_SIZE * 2];
      threadId(thread, e.direct, e.peer);
      row["thread"] = thread;
      row["time"] = e.time;
      row["source"] = static_cast<const char*>(e.source);
      row["text"] = static_cast<const char*>(e.text);
      row["sent"] = e.sent;
      if (e.sent) {
        char hash[MAX_HASH_SIZE * 2 + 1];
        mesh::Utils::toHex(hash, e.hash, MAX_HASH_SIZE);
        row["hash"] = hash;
      } else row["hops"] = e.hops;
    }
    out["cursor"] = latest;
  }
};
namespace nodeweb { extern WebMessages messages; }
