// Repeater CLI tokenization, argument parsing and reply helpers.
#ifndef _CLI_UTIL_H
#define _CLI_UTIL_H

#include <helpers/CliCommand.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Hex digit value: 0..15, or -1 when the character is not a hex digit.
inline int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// split the next space-separated token off in place; spaces inside double
// quotes stay part of the token and the quote characters themselves are
// stripped (callers taking regex values reject an odd quote count for a
// clean error instead of silently swallowing the tokens that follow)
inline char* nextToken(char** p) {
  char* s = *p;
  while (*s == ' ') s++;
  if (*s == 0) { *p = s; return NULL; }
  char* t = s;
  bool inQ = false;
  char* w = s;
  while (*s) {
    if (*s == '"') { inQ = !inQ; s++; continue; }
    if (*s == ' ' && !inQ) break;
    *w++ = *s++;
  }
  // skip the delimiter before terminating, so *s still holds the original byte
  if (*s) s++;
  *w = 0;
  *p = s;
  return t;
}

// Copy a command tail (everything after the verb) into a scratch buffer for
// nextToken() to consume in place. Returns false if the command does not fit.
//
// Reporting the overflow matters: truncating a command and then acting on the
// prefix is safe memory, but not safe policy — `filter chan add name <psk>...`
// cut short would store a mangled name. A command that does not fit is refused
// whole.
// Deliberately dependency-free: both CLI handlers use it, and the battery
// gate's host test build links neither StrHelper nor ltoa().
inline bool cliCopyCommand(char* buf, size_t sz, const char* command) {
  if (sz == 0) return false;
  size_t n = strlen(command);
  if (n >= sz) return false;
  memcpy(buf, command, n + 1);
  return true;
}

// An odd number of double quotes means the tokenizer would swallow the rest of
// the line into one value. Cheap to check up front, and it turns a silent
// misparse into an error the user can see.
inline bool cliQuotesBalanced(const char* command) {
  int n = 0;
  for (const char* s = command; *s; s++) if (*s == '"') n++;
  return (n % 2) == 0;
}

// Refuse a trailing token the command form does not take, using that form's
// usage line. Silently ignoring the tail turns a typo into a no-op that still
// replies OK, which is the worst failure mode a management command can have:
// `filter off junk` would report success while doing something the user did not
// ask for, or the opposite. Call this BEFORE any side effect.
inline bool cliNoExtra(char* p, char* reply, const char* usage) {
  if (nextToken(&p) != NULL) {
    snprintf(reply, CLI_REPLY_MAX, "%s", usage);
    return false;
  }
  return true;
}

// The shared first step of every CLI command: the quotes must balance (or the
// tokeniser would swallow the rest of the line into one value), and the
// command must fit the scratch buffer the tokeniser works in — the tokeniser
// edits its copy in place. Both refusals answer the operator in one place, so
// the CLIs cannot drift apart.
//
// `scratch` is the caller's buffer; on success it holds the copy to tokenise.
inline bool cliPrepare(const char* command, char* scratch, size_t scratch_sz, char* reply) {
  if (!cliQuotesBalanced(command)) {
    snprintf(reply, CLI_REPLY_MAX, "Err - unbalanced quotes");
    return false;
  }
  if (!cliCopyCommand(scratch, scratch_sz, command)) {
    snprintf(reply, CLI_REPLY_MAX, "Err - command too long");
    return false;
  }
  return true;
}

// True when `text` starts with `prefix`. Both are NUL-terminated.
inline bool cliStartsWith(const char* text, const char* prefix) {
  return text && strncmp(text, prefix, strlen(prefix)) == 0;
}

// True when a CLI reply reports a failure.
//
// The fork's own CLIs answer "Err - ...", but the core's CommonCLI has its own
// vocabulary: "Error", "Error, ...", "Error: ...", "ERROR: ...", "ERR: ...",
// "error", "Unknown command", "unknown config: ...". A fleet script runs core
// commands as well as fork ones, and `!ack err` promises "reply only on
// error" — so a typo'd command that answers "Unknown command" must not pass
// for a success, or the operator is told the job worked.
//
// The list is a prefix table: a reply is a failure when it starts with one of
// these. Nothing the core answers on success ("OK - ...", a value, a listing)
// starts with one of them.
inline bool cliIsErrorReply(const char* reply) {
  static const char* const kErrorPrefixes[] = {
      "Err",   // the fork's "Err - ...", and the core's "Error", "Error, ..."
      "ERR",   // the core's "ERR: ...", "ERROR: ..."
      "err",   // the core's "error"
      "Unknown command",
      "unknown config: ",
      "Board not supported",
      "Bridge not supported",
      "can't find custom var",
      "Can't find GPS",
      "gps provider not found",
      "gps toggle not found",
      "no custom var",
      "No extra SF configured",
      "Invalid extra SF config",
  };
  if (reply == NULL || reply[0] == 0) return false;
  for (size_t i = 0; i < sizeof(kErrorPrefixes) / sizeof(kErrorPrefixes[0]); i++) {
    if (strncmp(reply, kErrorPrefixes[i], strlen(kErrorPrefixes[i])) == 0) return true;
  }
  return false;
}

// A "token" charset shared by !id job keys (CliScript) and fleet tags
// (FleetManager): 1..max_len chars of [A-Za-z0-9._-]. One validator, so the key
// grammar and the tag grammar can never drift apart — a tag is the same kind
// of string a job key is.
inline bool cliValidToken(const char* s, size_t max_len) {
  size_t n = strlen(s);
  if (n == 0 || n > max_len) return false;
  for (const char* c = s; *c; c++) {
    if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') ||
          (*c >= '0' && *c <= '9') || *c == '.' || *c == '_' || *c == '-')) return false;
  }
  return true;
}

