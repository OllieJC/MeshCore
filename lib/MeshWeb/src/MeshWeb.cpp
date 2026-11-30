#include <helpers/WebConsoleConfig.h>
#if MESH_WEB
#include "MeshWeb.h"
#include <helpers/NetworkSetting.h>
#include <helpers/WebConsoleControl.h>
#include "HttpRequest.h"
#include "WebSession.h"
#include "WebLogin.h"
#include <Utils.h>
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
WebLogin webLogin;
NetworkSetting web("web");
uint32_t opened, nextProbe, lastAccept;
bool listening, active, otaActive;
char headers[400];
size_t headerSent, headerSize;
String payload;
const uint8_t* sending;
size_t remaining;
const WebFirmware* uploading;
const WebFirmware* rebootAfterReply;
size_t received;
uint32_t lastByte;
FirmwareTargetCheck targetCheck;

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
  if (uploading) { uploading->cancel(); uploading = nullptr; }
  client.stop();
  active = false;
  sending = nullptr;
  payload = String();
  memset(request.data, 0, sizeof(request.data));
  if (rebootAfterReply) {
    auto backend = rebootAfterReply;
    rebootAfterReply = nullptr;
    backend->reboot();
  }
}

void stopListening() {
  if (!listening) return;
#ifdef NRF52_PLATFORM
  // The W5100S library exposes its listener sockets but has no server.end().
  for (uint8_t i = 0; i < MAX_SOCK_NUM; ++i) {
    if (EthernetServer::server_port[i] != 80) continue;
    EthernetClient socket(i);
    socket.setConnectionTimeout(5);
    socket.stop();
    EthernetServer::server_port[i] = 0;
  }
#else
  server.end();
#endif
  listening = false;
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

void beginUpload(const WebFirmware* firmware, WebCredentials credentials) {
  uint8_t digest[32];
  mesh::Utils::fromHex(digest, sizeof(digest), request.digest);
  if (request.proof) {
    const uint32_t now = millis();
    if (webLogin.throttled(now)) { json("429 Too Many Requests", "Try again in 30 seconds"); return; }
    JsonDocument proof;
    char matched[16];
    if (deserializeJson(proof, request.proof.get(), DeserializationOption::NestingLimit(1)) ||
        !webLogin.verify(now, proof.as<JsonObjectConst>(), credentials, matched, digest)) {
      webLogin.deny(now);
      json("401 Unauthorized", "Incorrect credential, image checksum or expired challenge");
      return;
    }
    webLogin.allow();
  } else if (!WebSession::accepts(request.token, credentials)) { signInPrompt(credentials, false); return; }
  if (!firmware || !firmware->capacity()) { json("409 Conflict", "Firmware upload unavailable on this build"); return; }
  if (request.length > firmware->capacity()) { json("413 Content Too Large", "Image exceeds OTA capacity"); return; }
  if (request.length < 256) { json("400 Bad Request", "Expected an application .bin"); return; }
  char error[160] = "Cannot start update. Check OTA status and available storage.";
  if (!firmware->begin(request.length, digest, error)) { json("409 Conflict", error); return; }
  targetCheck.reset();
  received = 0;
  lastByte = millis();
  uploading = firmware;
}

void uploadBytes(uint8_t* bytes, size_t count) {
  if (!count) return;
  const char* error = nullptr;
  if (count > request.length - received) error = "Too much firmware data";
#ifdef ESP32
  else if (!FirmwareTargetCheck::espAppHeader(received, bytes, count)) error = "Expected an ESP32 application .bin";
#endif
  else if (!uploading->write(bytes, count)) error = "Firmware write failed or update was cancelled";
  else {
    targetCheck.feed(bytes, count, uploading->target);
    received += count;
    lastByte = millis();
    if (received != request.length) return;
    if (!targetCheck.matched()) error = "Firmware build target does not match this device";
    else if (!uploading->finish()) error = "Firmware checksum, image or boot selection failed";
  }
  if (error) uploading->cancel();
  else rebootAfterReply = uploading;
  uploading = nullptr;
  opened = millis(); // Give the response its own deadline after verification.
  if (error) json("422 Unprocessable Content", error);
  else { payload = "{\"rebooting\":true}"; json("200 OK", nullptr); }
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
  if (!credentials.epoch && (login || challenge || *request.token)) {
    json("503 Unavailable", "Waiting for the node clock. Sync its time and reload.");
    return;
  }
  if (!login && !challenge && !WebSession::accepts(request.token, credentials)) {
    signInPrompt(credentials, false);
    return;
  }
  JsonDocument in, out;
  if (deserializeJson(in, request.data, DeserializationOption::NestingLimit(3)) || !in.is<JsonObject>()) {
    json("400 Bad Request", "Expected a JSON object");
    return;
  }
  char matched[16] = {};
  if ((login || challenge) && webLogin.throttled(millis())) {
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
      webLogin.deny(millis());
      json("401 Unauthorized", "Incorrect credential or expired challenge");
      return;
    }
  } else if (!strcmp(request.path, "/api/logout")) {
    signInPrompt(credentials, true);
    return;
  }
  const char* error = api(login ? "/api/state" : request.path, in.as<JsonObjectConst>(), out);
  if (error) { json("400 Bad Request", error); return; }
  if (out.overflowed() || !payload.reserve(measureJson(out) + 1)) {
    json("503 Unavailable", "Insufficient memory"); return;
  }
  serializeJson(out, payload);
  char cookie[WebSession::tokenLength + 90] = {};
  if (login) {
    WebSession::Token token;
    if (!WebSession::issue(token, credentials, matched)) {
      json("503 Unavailable", "Session signing unavailable");
      return;
    }
    webLogin.allow();
    snprintf(cookie, sizeof(cookie), "Set-Cookie: mesh_session=%s; Path=/api; HttpOnly; SameSite=Strict; Max-Age=%lu\r\n",
             token, (unsigned long)WebSession::lifetime);
  }
  json("200 OK", nullptr, cookie);
}
}

