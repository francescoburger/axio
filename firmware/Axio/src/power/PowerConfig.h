#pragma once
#include "../../hardware_config.h"

#define AXIO_POWER_BUTTON 1
#define AXIO_POWER_SWITCH 2
#define AXIO_BUTTON_PRESENT (BUTTON_PIN >= 0)
#define AXIO_SWITCH_PRESENT (POWER_SWITCH_PIN >= 0)
#ifndef AXIO_POWER_MODE
#define AXIO_POWER_MODE (AXIO_SWITCH_PRESENT ? AXIO_POWER_SWITCH : AXIO_POWER_BUTTON)
#endif
#define POWER_WAKE_PIN (AXIO_POWER_MODE == AXIO_POWER_SWITCH ? POWER_SWITCH_PIN : BUTTON_PIN)

static_assert(AXIO_POWER_MODE == AXIO_POWER_SWITCH || AXIO_POWER_MODE == AXIO_POWER_BUTTON,
              "Invalid AXIO_POWER_MODE");
static_assert(POWER_WAKE_PIN >= 0, "The selected power control must be fitted");
