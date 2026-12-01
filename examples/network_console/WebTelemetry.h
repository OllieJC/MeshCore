#pragma once
#include <ArduinoJson.h>
#include <CayenneLPP.h>
#include <helpers/BaseChatMesh.h>

namespace nodeweb {
// One in-flight web request. Bluetooth uses its own tags and response handling.
class WebTelemetry : private CayenneLPP {
  enum { Idle, Waiting, Ready, Collected } state = Idle;
  uint8_t peer[PUB_KEY_SIZE] = {}, length = 0;
  uint8_t packetBytes[MAX_TRANS_UNIT], packetLength = 0;
  uint32_t tag = 0, deadline = 0;

  bool live() const { return state != Idle && int32_t(deadline - millis()) > 0; }

  void writeReply(JsonDocument& out) {
    char hex[2 * MAX_TRANS_UNIT + 1];
    mesh::Utils::toHex(hex, packetBytes, packetLength);
    out["packet"] = hex;
    JsonArray rows = out["sensors"].to<JsonArray>();
    auto* bytes = getBuffer();
    unsigned end = length, pos = 0;
    // Zero padding is outside the final record. Its value may also end in zeros.
    while (end && !bytes[end - 1]) --end;
    while (pos < end && pos + 2 <= length) {
      const uint8_t* data = bytes + pos + 2;
      const uint8_t type = bytes[pos + 1];
      // This fork-specific record carries three big-endian uint16s. Keep its values generic.
      constexpr uint8_t sensorExtension = 0xe4;
      const unsigned width = type == sensorExtension ? 6 : getTypeSize(type);
      if (!width || pos + 2 + width > length) break;
      if (type == sensorExtension) {
        JsonObject row = rows.add<JsonObject>();
        row["channel"] = bytes[pos];
        row["type"] = type;
        row["name"] = "generic";
        JsonArray values = row["value"].to<JsonArray>();
        for (unsigned i = 0; i < width; i += 2) values.add((uint16_t(data[i]) << 8) | data[i + 1]);
      } else if (!decode(bytes + pos, 2 + width, rows)) break;
      pos += 2 + width;
    }
    // LPP has no record length for an unknown type, so resume only on a fresh reply.
    if (pos < end) {
      mesh::Utils::toHex(hex, bytes + pos, length - pos);
      out["undecoded"] = hex;
    }
  }

public:
  WebTelemetry() : CayenneLPP(MAX_PACKET_PAYLOAD) {}

  template<class Mesh>
  const char* request(Mesh& mesh, const ContactInfo& contact, JsonObjectConst in, JsonDocument& out) {
    const bool samePeer = !memcmp(peer, contact.id.pub_key, sizeof(peer));
    if (!in["tag"].isNull()) {
      if (!in["tag"].is<uint32_t>() || in["tag"] != tag || !samePeer) return "Telemetry request no longer available";
      if (!live()) return "Telemetry request timed out";
      if (state != Waiting) {
        state = Collected;
        writeReply(out);
        return nullptr;
      }
    } else if (live() && state != Collected) {
      if (!samePeer) return "Another telemetry request is in progress";
    } else {
      uint32_t nextTag, timeout;
      if (!getBuffer() || !mesh.requestWebTelemetry(contact, nextTag, timeout)) return "Could not queue telemetry request";
      memcpy(peer, contact.id.pub_key, sizeof(peer));
      tag = nextTag;
      deadline = millis() + timeout;
      state = Waiting;
    }
    out["tag"] = tag;
    return nullptr;
  }

  bool receive(const ContactInfo& from, uint32_t receivedTag, const mesh::Packet& packet, const uint8_t* data, uint8_t size) {
    if (!live() || tag != receivedTag || memcmp(peer, from.id.pub_key, sizeof(peer))) return false;
    if (state == Waiting) {
      packetLength = packet.writeTo(packetBytes);
      length = size <= MAX_PACKET_PAYLOAD ? size : 0;
      memcpy(getBuffer(), data, length);
      state = Ready;
      deadline = millis() + 30000;  // Allow time for the browser to collect the reply.
    }
    return true;
  }
};

extern WebTelemetry webTelemetry;
}
