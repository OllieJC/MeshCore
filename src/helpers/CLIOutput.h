#pragma once

#include <Arduino.h>
#include "WebConsoleConfig.h"

#if MESH_WEB
// CLI dispatch is synchronous on the mesh loop. Redirect only its explicit output.
inline Stream*& cliSink() { static Stream* sink; return sink; }
inline Stream& cliOutput() { return cliSink() ? *cliSink() : static_cast<Stream&>(Serial); }

class WebCLIOutput : public Stream {
  Stream* previous;
public:
  String text;
  bool clipped = false;
  WebCLIOutput() : previous(cliSink()) { cliSink() = this; }
  ~WebCLIOutput() { cliSink() = previous; }
  size_t write(uint8_t c) override {
    if (text.length() < 1024 && text.concat(char(c))) return 1;
    clipped = true;
    return 0;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}
};
#else
inline Stream& cliOutput() { return Serial; }
#endif
