#pragma once
#include <ArduinoJson.h>

// A small independent window. Opening a browser must never drain the app inbox.
struct WebMessages {
  struct Entry {
    uint32_t time;
    char source[32], text[MAX_TEXT_LEN + 1];
    bool sent;
  };
  static constexpr unsigned capacity = 8;
  Entry entries[capacity] = {};
  uint32_t latest = 0;

  void add(uint32_t time, const char* source, const char* text, bool sent = false, size_t length = MAX_TEXT_LEN) {
    Entry& e = entries[latest++ % capacity];
    e.time = time;
    e.sent = sent;
    snprintf(e.source, sizeof(e.source), "%s", source);
    snprintf(e.text, sizeof(e.text), "%.*s", int(length), text);
  }

  void read(uint32_t since, JsonDocument& out) const {
    JsonArray list = out["messages"].to<JsonArray>();
    uint32_t start = latest > capacity ? latest - capacity : 0;
    if (since > start && since <= latest) start = since;
    for (uint32_t i = start; i < latest; ++i) {
      const Entry& e = entries[i % capacity];
      JsonObject row = list.add<JsonObject>();
      row["time"] = e.time;
      row["source"] = static_cast<const char*>(e.source);
      row["text"] = static_cast<const char*>(e.text);
      row["sent"] = e.sent;
    }
    out["cursor"] = latest;
  }
};
namespace nodeweb { extern WebMessages messages; }
