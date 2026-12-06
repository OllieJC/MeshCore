#pragma once

#include "../simple_repeater/KeyedChannel.h"
#include "WebMessages.h"
#include "WebTelemetry.h"
#include "ContactFilter.h"

namespace nodeweb {
WebMessages messages;
WebTelemetry webTelemetry;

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

void writeContact(JsonObject item, const ContactInfo& contact) {
  char id[PUB_KEY_SIZE * 2 + 1];
  mesh::Utils::toHex(id, contact.id.pub_key, PUB_KEY_SIZE);
  item["id"] = id;
  item["name"] = JsonString(contact.name, strnlen(contact.name, sizeof(contact.name)));
  item["type"] = contact.type;
  item["seen"] = contact.last_advert_timestamp;
  item["favourite"] = contact.isFav();
  if (ContactFilter::located(contact.gps_lat, contact.gps_lon)) {
    item["lat"] = contact.gps_lat / 1000000.0;
    item["lon"] = contact.gps_lon / 1000000.0;
  }
}

void writeContactCard(JsonDocument& out, const ContactInfo& contact) {
  JsonObject item = out["contact"].to<JsonObject>();
  writeContact(item, contact);
  item["updated"] = contact.lastmod;
  item["flags"] = contact.flags;
  if (contact.type == ADV_TYPE_ROOM && contact.sync_since) item["roomMessage"] = contact.sync_since;
  if (mesh::Packet::isValidPathLen(contact.out_path_len)) {
    const unsigned hops = contact.out_path_len & 63, width = (contact.out_path_len >> 6) + 1;
    char path[2 * MAX_PATH_SIZE + 1];
    mesh::Utils::toHex(path, contact.out_path, hops * width);
    item["hops"] = hops;
    item["path"] = path;
  }
}

const char* contactCardApi(JsonObjectConst in, JsonDocument& out) {
  const JsonString id = in["id"].as<JsonString>();
  const JsonString name = in["name"].as<JsonString>();
  const bool change = !in["action"].isNull();
  out["contact"] = nullptr;
  if (!in["id"].isNull()) {
    uint8_t key[PUB_KEY_SIZE];
    if (!in["name"].isNull() || !id || id.size() != sizeof(key)*2 ||
        cliDecodeHex(id.c_str(), id.size(), key, sizeof(key)) != sizeof(key)) return "Invalid contact key";
    ContactInfo* contact = the_mesh.lookupContactByPubKey(key, sizeof(key));
    if (!contact || contact->type == ADV_TYPE_NONE) return change ? "Contact is no longer stored" : nullptr;
    if (in["action"] == "telemetry") return webTelemetry.request(the_mesh, *contact, in, out);
    if (change) {
      if (in["action"] == "delete") {
        if (!the_mesh.deleteContactByKey(key)) return "Could not delete contact";
        out["total"] = the_mesh.getNumContacts();
        return nullptr;
      }
      if (in["action"] != "favourite" || !in["favourite"].is<bool>()) return "Invalid contact action";
      if (!the_mesh.setContactFavourite(*contact, in["favourite"].as<bool>())) return "Could not save favourite";
    }
    writeContactCard(out, *contact);
    return nullptr;
  }
  // A channel message carries a display name. Only a unique exact match identifies a candidate.
  if (change || !name || !name.size() || name.size() >= sizeof(ContactInfo::name) ||
      name.size() != strlen(name.c_str())) return "Expected a contact key or name";
  ContactInfo entry;
  for (int i = 0; i < the_mesh.getNumContacts(); ++i) {
    if (!the_mesh.getContactByIdx(MAX_ANON_CONTACTS+i, entry)) return "Contact table changed";
    if (strncmp(entry.name, name.c_str(), sizeof(entry.name))) continue;
    if (!out["contact"].isNull()) {
      out["contact"] = nullptr;
      out["ambiguous"] = true;
      break;
    }
    writeContactCard(out, entry);
  }
  return nullptr;
}

void readMessages(JsonObjectConst in, JsonDocument& out) {
  const uint32_t boot = webBootId();
  out["bootId"] = boot;
  bool sameBoot = in["bootId"] == boot;
  messages.read((in["bootId"] | boot) == boot ? (in["since"] | 0U) : 0, out);
  messages.readHeard(sameBoot ? (in["heardRevision"] | 0U) : 0, out);
}

const char* companionApi(const char* path, JsonObjectConst in, JsonDocument& out) {
  if (!strcmp(path, "/api/channels") || !strcmp(path, "/api/chat") || !strcmp(path, "/api/join")) {
    if (!strcmp(path, "/api/chat")) readMessages(in, out);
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
      char thread[2 + WebMessages::groupIdSize * 2];
      WebMessages::channelThread(thread, ch.channel);
      item["thread"] = thread;
    }
  } else if (!strcmp(path, "/api/contact")) {
    return contactCardApi(in, out);
  } else if (!strcmp(path, "/api/contacts")) {
    if ((!in["type"].isNull() && (!in["type"].is<unsigned>() || in["type"].as<unsigned>() > ADV_TYPE_SENSOR)) ||
        (!in["favourite"].isNull() && !in["favourite"].is<bool>()) ||
        (!in["gps"].isNull() && !in["gps"].is<bool>()) ||
        (!in["offset"].isNull() && !in["offset"].is<int>())) return "Invalid contact filter";
    const bool favouritesOnly = in["favourite"] | false;
    ContactFilter filter{in["type"] | -1, in["gps"] | false};
    int offset = in["offset"] | 0;
    int total = the_mesh.getNumContacts();
    if (offset < 0 || offset > total) return "Invalid contact offset";
    JsonArray list = out["contacts"].to<JsonArray>();
    ContactInfo contact;
    for (; offset < total && list.size() < 16; ++offset) {
      if (!the_mesh.getContactByIdx(offset + MAX_ANON_CONTACTS, contact)) return "Contact table changed";
      const bool located = ContactFilter::located(contact.gps_lat, contact.gps_lon);
      if (!filter.matches(contact.type, located) || (favouritesOnly && !contact.isFav())) continue;
      JsonObject item = list.add<JsonObject>();
      writeContact(item, contact);
    }
    out["total"] = total;
    out["next"] = offset < total ? offset : -1;
  } else if (!strcmp(path, "/api/messages") || !strcmp(path, "/api/send")) {
    if (!strcmp(path, "/api/send")) {
      JsonString text = in["text"].as<JsonString>();
      if (!text || !text.size() || text.size() > MAX_TEXT_LEN || text.size() != strlen(text.c_str())) return "Invalid message length";
      ChatPacketHash hash;
      hash.verify = !in["resend"].isNull();
      if (hash.verify) {
        JsonString hex = in["resend"].as<JsonString>();
        if (!hex || hex.size() != 2 * MAX_HASH_SIZE || !in["time"].is<uint32_t>() ||
            cliDecodeHex(hex.c_str(), hex.size(), hash.bytes, sizeof(hash.bytes)) != MAX_HASH_SIZE)
          return "Invalid resend";
      }
      const char* failure = hash.verify ? "Original packet could not be recreated or queued" : "Radio queue full";
      const uint32_t now = hash.verify ? in["time"].as<uint32_t>() : rtc_clock.getCurrentTimeUnique();
      if (!in["peer"].isNull()) {
        uint8_t pub[PUB_KEY_SIZE];
        JsonString peer = in["peer"].as<JsonString>();
        if (!in["channel"].isNull() || !peer || peer.size() != sizeof(pub) * 2 ||
            cliDecodeHex(peer.c_str(), peer.size(), pub, sizeof(pub)) != sizeof(pub)) return "Invalid contact";
        auto* contact = the_mesh.lookupContactByPubKey(pub, sizeof(pub));
        if (!contact) return "Contact is no longer stored";
        uint32_t ack, timeout;
        if (the_mesh.sendMessage(*contact, now, 0, text.c_str(), ack, timeout, &hash) == MSG_SEND_FAILED) return failure;
        if (hash.verify) messages.track(hash, contact->out_path_len);
        else messages.sent(messages.addDirect(now, *contact, text.c_str(), true), hash, contact->out_path_len);
      } else {
        ChannelDetails ch;
        const char* sender = the_mesh.getNodeName();
        if (!the_mesh.getChannel(in["channel"] | -1, ch) || !ch.name[0]) return "Unknown channel";
        if (!in["thread"].isNull()) {
          char thread[2 + WebMessages::groupIdSize * 2];
          WebMessages::channelThread(thread, ch.channel);
          if (strcmp(in["thread"] | "", thread)) return "Channel changed. Reopen Chat";
        }
        if (text.size() + strlen(sender) + 2 > MAX_TEXT_LEN) return "Invalid message length";
        if (!the_mesh.sendGroupMessage(now, ch.channel, sender, text.c_str(), text.size(), &hash)) return failure;
        if (hash.verify) messages.track(hash, OUT_PATH_UNKNOWN);
        else messages.sent(messages.addChannel(now, ch, text.c_str(), true), hash);
      }
    }
    readMessages(in, out);
  } else return "Unknown endpoint";
  return nullptr;
}
}
