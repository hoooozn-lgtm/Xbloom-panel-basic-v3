#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_TXT_ENC LV_TXT_ENC_UTF8
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CUSTOM  /* src/lv_mem_psram.c */
#define LV_USE_STDLIB_STRING LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_BUILTIN
#define LV_USE_OS LV_OS_NONE
#define LV_USE_LOG 0

// Keep LVGL's refresh period explicit at 33 ms. This does not set RGB scanout
// frequency, which remains governed by the panel's factory timing and 15 MHz PCLK.
#define LV_DEF_REFR_PERIOD 33

#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_48 1
#define LV_FONT_DEJAVU_16_PERSIAN_HEBREW 1

// Arabic contextual shaping and bidirectional text support.
#define LV_USE_BIDI 1
#define LV_USE_ARABIC_PERSIAN_CHARS 1
#define LV_FONT_FMT_TXT_LARGE 1
#define LV_FONT_DEFAULT &lv_font_montserrat_16

#define LV_USE_PERF_MONITOR 0
#define LV_USE_MEM_MONITOR 0
#endif
