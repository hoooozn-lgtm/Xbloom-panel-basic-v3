#pragma once

#include <stdint.h>

// Elecrow CrowPanel Basic 5.0 V3.0 GT911 driver.
// Coordinates are returned in the panel's 800x480 orientation.
void touch_prepare();  // V3.0 PCA9557 reset sequence; call before LCD power-up
void touch_init();     // Probe GT911 after LCD and LVGL initialization
bool touch_read_point(int16_t &x, int16_t &y);
