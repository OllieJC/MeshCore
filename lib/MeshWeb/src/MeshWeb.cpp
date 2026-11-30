#include <helpers/WebConsoleConfig.h>
#if MESH_WEB
#include "MeshWeb.h"
#include "HttpRequest.h"
#include "WebSession.h"
#include "WebLogin.h"
#include "ConsolePage.h"
#include <Arduino.h>
#if defined(NRF52_PLATFORM)
  #include <RAK13800_W5100S.h>
  #include <Adafruit_nRFCrypto.h>
  static EthernetServer server(80);
  static EthernetClient client;
#else
  #include <WiFi.h>
  #ifdef ESP32
    #include <lwip/sockets.h>
  #endif
  static WiFiServer server(80);
  static WiFiClient client;
  #if defined(ETHERNET_USE_ESP32_EMAC)
    #include <ETH.h>
  #elif defined(ETHERNET_USE_CH390)
    #include <ESP32_CH390.h>
  #endif
  #ifdef RP2040_PLATFORM
    #include <pico/rand.h>
  #endif
#endif

namespace {
HttpRequest request;
WebSession session;
WebLogin webLogin;
uint32_t opened, nextProbe, lastAccept;
bool listening, active, otaActive;
char headers[400];
size_t headerSent, headerSize;
String payload;
const uint8_t* sending;
size_t remaining;

bool randomBytes(uint8_t* bytes, size_t size) {
#ifdef NRF52_PLATFORM
  return nRFCrypto.Random.generate(bytes, size);
#elif defined(RP2040_PLATFORM)
  while (size) {
    rng_128_t random;
    get_rand_128(&random);
    size_t n = size < sizeof(random) ? size : sizeof(random);
    memcpy(bytes, &random, n);
    bytes += n; size -= n;
  }
#else
  esp_fill_random(bytes, size);
#endif
  return true;
}

const char* newSession(const char* key) {
  uint8_t bytes[16];
  return randomBytes(bytes, sizeof(bytes)) ? session.create(bytes, millis(), key) : nullptr;
}

bool networkReady() {
#if defined(NRF52_PLATFORM)
  return Ethernet.localIP() != IPAddress() && Ethernet.linkStatus() != LinkOFF;
#elif defined(ETHERNET_USE_ESP32_EMAC)
  return (ETH.linkUp() && ETH.localIP() != IPAddress()) || WiFi.status() == WL_CONNECTED;
#elif defined(ETHERNET_USE_CH390)
  return CH390.localIP() != IPAddress() || WiFi.status() == WL_CONNECTED;
#else
  return WiFi.status() == WL_CONNECTED;
#endif
}

void closeClient() {
  client.stop();
  active = false;
  sending = nullptr;
  payload = String();
  memset(request.data, 0, sizeof(request.data));
}

void respond(const char* status, const char* content, size_t size, const char* extra = "") {
  headerSent = 0;
  headerSize = snprintf(headers, sizeof(headers),
      "HTTP/1.1 %s\r\nConnection: close\r\nCache-Control: no-store\r\n"
      "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nContent-Type: %s\r\n"
      "%sContent-Length: %u\r\n\r\n", status, content, extra, unsigned(size));
  remaining = size;
}

void json(const char* status, const char* error, const char* extra = "") {
  if (error) {
    JsonDocument doc;
    doc["error"] = error;
    payload = "";
    serializeJson(doc, payload);
  }
  respond(status, "application/json", payload.length(), extra);
  sending = (const uint8_t*)payload.c_str();
}

void signInPrompt(const WebCredentials& credentials, bool loggedOut) {
  JsonDocument out;
  credentials.describeLogin(out);
  if (!loggedOut) out["error"] = "Sign in to continue";
  payload = "";
  serializeJson(out, payload);
  json(loggedOut ? "200 OK" : "401 Unauthorized", nullptr,
       loggedOut ? "Set-Cookie: mesh_session=; Path=/api; HttpOnly; SameSite=Strict; Max-Age=0\r\n" : "");
}

void dispatch(GetWebCredentials getCredentials, WebApi api) {
  if (!request.post && !strcmp(request.path, "/")) {
    respond("200 OK", "text/html; charset=utf-8", sizeof(consolePage), "Content-Encoding: gzip\r\n");
    sending = consolePage;
    return;
  }
  if (!request.post || strncmp(request.path, "/api", 4) ||
      (request.path[4] && request.path[4] != '/')) {
    json("404 Not Found", "Unknown endpoint");
    return;
  }
  const bool login = !strcmp(request.path, "/api/login");
  const bool challenge = !strcmp(request.path, "/api/challenge");
  const WebCredentials credentials = getCredentials();
  if (!login && session.accepts(request.token) && !credentials.matches(session.loginKey())) session.clear();
  if (!login && !challenge && !session.accepts(request.token)) {
    signInPrompt(credentials, false);
    return;
  }
  JsonDocument in, out;
  if (deserializeJson(in, request.data, DeserializationOption::NestingLimit(3)) || !in.is<JsonObject>()) {
    json("400 Bad Request", "Expected a JSON object");
    return;
  }
  char matched[16] = {};
  if ((login || challenge) && session.throttled(millis())) {
    json("429 Too Many Requests", "Try again in 30 seconds");
    return;
  }
  if (challenge) {
    if (!webLogin.issue(millis(), randomBytes, out)) {
      json("503 Unavailable", "Login challenge unavailable");
      return;
    }
    serializeJson(out, payload);
    json("200 OK", nullptr);
    return;
  }
  if (login) {
    if (!webLogin.verify(millis(), in.as<JsonObjectConst>(), credentials, matched)) {
      session.deny(millis());
      json("401 Unauthorized", "Incorrect credential or expired challenge");
      return;
    }
  } else if (!strcmp(request.path, "/api/logout")) {
    session.clear();
    signInPrompt(credentials, true);
    return;
  }
  const char* error = api(login ? "/api/state" : request.path, in.as<JsonObjectConst>(), out);
  if (error) { json("400 Bad Request", error); return; }
  if (out.overflowed() || !payload.reserve(measureJson(out) + 1)) {
    json("503 Unavailable", "Insufficient memory"); return;
  }
  serializeJson(out, payload);
  char cookie[112] = {};
  if (login) {
    const char* token = newSession(matched);
    if (!token) { json("503 Unavailable", "Random source unavailable"); return; }
    snprintf(cookie, sizeof(cookie), "Set-Cookie: mesh_session=%s; Path=/api; HttpOnly; SameSite=Strict; Max-Age=3600\r\n", token);
  }
  json("200 OK", nullptr, cookie);
}
}

