#pragma once

// Enter GPIO numbers for your wiring.
#define SDA_PIN 6
#define SCL_PIN 7
#define BNO055_I2C_ADDRESS 0x29

// 0–7 = P0–P7. See Bosch BNO055 datasheet, §3.4 "Axis remap", p. 27.
#ifndef BNO055_PLACEMENT
#define BNO055_PLACEMENT 0
#endif

#define BATTERY_ADC_PIN 2

// Connect the button and switch to GND. Set an absent component to -1.
#ifndef BUTTON_PIN
#define BUTTON_PIN -1
#endif
#ifndef POWER_SWITCH_PIN
#define POWER_SWITCH_PIN 5
#endif
#ifndef FEEDBACK_LED_PIN
#define FEEDBACK_LED_PIN 3
#endif
#ifndef FEEDBACK_LED_ACTIVE_LEVEL
#define FEEDBACK_LED_ACTIVE_LEVEL 1  // 0 = LOW, 1 = HIGH
#endif
