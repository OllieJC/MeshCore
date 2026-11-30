#pragma once
#include "MeshWeb.h"

namespace WebSession {
constexpr uint32_t lifetime = 18 * 60 * 60;
// Two ten-digit epoch seconds, two dots and a 32-byte MAC in hex.
constexpr size_t tokenLength = 10 + 1 + 10 + 1 + 64;
using Token = char[tokenLength + 1];
bool issue(Token& token, const WebCredentials& credentials, const char* entry);
bool accepts(const char* token, const WebCredentials& credentials);
}
