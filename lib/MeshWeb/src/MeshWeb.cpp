#include <helpers/WebConsoleConfig.h>
#if MESH_WEB
#include "MeshWeb.h"
#include <helpers/NetworkSetting.h>
#include <helpers/WebConsoleControl.h>
#if defined(ENABLE_WIFI_INTERFACE) || defined(WEB_WIFI_STATION) || defined(WITH_MQTT_OBSERVER)
#include <helpers/wifi/WifiIdle.h>
#define WEB_STATION_ACTIVITY
#endif
#if MESH_WEB_TLS
#include "WebTls.h"
#include "HttpRedirect.h"
#include <memory>
constexpr uint16_t webPort = 443;
#define WEB_COOKIE_SECURITY "; Secure"
#else
constexpr uint16_t webPort = 80;
#define WEB_COOKIE_SECURITY ""
#endif
#include "HttpRequest.h"
#include "WebSession.h"
#include "WebLogin.h"
#include <Utils.h>
#include "ConsolePage.h"
#include <Arduino.h>
#if defined(NRF52_PLATFORM)
  #include <RAK13800_W5100S.h>
  static EthernetServer server(webPort);
  static EthernetClient client;
#else
  #include <WiFi.h>
  #ifdef ESP32
    #include <lwip/sockets.h>
  #endif
  static WiFiServer server(webPort);
  static WiFiClient client;
  #if defined(ETHERNET_USE_ESP32_EMAC)
    #include <ETH.h>
  #elif defined(ETHERNET_USE_CH390)
    #include <ESP32_CH390.h>
  #endif
#endif

