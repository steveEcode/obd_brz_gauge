#pragma once

#include "esp_err.h"

/* Rotary ring of the boards with HW_HAS_KNOB: one switch per direction, each
 * pulling its GPIO low once per detent. It is not a quadrature encoder. */
esp_err_t knob_init(void);

/* Consume one pending detent: +1 = clockwise, -1 = counterclockwise, 0 = none. */
int knob_take_step(void);
