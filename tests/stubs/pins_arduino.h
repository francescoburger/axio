#pragma once

#if defined(ARDUINO_ESP32C3_DEV)
constexpr int SDA = 8, SCL = 9, A0 = 0;
#elif defined(ARDUINO_ESP32S3_DEV)
constexpr int SDA = 8, SCL = 9, A0 = 1;
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr int SDA = 5, SCL = 6, A0 = 1, D3 = 4;
#else
constexpr int SDA = 6, SCL = 7, A0 = 2, D3 = 5;
#endif
