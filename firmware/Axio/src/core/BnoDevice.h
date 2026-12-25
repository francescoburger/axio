#pragma once
#include <Adafruit_BNO055.h>
#include <Adafruit_I2CDevice.h>
#include <Wire.h>
#include "BnoPlacement.h"
#include "BnoStatus.h"
namespace axio {
// Same register transactions / conversion factors as Adafruit BNO055 1.6.4,
// but propagate read failures instead of converting zero-filled buffers.
class BnoDevice {
  static constexpr uint8_t address = BNO055_I2C_ADDRESS;
  Adafruit_BNO055 bno = Adafruit_BNO055(55, address);
  Adafruit_I2CDevice bus = Adafruit_I2CDevice(address, &Wire);
  bool i2cReady = true;
  uint32_t i2cFrequency = 0;
  Acquisition lastFailure = Acquisition::ReadError;
  static int16_t word(const uint8_t *p) {
    return int16_t(uint16_t(p[0]) | (uint16_t(p[1]) << 8));
  }
  bool vector(uint8_t reg, double divisor, imu::Vector<3> &result) {
    uint8_t bytes[6];
    if (!i2cReady || !bus.write_then_read(&reg, 1, bytes, sizeof(bytes))) return false;
    result = imu::Vector<3>(double(word(bytes))/divisor,
        double(word(bytes+2))/divisor, double(word(bytes+4))/divisor);
    return true;
  }
 public:
  bool i2cAvailable() const { return i2cReady; }
  Acquisition failure() const { return lastFailure; }
  I2cRestart restartI2c() {
    const uint32_t frequency = Wire.getClock();
    if (frequency) i2cFrequency = frequency;
    i2cReady = false;
    if (!Wire.end()) return I2cRestart::EndFailed;
    i2cReady = Wire.begin(SDA_PIN, SCL_PIN, i2cFrequency);
    return i2cReady ? I2cRestart::Ok : I2cRestart::BeginFailed;
  }
  bool begin() {
    Wire.begin(SDA_PIN, SCL_PIN);
    Serial.println("# Initializing BNO055...");
    if (!bno.begin()) {
      Serial.println("# BNO055 not detected! Check wiring or I2C address.");
      return false;
    }
    delay(1000);
    bno.setAxisRemap(static_cast<Adafruit_BNO055::adafruit_bno055_axis_remap_config_t>(bnoPlacement.map));
    bno.setAxisSign(static_cast<Adafruit_BNO055::adafruit_bno055_axis_remap_sign_t>(bnoPlacement.sign));
    bno.setExtCrystalUse(true);
    // begin(false) initializes the BusIO handle without an extra probe.
    bus.begin(false);
    i2cReady = true;
    Serial.println("# BNO055 initialized successfully.");
    return true;
  }
  bool powerWrite(uint8_t reg,uint8_t value) {
    uint8_t bytes[2]={reg,value};return i2cReady && bus.write(bytes,sizeof(bytes));
  }
  bool powerRead(uint8_t reg,uint8_t &value) {
    return i2cReady && bus.write_then_read(&reg,1,&value,1);
  }
  bool readQuaternion(imu::Quaternion &result) {
    lastFailure = Acquisition::ReadError;
    uint8_t reg = Adafruit_BNO055::BNO055_QUATERNION_DATA_W_LSB_ADDR;
    uint8_t bytes[8];
    if (!i2cReady || !bus.write_then_read(&reg, 1, bytes, sizeof(bytes))) return false;
    const double scale = (1.0 / (1 << 14));
    const imu::Quaternion sample(scale*word(bytes), scale*word(bytes+2),
                                 scale*word(bytes+4), scale*word(bytes+6));
    if (sample.w() == 0 && sample.x() == 0 && sample.y() == 0 && sample.z() == 0) {
      lastFailure = Acquisition::ZeroQuaternion;
      return false;
    }
    result = sample;
    return true;
  }
  bool readEuler(imu::Vector<3> &v) { return vector(Adafruit_BNO055::VECTOR_EULER, 16.0, v); }
  bool readLinear(imu::Vector<3> &v) { return vector(Adafruit_BNO055::VECTOR_LINEARACCEL, 100.0, v); }
  bool readGyro(imu::Vector<3> &v) { return vector(Adafruit_BNO055::VECTOR_GYROSCOPE, 16.0, v); }
};
}