// Hex decoder for PSK entry (16/32-byte keys); PSKs are shared/entered as hex.
// `capacity` is the caller's output buffer: an over-long or odd-length input is
// refused before any byte is written, so a rejected key can never partially
// overwrite a live slot. Returns the decoded byte count, or 0 on any refusal.
inline int cliDecodeHex(const char* in, size_t in_len, uint8_t* out, size_t capacity) {
  if ((in_len & 1) != 0 || in_len / 2 > capacity) return 0;
  for (size_t i = 0; i < in_len; i += 2) {
    int hi = hexNibble(in[i]), lo = hexNibble(in[i + 1]);
    if (hi < 0 || lo < 0) return 0;
    out[i / 2] = (uint8_t)((hi << 4) | lo);
  }
  return (int)(in_len / 2);
}

// The PSK rule every channel key follows: exactly 16 or 32 bytes of hex (32 or
// 64 digits), decoded into the caller's buffer. The filter's channel store and
// the fleet channel both take their key this way, so the rule lives here once;
// each caller keeps its own error wording.
inline bool cliDecodePskHex(const char* hex, uint8_t* out, size_t capacity, int* out_len) {
  size_t hex_len = strlen(hex);
  if (hex_len != 32 && hex_len != 64) return false;
  int len = cliDecodeHex(hex, hex_len, out, capacity);
  if (len != 16 && len != 32) return false;
  *out_len = len;
  return true;
}

// Split a decrypted group-text body into "<sender>: <text>". Content is
// sender-controlled, so parse defensively and bounded by len (never strlen()).
// The decrypted block is zero-padded to the packet buffer, so the visible field
// ends at the first NUL — parsing past it would invent a colon (and an empty
// sender) out of padding. `has_text`/`has_sender` report which fields were
// really present, so a caller can tell "no sender field" from "empty text".
// Shared by the filter's text= selectors, the fleet manager's script intake
// and the bot: the definition of "what a message's sender and text are" must
// live in one place, or callers would see different bodies for the same
// message. `text_len`, when given, reports the untruncated text length so a
// caller can reject a message whose tail did not fit in `text`.
inline void parseGroupText(const uint8_t* data, size_t len, char* sender, size_t sender_sz,
                           char* text, size_t text_sz, bool* has_text, bool* has_sender,
                           size_t* text_len = NULL) {
  sender[0] = 0;
  text[0] = 0;
  *has_text = false;
  *has_sender = false;
  if (text_len) *text_len = 0;
  if (len < 5) return;   // too short for ts(4) + txt_type(1)

  const uint8_t* p = data + 5;
  // bounded to the first NUL within the decrypted body: everything after it is
  // padding, not content
  size_t n = 0;
  const uint8_t* term = (const uint8_t*)memchr(p, 0, len - 5);
  if (term != NULL) n = (size_t)(term - p);
  else n = len - 5;

  // The on-air form is "<sender>: <text>". A sender name may itself contain a
  // colon (clients do not all enforce the node-name rule), so split on the
  // first ": " — the separator a sender actually writes — and fall back to a
  // bare ':' only when there is no ": " at all ("Alice:hi"), keeping the
  // historical split for clients that omit the space.
  const uint8_t* colon = NULL;
  for (size_t i = 0; i + 1 < n; i++) {
    if (p[i] == ':' && p[i + 1] == ' ') { colon = &p[i]; break; }
  }
  if (colon == NULL) {
    for (size_t i = 0; i < n; i++) {
      if (p[i] == ':') { colon = &p[i]; break; }
    }
  }

  if (colon == NULL) {   // no sender extractable; whole remainder is text
    *has_text = true;
    size_t cpy = n < text_sz - 1 ? n : text_sz - 1;
    memcpy(text, p, cpy);
    text[cpy] = 0;
    if (text_len) *text_len = n;
    return;
  }

  size_t slen = (size_t)(colon - p);
  while (slen > 0 && (p[slen - 1] == ' ' || p[slen - 1] == '\t')) slen--;   // trim trailing spaces/tabs
  size_t cpy = slen < sender_sz - 1 ? slen : sender_sz - 1;
  memcpy(sender, p, cpy);
  sender[cpy] = 0;
  *has_sender = true;

  const uint8_t* tp = colon + 1;
  size_t tlen = n - (size_t)(tp - p);
  while (tlen > 0 && (*tp == ' ' || *tp == '\t' || *tp == '\r' || *tp == '\n')) { tp++; tlen--; }
  *has_text = true;
  cpy = tlen < text_sz - 1 ? tlen : text_sz - 1;
  memcpy(text, tp, cpy);
  text[cpy] = 0;
  if (text_len) *text_len = tlen;
}

// Is a token entirely ASCII digits (and not empty)? Used alongside
// parseIntRange to tell "digits but out of range" (a value mistake) apart from
// "not a number" (a usage mistake) so the error can say which it was.
inline bool allDigits(const char* tok) {
  if (tok == NULL || tok[0] == 0) return false;
  for (const char* q = tok; *q; q++) {
    if (*q < '0' || *q > '9') return false;
  }
  return true;
}

// Parse a decimal token that must be entirely a number in [lo, hi]: a trailing
// byte ("12x", "0x10"), an empty token and an out-of-range value are all
// refused. Callers keep their own error wording, which is why this only
// answers yes/no. `out` is left untouched unless the whole token parses, so a
// rejected value can never leave a stale one behind.
inline bool parseIntRange(const char* tok, long lo, long hi, long* out) {
  if (tok == NULL || tok[0] == 0) return false;
  errno = 0;
  char* end;
  long v = strtol(tok, &end, 10);
  if (end == tok || *end != 0 || errno == ERANGE || v < lo || v > hi) return false;
  *out = v;
  return true;
}

#endif
