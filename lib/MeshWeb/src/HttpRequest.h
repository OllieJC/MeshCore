#pragma once

#include "WebSession.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// One bounded HTTP/1.x request per connection. Retain only the headers we use.
struct HttpRequest {
  enum Result { Pending, Ready, Invalid };
  static constexpr size_t maxBody = 640;
  char data[maxBody + 1] = {};
  char path[32] = {};
  WebSession::Token token = {};
  size_t used = 0, total = 0, length = 0;
  bool body = false, post = false, json = false, hasLength = false;

  void reset() {
    path[0] = token[0] = 0;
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
      if (!json || !hasLength || !length) return Invalid;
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
        if (length > maxBody) return Invalid;
      } else if (!strcasecmp(data, "Transfer-Encoding")) return Invalid;
      else if (!strcasecmp(data, "Content-Type")) json = !strcasecmp(value, "application/json");
      else if (!strcasecmp(data, "Cookie")) cookie(value);
    }
    return Pending;
  }
};
