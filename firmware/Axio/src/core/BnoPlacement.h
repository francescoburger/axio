#pragma once
#include <stdint.h>
#include "../../hardware_config.h"

namespace axio {

struct BnoPlacement {
  uint8_t map;
  uint8_t sign;
};

// Bosch BNO055, section 3.4, in placement order P0 through P7.
constexpr BnoPlacement bnoPlacements[] = {
  {0x21, 0x04}, {0x24, 0x00}, {0x24, 0x06}, {0x21, 0x02},
  {0x24, 0x03}, {0x21, 0x01}, {0x21, 0x07}, {0x24, 0x05}
};
static_assert(BNO055_PLACEMENT >= 0 && BNO055_PLACEMENT <= 7,
              "BNO055_PLACEMENT must be 0 through 7");
constexpr BnoPlacement bnoPlacement = bnoPlacements[BNO055_PLACEMENT];

}
