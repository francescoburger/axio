#pragma once
#include <stdint.h>
#include <utility/imumaths.h>
class Adafruit_BNO055 {
 public:
  enum { BNO055_QUATERNION_DATA_W_LSB_ADDR=0x20,
    VECTOR_EULER=0x1a, VECTOR_LINEARACCEL=0x28, VECTOR_GYROSCOPE=0x14 };
  enum adafruit_bno055_axis_remap_config_t { REMAP_CONFIG_P0=0x21, REMAP_CONFIG_P1=0x24 };
  enum adafruit_bno055_axis_remap_sign_t { REMAP_SIGN_P0=0x04, REMAP_SIGN_P6=0x07 };
  static bool present;
  static int remap, sign, crystal;
  Adafruit_BNO055(int, uint8_t) {}
  bool begin() { return present; }
  void setAxisRemap(adafruit_bno055_axis_remap_config_t v) { remap=v; }
  void setAxisSign(adafruit_bno055_axis_remap_sign_t v) { sign=v; }
  void setExtCrystalUse(bool v) { crystal=v; }
};
