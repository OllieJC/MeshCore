#pragma once

namespace nodeweb {
const char* packetLogApi(JsonObjectConst in, JsonDocument& out) {
  auto& logs = the_mesh.logHistory();
  if (in["level"].is<const char*>() && in.size() == 1) {
    if (const char* error = the_mesh.setPacketLogLevel(in["level"])) return error;
    out["level"] = the_mesh.packetLogLevel();
    return nullptr;
  }
  if (in.size() == 0) {
    out["level"] = the_mesh.packetLogLevel();
    out["mode"] = logs.always() ? "always" : "adhoc";
    out["errors"] = logs.failedWrites();
    out["active"] = the_mesh.loggingActive();
    JsonArray files = out["files"].to<JsonArray>();
    auto list = [&](uint32_t id) {
      uint32_t bytes;
      size_t ignored;
      if (logs.read(id, 0, nullptr, 0, bytes, ignored)) {
        JsonObject entry = files.add<JsonObject>();
        entry["id"] = id;
        entry["size"] = bytes;
      }
    };
    uint32_t id = logs.newest();
    for (unsigned n = 0; n < LOG_ALWAYS_FILECOUNT && id; ++n) list(id--);
    list(0); // Legacy and ad-hoc capture.
    return nullptr;
  }
  if (!in["id"].is<uint32_t>() || !in["offset"].is<uint32_t>()) return "Invalid packet log selection";
  char buf[769];
  uint32_t size;
  size_t n;
  if (!logs.read(in["id"], in["offset"], buf, sizeof(buf)-1, size, n)) return "Log has changed. Refresh the file list.";
  buf[n] = 0;
  out["text"] = buf;
  out["size"] = size;
  out["count"] = n;
  return nullptr;
}
}
