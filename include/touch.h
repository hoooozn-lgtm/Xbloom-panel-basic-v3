#pragma once

#include <stdint.h>

// Elecrow CrowPanel Basic 5.0 V3.0 GT911 driver.
// Coordinates are returned in the panel's 800x480 orientation.
void touch_init();
bool touch_read_point(int16_t &x, int16_t &y);
