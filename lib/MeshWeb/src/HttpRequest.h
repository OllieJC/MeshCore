#pragma once

#include "WebSession.h"
#if MESH_WEB_TLS
#include "WebTls.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// One bounded HTTP/1.x request per connection. Retain only the headers we use.
struct HttpRequest {
  enum Result { Pending, Ready, Upload, Invalid };
#ifdef WITH_MQTT_OBSERVER
  static constexpr size_t maxBody = 2048;  // A single atomic broker settings form.
#else
  static constexpr size_t maxBody = 640;
#endif
  char data[maxBody + 1] = {};
  char digest[65] = {};
  char passwordHash[107] = {}; // $6$ + 16 salt characters + $ + 86 digest characters.
  bool binary = false;
  char path[32] = {};
  WebSession::Token token = {};
  size_t used = 0, total = 0, length = 0;
  bool body = false, post = false, json = false, hasLength = false;

  void reset() {
    path[0] = token[0] = digest[0] = 0;
    passwordHash[0] = 0;
    binary = false;
    used = total = length = 0;
    body = post = json = hasLength = false;
  }

  void cookie(char* value) {
    char* next;
    for (char* part = strtok_r(value, ";", &next); part; part = strtok_r(nullptr, ";", &next)) {
      while (*part == ' ') ++part;
      if (strncmp(part, "mesh_session=", 13) == 0 && strlen(part + 13) == WebSession::tokenLength)
        memcpy(token, part + 13, sizeof(token));
    }
  }

  Result feed(char c) {
    if (++total > 4096 || !c) return Invalid;
    if (body) {
      data[used++] = c;
      if (used < length) return Pending;
      data[used] = 0;
      return Ready;
    }
    if (c != '\n') {
      if (used == maxBody) return Invalid;
      data[used++] = c;
      return Pending;
    }
    if (!used || data[used - 1] != '\r') return Invalid;
    data[--used] = 0;
    used = 0;
    if (!path[0]) {
      post = strncmp(data, "POST ", 5) == 0;
      if (!post && strncmp(data, "GET ", 4) != 0) return Invalid;
      char* start = data + (post ? 5 : 4);
      char* space = strchr(start, ' ');
      if (!space || *start != '/' || size_t(space - start) >= sizeof(path) ||
          (strcmp(space, " HTTP/1.1") && strcmp(space, " HTTP/1.0"))) return Invalid;
      *space = 0;
      strcpy(path, start);
    } else if (!data[0]) {
      if (!post) return length ? Invalid : Ready;
      if (!length && !strcmp(path, "/api/login")) return Ready;
      if (!hasLength || !length) return Invalid;
      if (!strcmp(path, "/api/firmware/upload")) return binary && digest[0] ? Upload : Invalid;
#if MESH_WEB_TLS
      if (!strcmp(path, WebTls::endpoint)) return binary && length <= WebTls::maxPem ? Upload : Invalid;
#endif
      if (!json || length > maxBody) return Invalid;
      body = true;
    } else {
      char* value = strchr(data, ':');
      if (!value) return Invalid;
      *value++ = 0;
      while (*value == ' ' || *value == '\t') ++value;
      if (!strcasecmp(data, "Content-Length")) {
        if (hasLength || !*value || strspn(value, "0123456789") != strlen(value)) return Invalid;
        hasLength = true;
        length = strtoul(value, nullptr, 10);
        // Each endpoint checks its body limit once all headers are available.
      } else if (!strcasecmp(data, "Transfer-Encoding")) return Invalid;
      else if (!strcasecmp(data, "Content-Type")) {
        if (json || binary) return Invalid;
        json = !strcasecmp(value, "application/json");
        binary = !strcasecmp(value, "application/octet-stream");
        if (!json && !binary) return Invalid;
      } else if (!strcasecmp(data, "X-Password-Hash")) {
        const size_t len = strlen(value);
        if (passwordHash[0] || !len || len >= sizeof(passwordHash) ||
            (strcmp(path, "/api/login") && strcmp(path, "/api/firmware/upload"))) return Invalid;
        memcpy(passwordHash, value, len + 1);
      } else if (!strcasecmp(data, "X-Firmware-SHA256")) {
        if (digest[0] || strlen(value) != 64 || strspn(value, "0123456789abcdefABCDEF") != 64) return Invalid;
        memcpy(digest, value, sizeof(digest));
      }
      else if (!strcasecmp(data, "Cookie")) cookie(value);
    }
    return Pending;
  }
};
