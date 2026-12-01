#pragma once
#include <string.h>
#include <stdarg.h>
#include <stdio.h>
#include <limits.h>

// A fork reply writer never fills more than CLI_REPLY_MAX bytes (one-liners via
// snprintf(reply, CLI_REPLY_MAX, ...), staged output via CliBuf), never
// MAX_PACKET_PAYLOAD.
//
// CLI_REPLY_MAX is 157, three short of the 160-byte buffers those replies are
// written into (main.cpp's serial and ethernet `char reply[160]`; the mesh
// remote CLI's `&temp[5]` of a `uint8_t temp[166]` leaves 161). The missing
// three bytes are the core's companion-radio CLI form ("xx|command"): it
// copies that prefix back in front of the reply and then moves the pointer, so
// the handler writes a whole reply after it, into a buffer the fork does not
// own. Keeping the prefix's room here means no fork reply can overrun the
// smallest of them.
#define CLI_REPLY_MAX 157
#define CLI_REPLY_PREFIX_LEN 3
#define CLI_REPLY_BUFFER_MAX (CLI_REPLY_MAX + CLI_REPLY_PREFIX_LEN)
// the smallest upstream reply buffer: a prefixed fork reply must fit it
static_assert(CLI_REPLY_BUFFER_MAX <= 160,
              "a prefixed fork reply must fit the upstream CLI reply buffer");

// The value after `prefix` in a command, or NULL when the command is not that
// one: the prefix must be followed by a space or the end of the command, so
// "get mqtt.interval" is not a match for the prefix "get mqtt.inter" and
// "get mqtt.intervalx" is not a match for "get mqtt.interval" either.
inline const char* cliCommandValue(const char* command, const char* prefix) {
  size_t len = strlen(prefix);
  if (command == NULL || strncmp(command, prefix, len) != 0 ||
      (command[len] && command[len] != ' ')) return nullptr;
  const char* value = command + len;
  while (*value == ' ') value++;
  return value;
}

// Cut a reply to at most `room` bytes (NUL included) and mark the cut, so a
// reply that does not fit says so instead of ending in silence. The text before
// the cut is kept exactly as it was, a line the cut landed inside stays
// visible, with nothing inserted into it, and the reply ends with "...".
//
// One marker, at the very end, and nothing else: nothing follows it, so "..."
// needs no second form to say where the cut landed. The tightest budget the
// fork has is the fleet's packet room (what a node name and a job key leave).
//
// `dst` must have room for `room` bytes; with no room nothing is written.
inline void cliCutReply(char* dst, size_t room, const char* src) {
  const char* marker = "...";     // the one end-of-reply marker
  const size_t marker_len = 3;
  if (room == 0) return;          // no room: write nothing, keep the caller's NUL
  size_t n = strlen(src);
  if (n + 1 <= room) {   // fits: unchanged, byte for byte
    memcpy(dst, src, n + 1);
    return;
  }
  if (room <= marker_len + 1) {   // no room to mark: a plain cut, silently
    memcpy(dst, src, room - 1);
    dst[room - 1] = 0;
    return;
  }
  // reserve the marker's room first: a cut reply has to say so
  size_t keep = room - 1 - marker_len;
  memcpy(dst, src, keep);
  memcpy(dst + keep, marker, marker_len + 1);
}

// A bounded, allocation-free builder for a fixed buffer, the one reply writer
// the fork's CLIs share. The caller asks the builder how much room is left
// instead of tracking a write pointer and a count, and a write that does not
// fit is dropped instead of overrunning the buffer.
//
// The buffer is the caller's: no heap, no copy-in. `cap` includes the NUL.
class CliBuf {
public:
  CliBuf(char* buf, size_t cap)
      : _start(buf), _out(buf), _remain(cap > (size_t)INT_MAX ? INT_MAX : (int)cap) {}

  // Append a formatted string. Never writes past the buffer.
  void add(const char* fmt, ...) {
    if (_remain <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(_out, (size_t)_remain, fmt, ap);
    va_end(ap);
    if (n < 0) { _remain = 0; return; }
    if (n >= _remain) { _out += _remain - 1; _remain = 0; return; }
    _out += n;
    _remain -= n;
  }
  void addStr(const char* s) { add("%s", s); }

  // Append `src`, cut to at most `limit` bytes (NUL included) and marked: a
  // reply that does not fit ends with "..." instead of ending in silence.
  // `limit` is further clamped to the room the buffer has left.
  void addCut(const char* src, size_t limit) {
    if (_remain <= 0) return;   // no room: nothing is written and nothing is skipped
    if (limit > (size_t)_remain) limit = (size_t)_remain;
    cliCutReply(_out, limit, src);
    size_t wrote = strlen(_out);
    _out += wrote;
    _remain -= (int)wrote;
    if (_remain <= 0) _remain = 0;
  }

  // The room left, NUL included: 0 when nothing more fits.
  int remain() const { return _remain; }
  size_t len() const { return (size_t)(_out - _start); }
  const char* c_str() const { return _start; }

private:
  char* _start;
  char* _out;
  int _remain;
};
