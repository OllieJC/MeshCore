#pragma once

#include "../simple_repeater/KeyedChannel.h"
#include "WebMessages.h"

namespace nodeweb {
WebMessages messages;

const char* joinChannel(JsonObjectConst in) {
  JsonString name = in["name"].as<JsonString>();
  if (!name || !name.size() || name.size() >= sizeof(ChannelDetails::name) ||
      strlen(name.c_str()) != name.size() || !validChannelName(name.c_str())) return "Invalid channel name";
  ChannelDetails channel = {};
  const char* key = in["key"] | "";
  if (!*key && name.c_str()[0] == '#' && name.size() > 1) {
    deriveChannelKey(name.c_str(), channel.channel.secret, channel.channel.hash);
  } else {
    int length;
    if (!cliDecodePskHex(key, channel.channel.secret, 16, &length) || length != 16)
      return "Enter a 32-digit hex key or join a #channel";
  }
  int freeSlot = -1;
  ChannelDetails saved;
  for (int i = 0; the_mesh.getChannel(i, saved); ++i) {
    if (!saved.name[0]) {
      if (freeSlot < 0) freeSlot = i;
    } else if (!memcmp(channel.channel.secret, saved.channel.secret, sizeof(saved.channel.secret))) {
      return nullptr;  // Retried joins do not consume another slot.
    } else if (!strcmp(saved.name, name.c_str())) return "Channel name already in use";
  }
  strcpy(channel.name, name.c_str());
  if (!the_mesh.setChannel(freeSlot, channel)) return "No free channel slots";
  the_mesh.saveChannels();
  return nullptr;
}

const char* companionApi(const char* path, JsonObjectConst in, JsonDocument& out) {
  if (!strcmp(path, "/api/channels") || !strcmp(path, "/api/chat") || !strcmp(path, "/api/join")) {
    if (!strcmp(path, "/api/chat")) messages.read(in["since"] | 0U, out);
    if (!strcmp(path, "/api/join")) {
      if (const char* error = joinChannel(in)) return error;
    }
    JsonArray list = out["channels"].to<JsonArray>();
    ChannelDetails ch;
    for (int i = 0; the_mesh.getChannel(i, ch); ++i) {
      if (!ch.name[0]) continue;
      JsonObject item = list.add<JsonObject>();
      item["id"] = i;
      item["name"] = ch.name;
    }
  } else if (!strcmp(path, "/api/contacts")) {
    int offset = in["offset"] | 0;
    int total = the_mesh.getNumContacts();
    if (offset < 0 || offset > total) return "Invalid contact offset";
    JsonArray list = out["contacts"].to<JsonArray>();
    ContactInfo contact;
    for (; offset < total && list.size() < 16; ++offset) {
      if (!the_mesh.getContactByIdx(offset + MAX_ANON_CONTACTS, contact)) break;
      JsonObject item = list.add<JsonObject>();
      char id[PUB_KEY_SIZE * 2 + 1];
      mesh::Utils::toHex(id, contact.id.pub_key, PUB_KEY_SIZE);
      item["id"] = id;
      item["name"] = contact.name;
      item["type"] = contact.type;
      item["seen"] = contact.last_advert_timestamp;
    }
    out["next"] = offset < total ? offset : -1;
  } else if (!strcmp(path, "/api/messages") || !strcmp(path, "/api/send")) {
    if (!strcmp(path, "/api/send")) {
      ChannelDetails ch;
      int id = in["channel"] | -1;
      JsonString text = in["text"].as<JsonString>();
      const char* sender = the_mesh.getNodeName();
      if (!the_mesh.getChannel(id, ch) || !ch.name[0]) return "Unknown channel";
      if (!text || !text.size() || text.size() + strlen(sender) + 2 > MAX_TEXT_LEN ||
          text.size() != strlen(text.c_str())) return "Invalid message length";
      uint32_t now = rtc_clock.getCurrentTime();
      if (!the_mesh.sendGroupMessage(now, ch.channel, sender, text.c_str(), text.size())) return "Radio queue full";
      messages.add(now, ch.name, text.c_str(), true);
    }
    messages.read(in["since"] | 0U, out);
  } else return "Unknown endpoint";
  return nullptr;
}
}
