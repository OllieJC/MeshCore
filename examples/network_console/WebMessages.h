#pragma once
#include <ArduinoJson.h>

// A small independent window. Opening a browser must never drain the app inbox.
struct WebMessages {
  struct Entry {
    uint32_t time;
    char source[32], text[MAX_TEXT_LEN + 1];
    uint8_t peer[PUB_KEY_SIZE];
    bool direct, sent;
  };
  static constexpr unsigned capacity = 8;
  Entry entries[capacity] = {};
  uint32_t latest = 0;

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
    snprintf(e.source, sizeof(e.source), "%.*s", int(sizeof(e.source) - 1), source);
    snprintf(e.text, sizeof(e.text), "%.*s", int(length), text);
    return e;
  }
  void addDirect(uint32_t time, const ContactInfo& peer, const char* text, bool sent = false) {
    Entry& e = append(time, peer.name, text, sent, MAX_TEXT_LEN);
    e.direct = true;
    memcpy(e.peer, peer.id.pub_key, PUB_KEY_SIZE);
  }
  void addChannel(uint32_t time, const ChannelDetails& channel, const char* text, bool sent = false, size_t length = MAX_TEXT_LEN) {
    Entry& e = append(time, channel.name, text, sent, length);
    e.direct = false;
    groupId(e.peer, channel.channel);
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
    }
    out["cursor"] = latest;
  }
};
namespace nodeweb { extern WebMessages messages; }
