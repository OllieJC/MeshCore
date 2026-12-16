#pragma once

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>

#define TXT_TYPE_PLAIN          0      // a plain text message
#define TXT_TYPE_CLI_DATA       1      // a CLI command -or- reply
#define TXT_TYPE_SIGNED_PLAIN   2      // plain text, signed by sender
#define TXT_TYPE_CLI_COMMAND    3      // a CLI command (explictly)

#define DATA_TYPE_RESERVED      0x0000 // reserved for future use
#define DATA_TYPE_DEV           0xFFFF // developer namespace for experimenting with group/channel datagrams and building apps

class StrHelper {
public:
  static void strncpy(char* dest, const char* src, size_t buf_sz);
  static void strzcpy(char* dest, const char* src, size_t buf_sz);   // pads with trailing nulls
  static const char* ftoa(float f);
  static const char* ftoa3(float f); //Converts float to string with 3 decimal places
  static bool isBlank(const char* str);
  static uint32_t fromHex(const char* src);

  // Match lowercase CLI keywords, leaving any value after one separator byte-for-byte intact.
  static bool matchCommand(const char* text, const char* keywords, const char** value = nullptr) {
    while (isspace((unsigned char)*text)) text++;
    for (; *keywords; keywords++) {
      if (*keywords == ' ') {
        if (!isspace((unsigned char)*text)) return false;
        while (isspace((unsigned char)*text)) text++;
      } else {
        if (tolower((unsigned char)*text) != *keywords) return false;
        text++;
      }
    }
    if (value) {
      if (!isspace((unsigned char)*text)) return false;
      *value = text + 1;
      return true;
    }
    while (isspace((unsigned char)*text)) text++;
    return *text == 0;
  }
};
