#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class CayenneLPP {
  std::vector<uint8_t> bytes;
protected:
  uint8_t getTypeSize(uint8_t type) const { return type == 116 || type == 103 ? 2 : 0; }
public:
  explicit CayenneLPP(size_t size) : bytes(size) {}
  uint8_t* getBuffer() { return bytes.data(); }
  // Record what reached the decoder, including the LPP record boundary.
  template<class Rows> uint8_t decode(uint8_t*, uint8_t len, Rows& rows) {
    rows.add(len);
    return 1;
  }
  uint16_t getSize() const { return 0; }
};