bool meshWebUpdating() { return uploading || rebootAfterReply; }

void meshWebLoadPreferences(KeyValueStore* prefs) { web.load(prefs); }

bool meshWebCommand(const char* command, char* reply) {
  if (!strcmp(command, "web")) {
    const char* state = !web.enabled ? "off" : otaActive ? "on, port 80 reserved for OTA" :
                        listening ? "on, listening on port 80" : "on, waiting for network or listener";
    sprintf(reply, "Web console included, %s", state);
  } else if (!strncmp(command, "set web ", 8)) {
    const char* value = command + 8;
    if (strcmp(value, "on") && strcmp(value, "off")) strcpy(reply, "Usage: set web on|off");
    else if (!web.set(!strcmp(value, "on"))) strcpy(reply, "Error saving web setting");
    else {
      if (!web.enabled) stopListening();
      nextProbe = millis();
      sprintf(reply, "OK - web %s", value);
    }
  } else return false;
  return true;
}

#ifdef ESP32
void meshWebStartOTA() {
  if (uploading) closeClient();
  otaActive = true;
  stopListening();  // the accepted CLI request can still finish its reply
}
#endif

void serveMeshWeb(GetWebCredentials getCredentials, WebApi api, const WebFirmware* firmware) {
  const uint32_t now = millis();
  if (!web.enabled || otaActive) {
    if (!active) return;
    if (!sending) { closeClient(); return; }
  } else if (int32_t(now - nextProbe) >= 0) {
    nextProbe = now + 500;
    if (!networkReady()) {
      stopListening();
      if (active) closeClient();
      return;
    }
    if (!listening) {
      server.begin();
      listening = bool(server);
      if (!listening) {
#ifndef NRF52_PLATFORM
        server.end();
#endif
        return;
      }
    }
  }
  if (!active) {
    if (!listening) return;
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
  if (!client.connected() || (uploading ? now - lastByte >= 15000 || now - opened >= 600000 : now - opened >= 5000)) { closeClient(); return; }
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
  if (n <= 0) return;
  if (uploading) { uploadBytes(buf, n); return; }
  for (int i = 0; i < n; ++i) {
    auto result = request.feed(buf[i]);
    if (result == HttpRequest::Upload) {
      beginUpload(firmware, getCredentials());
      if (uploading) uploadBytes(buf + i + 1, n - i - 1);
      break;
    }
    if (result == HttpRequest::Ready) { dispatch(getCredentials, api); break; }
    if (result == HttpRequest::Invalid) { json("400 Bad Request", "Invalid request"); break; }
  }
}
#endif
