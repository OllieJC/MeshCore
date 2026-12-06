#pragma once
#include <helpers/WebConsoleConfig.h>

#if MESH_WEB
#include <MeshWeb.h>
#include "../simple_repeater/BuildEpoch.h"
#include <helpers/CLIOutput.h>
#include <helpers/ethernet/EthernetCLIInput.h>
namespace nodeweb {
inline uint32_t webBootId() {
#ifdef ESP32
  static const uint32_t id = esp_random();
#elif defined(RP2040_PLATFORM)
  static const uint32_t id = rp2040.hwrand32();
#else
  static const uint32_t id = random(1, 0x7fffffff);
#endif
  return id;
}
}

#ifdef WEB_COMPANION
  #include "CompanionConsole.h"
#endif

#include "FirmwareConsole.h"
#include "StorageInfo.h"
#if LOG_ALWAYS && defined(WEB_REPEATER)
#include "PacketLogConsole.h"
#endif
#if MESH_HAS_WIFI_STATION
#include "WifiConsole.h"
#endif

namespace nodeweb {
WebCredentials credentials() {
  const char* password = the_mesh.getNodePrefs()->password;
  uint32_t pin = 0;
#if defined(WEB_COMPANION) && defined(BLE_PIN_CODE)
  pin = the_mesh.getBLEPin();
#endif
#ifdef WEB_REQUIRE_CONFIGURED_PASSWORD
  if (!EthernetCLIInput::passwordConfigured(password)) password = nullptr;
#endif
  const uint32_t now = rtc_clock.getCurrentTime();
  return {password, pin, now >= meshclock::buildEpoch() ? now : 0, [](uint8_t (&secret)[64]) {
    static_assert(sizeof(secret) == PRV_KEY_SIZE, "Expected the node private key");
    return the_mesh.self_id.writeTo(secret, sizeof(secret)) == sizeof(secret);
  }};
}

void command(const char* line, char* reply) {
  // The local CLI mutates some commands and may look ahead a few bytes.
  char input[164] = {};
  strcpy(input, line);
  reply[0] = 0;
#ifdef WEB_COMPANION
  if (!the_mesh.handleCommand(input, 0, reply, true)) strcat(reply, "Unknown command");
#elif defined(WEB_SENSOR)
  the_mesh.handleCommand(nullptr, 0, input, reply);
#else
  the_mesh.handleCommand(0, input, reply);
#endif
}

void snapshot(JsonDocument& out) {
  const auto prefs = the_mesh.getNodePrefs();
  storageInfo(out);
  out["name"] = prefs->node_name;
  out["board"] = board.getManufacturerName();
  out["tx"] = prefs->tx_power_dbm;
#if MESH_HAS_WIFI_STATION
  out["wifiSettings"] = true;
#endif
#if defined(WEB_REPEATER)
  out["role"] = "repeater";
  out["repeat"] = !prefs->disable_fwd;
  char reply[256];
  auto stats = [&](const char* group) {
    JsonDocument doc;
    if (!deserializeJson(doc, reply)) out["stats"][group].set(doc);
  };
  the_mesh.formatStatsReply(reply);
  stats("core");
  the_mesh.formatRadioStatsReply(reply);
  stats("radio");
  the_mesh.formatPacketStatsReply(reply);
  stats("packets");
  the_mesh.formatFilterStats(reply);
  out["filter"] = reply;
#elif defined(WEB_SENSOR)
  out["role"] = "sensor";
#elif defined(WEB_COMPANION)
  out["role"] = "companion";
  char nodeId[PUB_KEY_SIZE * 2 + 1];
  mesh::Utils::toHex(nodeId, the_mesh.self_id.pub_key, PUB_KEY_SIZE);
  out["nodeId"] = nodeId;
  out["maxTx"] = MAX_LORA_TX_POWER;
#else
  out["role"] = "room server";
#endif

  CayenneLPP telemetry(MAX_PACKET_PAYLOAD - 4);
  telemetry.addVoltage(TELEM_CHANNEL_SELF, board.getBattMilliVolts() / 1000.0f);
  sensors.querySensors(0xff, telemetry);
  float temperature = board.getMCUTemperature();
  if (!isnan(temperature)) telemetry.addTemperature(TELEM_CHANNEL_SELF, temperature);
  JsonArray values = out["sensors"].to<JsonArray>();
  telemetry.decode(telemetry.getBuffer(), telemetry.getSize(), values);
}

const char* api(const char* path, JsonObjectConst in, JsonDocument& out) {
#if MESH_HAS_WIFI_STATION
  if (!strcmp(path, "/api/wifi")) return wifiSettings(in, out);
#endif
#if LOG_ALWAYS && defined(WEB_REPEATER)
  if (!strcmp(path, "/api/logs")) return packetLogApi(in, out);
#endif
#ifdef WITH_MQTT_OBSERVER
  if (!strcmp(path, "/api/observer")) {
    if (in.containsKey("commands") && !in["commands"].is<JsonArrayConst>()) return "Invalid observer settings";
    return the_mesh.observer().webSettings(in["commands"].as<JsonArrayConst>(), out);
  }
#endif
  if (!strcmp(path, "/api/advert")) {
    const char* mode = in["mode"] | "";
    bool flood = !strcmp(mode, "flood");
    if (!flood && strcmp(mode, "zerohop")) return "Choose zerohop or flood";
#ifdef WEB_COMPANION
    if (!the_mesh.advert(flood)) return "Radio queue full";
#else
    char reply[160];
    command(flood ? "advert" : "advert.zerohop", reply);
    if (strncmp(reply, "OK", 2)) return "Could not queue advert";
#endif
    out["mode"] = mode;
    return nullptr;
  }
  if (!strcmp(path, "/api/firmware")) {
    out["version"] = FIRMWARE_VERSION;
    out["built"] = FIRMWARE_BUILD_DATE;
#if defined(ESP32) || defined(RP2040_PLATFORM)
    out["bootId"] = webBootId();
#endif
    out["board"] = board.getManufacturerName();
    out["target"] = MESH_WEB_TARGET;
#if defined(ESP32) && defined(WEB_REPEATER)
    auto& ota = the_mesh.firmwareUpdater();
    out["bootCheckPending"] = ota.bootCheckPending();
    char result[112];
    if (ota.lastBootResult(result, sizeof(result))) out["lastUpdate"] = result;
#endif
    const WebFirmware* updater = firmware();
    out["capacity"] = updater ? updater->capacity() : 0;
#ifdef NRF52_PLATFORM
    out["updateHint"] = "Use USB or the board’s Bluetooth DFU updater.";
#elif defined(RP2040_PLATFORM)
    out["updateHint"] = "Use a USB UF2 update when there is insufficient staging space.";
#endif
    return nullptr;
  }
  if (!strcmp(path, "/api/state")) {
    snapshot(out);
    return nullptr;
  }
  if (!strcmp(path, "/api")) {
    JsonArrayConst lines = in["commands"].as<JsonArrayConst>();
    if (!lines.size() || lines.size() > 8) return "Expected 1 to 8 commands";
    for (JsonVariantConst line : lines) {
      JsonString str = line.as<JsonString>();
      if (!str || str.size() > 159 || strlen(str.c_str()) != str.size() ||
          strpbrk(str.c_str(), "\r\n")) return "Invalid command";
    }
    JsonArray replies = out["replies"].to<JsonArray>();
    for (const char* line : lines) {
      char reply[256];
      WebCLIOutput output;
      command(line, reply);
      if (output.clipped) output.text += "\n[output truncated]\n";
      if (output.text.length()) {
        output.text += reply;
        replies.add(output.text);
      } else replies.add(reply);
    }
    if (in["state"] == true) snapshot(out);
    return nullptr;
  }
#ifdef WEB_COMPANION
  return companionApi(path, in, out);
#else
  return "Unknown endpoint";
#endif
}
}
#endif
