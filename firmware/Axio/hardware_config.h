#pragma once

// Assembly options (0/1). Current assembly: switch replaces the D3 button.
// With both fitted, select which one controls power; they use separate pins.
#ifndef AXIO_BUTTON_PRESENT
#define AXIO_BUTTON_PRESENT 0
#endif
#ifndef AXIO_SWITCH_PRESENT
#define AXIO_SWITCH_PRESENT 1
#endif
#define AXIO_POWER_BUTTON 1
#define AXIO_POWER_SWITCH 2
#ifndef AXIO_POWER_MODE
#define AXIO_POWER_MODE (AXIO_SWITCH_PRESENT ? AXIO_POWER_SWITCH : AXIO_POWER_BUTTON)
#endif
#if (AXIO_BUTTON_PRESENT != 0 && AXIO_BUTTON_PRESENT != 1) || (AXIO_SWITCH_PRESENT != 0 && AXIO_SWITCH_PRESENT != 1)
#error "AXIO_BUTTON_PRESENT and AXIO_SWITCH_PRESENT must be 0 or 1"
#endif
#if !AXIO_BUTTON_PRESENT && !AXIO_SWITCH_PRESENT
#error "Axio requires at least one physical power control"
#endif
#if AXIO_POWER_MODE != AXIO_POWER_BUTTON && AXIO_POWER_MODE != AXIO_POWER_SWITCH
#error "Invalid AXIO_POWER_MODE"
#elif AXIO_POWER_MODE == AXIO_POWER_BUTTON && !AXIO_BUTTON_PRESENT
#error "Button power mode requires AXIO_BUTTON_PRESENT=1"
#elif AXIO_POWER_MODE == AXIO_POWER_SWITCH && !AXIO_SWITCH_PRESENT
#error "Switch power mode requires AXIO_SWITCH_PRESENT=1"
#endif

// User-confirmed pads on both XIAO boards: SDA D4, SCL D5, button D3,
// battery divider A0 / D0. GPIO numbers differ between the boards.
#if defined(ARDUINO_XIAO_ESP32S3)
#define AXIO_BOARD_NAME "XIAO_ESP32S3"
#define SDA_PIN 5  // D4
#define SCL_PIN 6  // D5
#define BUTTON_PIN 4  // D3, RTC GPIO for deep-sleep wake.
#ifndef POWER_SWITCH_PIN
#if AXIO_BUTTON_PRESENT
#define POWER_SWITCH_PIN 2  // D1, RTC GPIO; switch to GND.
#else
#define POWER_SWITCH_PIN BUTTON_PIN  // D3 replaces the absent button.
#endif
#endif
#define BATTERY_ADC_PIN 1  // A0 / D0
#define FEEDBACK_LED_PIN 21  // Onboard user LED, active LOW.
#define FEEDBACK_LED_ACTIVE_LEVEL 0
#else
#if defined(ARDUINO_ARCH_ESP32) && !defined(ARDUINO_XIAO_ESP32C3)
#error "Select XIAO_ESP32C3 or XIAO_ESP32S3 for Axio"
#endif
#define AXIO_BOARD_NAME "XIAO_ESP32C3"
#define SDA_PIN 6  // D4
#define SCL_PIN 7  // D5
#define BUTTON_PIN 5  // D3
#ifndef POWER_SWITCH_PIN
#if AXIO_BUTTON_PRESENT
#define POWER_SWITCH_PIN 4  // D2, deep-sleep-capable GPIO; switch to GND.
#else
#define POWER_SWITCH_PIN BUTTON_PIN  // D3 replaces the absent button.
#endif
#endif
#define BATTERY_ADC_PIN 2  // XIAO ESP32C3 pad A0 / D0, confirmed by the user.
#define FEEDBACK_LED_PIN 3  // D1: external LED through a series resistor to GND.
#define FEEDBACK_LED_ACTIVE_LEVEL 1
#endif

#define BNO055_I2C_ADDRESS 0x29
// Button to GND with internal pull-up.
#define BUTTON_ACTIVE_LEVEL 0
#define BUTTON_USE_PULLUP 1
// Maintained switch to GND: LOW = on, HIGH/open = off. Internal pull-up.
#define POWER_SWITCH_ACTIVE_LEVEL 0
#if AXIO_POWER_MODE == AXIO_POWER_SWITCH
#define POWER_WAKE_PIN POWER_SWITCH_PIN
#else
#define POWER_WAKE_PIN BUTTON_PIN
#endif

#if AXIO_SWITCH_PRESENT
#if defined(ARDUINO_XIAO_ESP32S3)
#if POWER_SWITCH_PIN < 0 || POWER_SWITCH_PIN > 21
#error "The S3 power switch requires an RTC GPIO (0..21)"
#endif
#else
#if POWER_SWITCH_PIN < 0 || POWER_SWITCH_PIN > 5
#error "The C3 power switch requires a deep-sleep GPIO (0..5)"
#endif
#endif
#if POWER_SWITCH_PIN == SDA_PIN || POWER_SWITCH_PIN == SCL_PIN || POWER_SWITCH_PIN == BATTERY_ADC_PIN || POWER_SWITCH_PIN == FEEDBACK_LED_PIN
#error "The power switch pin conflicts with another Axio peripheral"
#endif
#if AXIO_BUTTON_PRESENT && POWER_SWITCH_PIN == BUTTON_PIN
#error "The button and power switch require separate pins"
#endif
#endif
