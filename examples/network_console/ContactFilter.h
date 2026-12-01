#pragma once
#include <stdint.h>

struct ContactFilter {
  int type;
  bool gpsOnly;

  static bool located(int32_t lat, int32_t lon) {
    return (lat || lon) && lat >= -90000000 && lat <= 90000000 &&
                           lon >= -180000000 && lon <= 180000000;
  }
  bool matches(int contactType, bool hasGps) const {
    return (type < 0 || type == contactType) && (!gpsOnly || hasGps);
  }
};
