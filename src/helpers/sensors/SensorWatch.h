#pragma once

#include <Mesh.h>
#include <helpers/KeyValueStore.h>
#include <helpers/TxtDataHelpers.h>
#include <stdio.h>
#include <string.h>

class SensorWatch {
public:
  // A default fills slot 1 only when the store has no entry for it.
  void begin(KeyValueStore& settings, const char* default_rule = nullptr);
  bool handleCommand(const char* command, char* reply);
  // Append to existing candidates, returning the total number of distinct keys.
  int searchChannels(const uint8_t* hash, mesh::GroupChannel out[], int limit, int filled = 0) const;

  // formatReply(request, body, capacity) writes just the reply body, with snprintf
  // return semantics. An empty, declined or oversized reply sends no packet.
  template<class Node, class FormatReply>
  bool onGroupData(Node& node, const mesh::Packet& packet, uint8_t type,
                   const mesh::GroupChannel& channel, const uint8_t* data, size_t len,
                   FormatReply formatReply) const {
    char request[MAX_PACKET_PAYLOAD];
    if (!matchRequest(type, channel, data, len, request)) return false;

    uint8_t payload[5 + MAX_TEXT_LEN + 1] = {};
    char* text = reinterpret_cast<char*>(payload + 5);
    const int prefix = snprintf(text, MAX_TEXT_LEN + 1, "%s: ", node.getNodeName());
    if (prefix < 0 || prefix >= MAX_TEXT_LEN) return false;
    const size_t capacity = MAX_TEXT_LEN + 1 - prefix;
    const int body_len = formatReply(request, text + prefix, capacity);
    if (body_len <= 0 || static_cast<size_t>(body_len) >= capacity) return false;

    const uint32_t timestamp = node.getRTCClock()->getCurrentTimeUnique();
    memcpy(payload, &timestamp, sizeof(timestamp));
    payload[4] = TXT_TYPE_PLAIN << 2;
    auto* reply = node.createGroupDatagram(PAYLOAD_TYPE_GRP_TXT, channel, payload, 5 + prefix + body_len);
    if (!reply) return false;
    node.sendFloodReply(reply, 300, packet.getPathHashSize());
    return true;
  }

private:
  static constexpr int MaxRules = 8;
  struct Rule {
    char spec[128] = {};  // Canonical CLI argument, also the persisted value.
    uint8_t patterns_at = 0;
    mesh::GroupChannel channel{};

    const char* parse(char* args);
  };

  Rule rules[MaxRules];
  KeyValueStore* settings = nullptr;
  bool enabled = false;

  bool matchRequest(uint8_t type, const mesh::GroupChannel& channel, const uint8_t* data,
                    size_t len, char (&text)[MAX_PACKET_PAYLOAD]) const;
  int collectChannels(const uint8_t* hash, mesh::GroupChannel out[], int limit, int filled) const;
  void add(char* args, char* reply);
  void list(int start, char* reply) const;
  void save(int slot, const Rule& rule, char* reply);
};