namespace {
HttpRequest request;
static_assert(sizeof(consoleLogoPath) <= sizeof(request.path), "Logo URL exceeds the request path buffer");
WebLogin webLogin;
NetworkSetting web("web");
uint32_t opened, nextProbe, lastAccept;
bool listening, active, otaActive;
#ifdef WEB_STATION_ACTIVITY
bool wifiClient;
#endif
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

#if MESH_WEB_TLS
HttpRedirect redirect;
bool negotiating;
std::unique_ptr<uint8_t[]> importing;

void clearImport() {
  if (importing) {
    webWipe(importing.get(), request.length + 1);
    importing.reset();
  }
}
#endif

void closeClient() {
#if MESH_WEB_TLS
  clearImport();
  WebTls::close();
#endif
  if (uploading) { uploading->cancel(); uploading = nullptr; }
  client.stop();
  active = false;
  if (webLogin.active()) webLogin.clear();
  webWipe(request.passwordHash, sizeof(request.passwordHash));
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
#if MESH_WEB_TLS
  redirect.end();
#endif
#ifdef NRF52_PLATFORM
  // The W5100S library exposes its listener sockets but has no server.end().
  for (uint8_t i = 0; i < MAX_SOCK_NUM; ++i) {
    if (EthernetServer::server_port[i] != webPort) continue;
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

void respond(const char* status, const char* content, size_t size, const char* extra = "",
             const char* cache = "no-store") {
  headerSent = 0;
  headerSize = snprintf(headers, sizeof(headers),
      "HTTP/1.1 %s\r\nConnection: close\r\nCache-Control: %s\r\n"
      "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nContent-Type: %s\r\n"
      "%sContent-Length: %u\r\n\r\n", status, cache, content, extra, unsigned(size));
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
       loggedOut ? "Set-Cookie: mesh_session=; Path=/api; HttpOnly; SameSite=Strict" WEB_COOKIE_SECURITY "; Max-Age=0\r\n" : "");
}

void beginUpload(const WebFirmware* firmware) {
  uint8_t digest[32];
  mesh::Utils::fromHex(digest, sizeof(digest), request.digest);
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

#if MESH_WEB_TLS
void certificateBytes(const uint8_t* bytes, size_t count) {
  if (count > request.length - received) {
    clearImport();
    json("400 Bad Request", "Too much certificate data");
    return;
  }
  memcpy(importing.get() + received, bytes, count);
  received += count;
  if (received < request.length) return;
  importing[received] = 0;
  const char* error = WebTls::install(importing.get(), received);
  clearImport();
  opened = millis();
  payload = "{}";
  json(error ? "400 Bad Request" : "200 OK", error);
}
#endif

void dispatch(const WebCredentials& credentials, WebApi api, const WebFirmware* firmware,
              const char* matched = nullptr) {
  if (!request.post && !strcmp(request.path, "/")) {
    respond("200 OK", "text/html; charset=utf-8", sizeof(consolePage), "Content-Encoding: gzip\r\n");
    sending = consolePage;
    return;
  }
  if (!request.post && !strcmp(request.path, consoleLogoPath)) {
    respond("200 OK", "image/svg+xml", sizeof(consoleLogo), "Content-Encoding: gzip\r\n",
            "public, max-age=31536000, immutable");
    sending = consoleLogo;
    return;
  }
  if (!request.post || strncmp(request.path, "/api", 4) ||
      (request.path[4] && request.path[4] != '/')) {
    json("404 Not Found", "Unknown endpoint");
    return;
  }
  const bool login = !strcmp(request.path, "/api/login");
  const bool upload = !strcmp(request.path, "/api/firmware/upload");
  if (!credentials.epoch && (login || (!request.passwordHash[0] && *request.token))) {
    json("503 Unavailable", "Waiting for the node clock. Sync its time and reload.");
    return;
  }
  if (!matched && (login || (upload && request.passwordHash[0]))) {
    if (webLogin.throttled(millis())) { json("429 Too Many Requests", "Try again in 30 seconds"); return; }
    if (!webLogin.start(request.passwordHash, credentials)) {
      webLogin.deny(millis());
      json("401 Unauthorized", "Incorrect password hash");
    }
    return;
  }
  if (!matched && !WebSession::accepts(request.token, credentials)) {
    signInPrompt(credentials, false);
    return;
  }
#if MESH_WEB_TLS
  if (!strcmp(request.path, WebTls::endpoint)) {
    importing.reset(new (std::nothrow) uint8_t[request.length + 1]);
    if (!importing) { json("503 Unavailable", "Insufficient memory"); return; }
    received = 0;
    certificateBytes((const uint8_t*)request.data, request.used);
    return;
  }
#endif
  if (upload) {
    beginUpload(firmware);
    if (uploading && request.used) uploadBytes((uint8_t*)request.data, request.used);
    return;
  }
  JsonDocument in, out;
  if (request.length && (deserializeJson(in, request.data, DeserializationOption::NestingLimit(3)) || !in.is<JsonObject>())) {
    json("400 Bad Request", "Expected a JSON object");
    return;
  }
  if (!strcmp(request.path, "/api/logout")) {
    signInPrompt(credentials, true);
    return;
  }
  const char* error = api(login ? "/api/state" : request.path, in.as<JsonObjectConst>(), out);
  if (error) { json("400 Bad Request", error); return; }
  if (!strcmp(request.path, "/api/firmware")) credentials.describeLogin(out);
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
    snprintf(cookie, sizeof(cookie), "Set-Cookie: mesh_session=%s; Path=/api; HttpOnly; SameSite=Strict" WEB_COOKIE_SECURITY "; Max-Age=%lu\r\n",
             token, (unsigned long)WebSession::lifetime);
  }
  json("200 OK", nullptr, cookie);
}
}

bool meshWebUpdating() { return webLogin.active() || uploading || rebootAfterReply; }

void meshWebLoadPreferences(KeyValueStore* prefs) { web.load(prefs); }

bool meshWebCommand(const char* command, char* reply) {
  if (!strcmp(command, "web")) {
    if (listening && web.enabled && !otaActive) sprintf(reply, "Web console included, on, listening on port %u", webPort);
    else sprintf(reply, "Web console included, %s", !web.enabled ? "off" :
                 otaActive ? "on, port 80 reserved for OTA" : "on, waiting for network or listener");
#if MESH_WEB_TLS
  } else if (!strcmp(command, "web fingerprint")) {
    if (!WebTls::fingerprint(reply)) strcpy(reply, "Open the HTTPS console once to initialise its certificate");
#endif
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
#ifdef WEB_STATION_ACTIVITY
  if (otaActive) stationIdle().activity(now);  // The legacy OTA listener owns this connection.
#endif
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
#if MESH_WEB_TLS
    redirect.begin();
#endif
  }
#if MESH_WEB_TLS
#ifdef WEB_STATION_ACTIVITY
  if (redirect.poll(now) && redirect.localIP() == WiFi.localIP()) stationIdle().activity(now);
#else
  redirect.poll(now);
#endif
#endif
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
#ifdef WEB_STATION_ACTIVITY
    wifiClient = client.localIP() == WiFi.localIP();
#endif
#if MESH_WEB_TLS
    auto ip = client.localIP();
    const uint8_t address[] = {ip[0], ip[1], ip[2], ip[3]};
    if (!WebTls::open(client.fd(), address)) { closeClient(); return; }
    negotiating = true;
#endif
    active = true;
    opened = now;
    request.reset();
  }
#if MESH_WEB_TLS
  if (negotiating) {
    if (now - opened >= 10000) { closeClient(); return; }
    int progress = WebTls::handshake();
    if (progress < 0) { closeClient(); return; }
    if (!progress) return;
    negotiating = false;
    opened = now;
  }
#endif
  if (rebootAfterReply && sending && !remaining) {
    // Sending the HTTP body queues it in TCP. Give it time to reach the browser before resetting the radio.
    if (!client.connected() || now - lastByte >= 1500) closeClient();
    return;
  }
  if (!client.connected() || (uploading ? now - lastByte >= 15000 || now - opened >= 600000 : now - opened >= (webLogin.active() ? 30000u : 5000u))) { closeClient(); return; }
#ifdef WEB_STATION_ACTIVITY
  if (wifiClient) stationIdle().activity(now);
#endif
  if (sending) {
    const bool header = headerSent < headerSize;
    const uint8_t* data = header ? (const uint8_t*)headers + headerSent : sending;
    size_t count = header ? headerSize - headerSent : remaining;
    if (count > 512) count = 512;
#if MESH_WEB_TLS
    int sent = WebTls::write(data, count);
    if (sent < 0) { closeClient(); return; }
#elif defined(ESP32)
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
      if (!remaining) {
        if (rebootAfterReply) lastByte = now;
        else closeClient();
      }
    }
    return;
  }
  if (webLogin.active()) {
    const auto credentials = getCredentials();
    char matched[16] = {};
    switch (webLogin.step(request.passwordHash, credentials, matched)) {
      case WebLogin::Pending: return;
      case WebLogin::Denied:
        webLogin.deny(now);
        json("401 Unauthorized", "Incorrect password hash");
        break;
      case WebLogin::Accepted:
        webLogin.allow();
        dispatch(credentials, api, firmware, matched);
        break;
    }
    webWipe(matched, sizeof(matched));
    opened = now;
    return;
  }
  uint8_t buf[256];
#if MESH_WEB_TLS
  // TLS may already have plaintext buffered even when the socket has no new bytes.
  int n = WebTls::read(buf, sizeof(buf));
  if (n < 0) { closeClient(); return; }
  if (!n) return;
  if (importing) { certificateBytes(buf, n); webWipe(buf, n); return; }
#else
  int available = client.available();
  if (available <= 0) return;
  int n = client.read(buf, available > (int)sizeof(buf) ? sizeof(buf) : available);
  if (n <= 0) return;
#endif
  if (uploading) { uploadBytes(buf, n); return; }
  for (int i = 0; i < n; ++i) {
    auto result = request.feed(buf[i]);
    if (result == HttpRequest::Upload) {
      // Keep any image bytes coalesced with the headers while checking the credential.
      request.used = n - i - 1;
      memcpy(request.data, buf + i + 1, request.used);
      dispatch(getCredentials(), api, firmware);
      break;
    }
    if (result == HttpRequest::Ready) { dispatch(getCredentials(), api, firmware); break; }
    if (result == HttpRequest::Invalid) { json("400 Bad Request", "Invalid request"); break; }
  }
}
#endif
