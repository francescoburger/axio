#pragma once
#include <pins_arduino.h>
#ifdef ARDUINO
#include <sdkconfig.h>
#endif

// Wiring
#define SDA_PIN SDA
#define SCL_PIN SCL
#define BNO055_I2C_ADDRESS 0x29
#define BATTERY_ADC_PIN A0
#ifndef FEEDBACK_LED_PIN
#define FEEDBACK_LED_PIN AXIO_DEFAULT_LED_PIN  // Set to -1 to disable LED feedback.
#endif
#define FEEDBACK_LED_ACTIVE_LEVEL AXIO_DEFAULT_LED_LEVEL

// Connect each fitted control to GND. Set an absent control to -1.
#ifndef BUTTON_PIN
#define BUTTON_PIN -1
#endif
#ifndef POWER_SWITCH_PIN
#define POWER_SWITCH_PIN AXIO_DEFAULT_SWITCH_PIN  // D3 on the XIAO
#endif
// With both fitted, the switch controls power unless this line is enabled.
// #define AXIO_POWER_MODE AXIO_POWER_BUTTON

// XIAO wiring defaults
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define AXIO_DEFAULT_SWITCH_PIN 4
#define AXIO_DEFAULT_LED_PIN 21  // Onboard user LED
#define AXIO_DEFAULT_LED_LEVEL 0
#else
#define AXIO_DEFAULT_SWITCH_PIN 5
#define AXIO_DEFAULT_LED_PIN 3  // External LED on XIAO ESP32C3 D1
#define AXIO_DEFAULT_LED_LEVEL 1
#endif

// Firmware settings
#ifdef ARDUINO_BOARD
#define AXIO_BOARD_NAME ARDUINO_BOARD
#else
#define AXIO_BOARD_NAME "Unknown"
#endif

#define AXIO_POWER_BUTTON 1
#define AXIO_POWER_SWITCH 2
#define AXIO_BUTTON_PRESENT (BUTTON_PIN >= 0)
#define AXIO_SWITCH_PRESENT (POWER_SWITCH_PIN >= 0)
#ifndef AXIO_POWER_MODE
#define AXIO_POWER_MODE (AXIO_SWITCH_PRESENT ? AXIO_POWER_SWITCH : AXIO_POWER_BUTTON)
#endif
#define POWER_WAKE_PIN (AXIO_POWER_MODE == AXIO_POWER_SWITCH ? POWER_SWITCH_PIN : BUTTON_PIN)
#define BUTTON_ACTIVE_LEVEL 0
#define BUTTON_USE_PULLUP 1
#define POWER_SWITCH_ACTIVE_LEVEL 0

static_assert(BUTTON_PIN >= -1 && POWER_SWITCH_PIN >= -1, "Use -1 for an absent power control");
static_assert(AXIO_POWER_MODE == AXIO_POWER_SWITCH || AXIO_POWER_MODE == AXIO_POWER_BUTTON,
              "Invalid AXIO_POWER_MODE");
static_assert(POWER_WAKE_PIN >= 0, "The selected power control must be fitted");
#if defined(CONFIG_IDF_TARGET_ESP32S3)
static_assert(POWER_WAKE_PIN <= 21, "The power control requires an RTC GPIO (0..21)");
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
static_assert(POWER_WAKE_PIN <= 5, "The power control requires a deep-sleep GPIO (0..5)");
#endif
static_assert(!AXIO_SWITCH_PRESENT ||
                  (POWER_SWITCH_PIN != SDA_PIN && POWER_SWITCH_PIN != SCL_PIN &&
                   POWER_SWITCH_PIN != BATTERY_ADC_PIN && POWER_SWITCH_PIN != FEEDBACK_LED_PIN),
              "The power switch pin conflicts with another Axio peripheral");
static_assert(!AXIO_BUTTON_PRESENT || !AXIO_SWITCH_PRESENT || BUTTON_PIN != POWER_SWITCH_PIN,
              "The button and power switch require separate pins");