#ifdef ESP32
void meshWebStartOTA() {
  otaActive = true;
  if (listening) server.end();  // the accepted CLI request can still finish its reply
}
#endif

void serveMeshWeb(GetWebCredentials getCredentials, WebApi api) {
  const uint32_t now = millis();
  session.expire(now);
  webLogin.expire(now);
  if (otaActive && !active) return;
  if (!listening) {
    if (int32_t(now - nextProbe) < 0) return;
    nextProbe = now + 500;
    if (!networkReady()) return;
    server.begin();
    if (!server) {
#ifndef NRF52_PLATFORM
      server.end();
#endif
      return;
    }
    listening = true;
  }
  if (!active) {
    if (now - lastAccept < 15) return;
    lastAccept = now;
#ifdef NRF52_PLATFORM
    client = server.accept();
    client.setConnectionTimeout(5);
#else
    client = server.available();
#endif
    if (!client) return;
    if (!networkReady()) { client.stop(); return; }
    active = true;
    opened = now;
    request.reset();
  }
  if (!client.connected() || now - opened >= 5000) { closeClient(); return; }
  if (sending) {
    const bool header = headerSent < headerSize;
    const uint8_t* data = header ? (const uint8_t*)headers + headerSent : sending;
    size_t count = header ? headerSize - headerSent : remaining;
    if (count > 512) count = 512;
#ifdef ESP32
    // The Arduino write() retry loop can block the radio loop on a slow reader.
    int sent = ::send(client.fd(), data, count, MSG_DONTWAIT);
    if (sent < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) closeClient();
      return;
    }
#else
    int room = client.availableForWrite();
    if (room <= 0) return;
    size_t sent = client.write(data, count < size_t(room) ? count : size_t(room));
#endif
    if (header) headerSent += sent;
    else {
      sending += sent;
      remaining -= sent;
      if (!remaining) closeClient();
    }
    return;
  }
  uint8_t buf[256];
  int available = client.available();
  if (available <= 0) return;
  int n = client.read(buf, available > (int)sizeof(buf) ? sizeof(buf) : available);
  for (int i = 0; i < n; ++i) {
    auto result = request.feed(buf[i]);
    if (result == HttpRequest::Ready) { dispatch(getCredentials, api); break; }
    if (result == HttpRequest::Invalid) { json("400 Bad Request", "Invalid request"); break; }
  }
}
#endif
