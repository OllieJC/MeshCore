#pragma once

#include <WiFi.h>
#include <lwip/sockets.h>
#include <memory>

// A separate nonblocking listener keeps a partial HTTP request from holding up HTTPS.
class HttpRedirect {
  static constexpr size_t maxHeaders = 4096;
  WiFiServer server{80};
  WiFiClient client;
  std::unique_ptr<char[]> buffer;
  size_t offset = 0, replyLength = 0;
  uint32_t opened = 0, lastAccept = 0;

  void close() {
    client.stop();
    buffer.reset();
  }

  bool buildResponse() {
    char* request = buffer.get();
    char* next = strstr(request, "\r\n");
    *next = 0;
    char* path = strchr(request, ' ');
    if (!path || path == request || *++path != '/') return false;
    char* version = strchr(path, ' ');
    if (!version) return false;
    *version++ = 0;
    const bool http10 = !strcmp(version, "HTTP/1.0");
    if (!http10 && strcmp(version, "HTTP/1.1")) return false;
    for (const char* p = path; *p; ++p) {
      if ((unsigned char)*p < 33 || (unsigned char)*p >= 127 || *p == '\\' || *p == '#') return false;
    }
    char* host = nullptr;
    for (char* line = next + 2; strncmp(line, "\r\n", 2); line = next + 2) {
      next = strstr(line, "\r\n");
      *next = 0;
      char* value = strchr(line, ':');
      if (!value || value == line || strcspn(line, " \t\r\n") < size_t(value - line)) return false;
      *value++ = 0;
      if (strcasecmp(line, "Host")) continue;
      if (host) return false;
      while (*value == ' ' || *value == '\t') ++value;
      char* tail = next;
      while (tail > value && (tail[-1] == ' ' || tail[-1] == '\t')) *--tail = 0;
      host = value;
    }
    char ip[16];
    if (!host && http10) {
      auto addr = client.localIP();
      snprintf(ip, sizeof(ip), "%u.%u.%u.%u", addr[0], addr[1], addr[2], addr[3]);
      host = ip;
    }
    if (!host || !*host) return false;
    char* port = strchr(host, ':');
    if (port) {
      *port++ = 0;
      const size_t len = strlen(port);
      if (!len || len > 5 || strspn(port, "0123456789") != len || strtoul(port, nullptr, 10) > 65535)
        return false;
    }
    const size_t len = strlen(host);
    if (!len || len > 254 || strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != len)
      return false;
    static const char prefix[] = "HTTP/1.1 307 Temporary Redirect\r\nLocation: https://";
    static const char suffix[] = "\r\nConnection: close\r\nCache-Control: no-store\r\nContent-Length: 0\r\n\r\n";
    replyLength = sizeof(prefix) - 1 + len + strlen(path) + sizeof(suffix) - 1;
    std::unique_ptr<char[]> reply(new(std::nothrow) char[replyLength + 1]);
    if (!reply) return false;
    snprintf(reply.get(), replyLength + 1, "%s%s%s%s", prefix, host, path, suffix);
    buffer.swap(reply);
    return true;
  }

public:
  void begin() {
    if (server) return;
    server.begin();
    if (!server) server.end();
  }

  void end() {
    close();
    server.end();
  }

  bool poll(uint32_t now) {
    if (!server) return false;
    if (!buffer) {
      if (now - lastAccept < 15) return false;
      lastAccept = now;
      client = server.available();
      if (!client) return false;
      buffer.reset(new(std::nothrow) char[maxHeaders + 1]);
      if (!buffer) { close(); return false; }
      opened = now;
      offset = replyLength = 0;
    }
    if (now - opened >= 3000) { close(); return false; }
    int count;
    if (!replyLength) {
      size_t room = maxHeaders - offset;
      count = ::recv(client.fd(), buffer.get() + offset, room < 256 ? room : 256, MSG_DONTWAIT);
      if (count > 0) {
        const size_t previous = offset;
        offset += count;
        buffer[offset] = 0;
        char* end = strstr(buffer.get() + (previous > 3 ? previous - 3 : 0), "\r\n\r\n");
        const size_t size = end ? size_t(end - buffer.get()) + 4 : offset;
        if (memchr(buffer.get() + previous, 0, size - previous) || (!end && offset == maxHeaders) ||
            (end && !buildResponse())) {
          static const char bad[] = "HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
          memcpy(buffer.get(), bad, sizeof(bad));
          replyLength = sizeof(bad) - 1;
        }
        if (replyLength) offset = 0;
        return true;
      }
    } else {
      count = ::send(client.fd(), buffer.get() + offset, replyLength - offset, MSG_DONTWAIT);
      if (count > 0) {
        offset += count;
        if (offset == replyLength) close();
        return false;
      }
    }
    if (count == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) close();
    return false;
  }

  IPAddress localIP() { return client.localIP(); }
};
