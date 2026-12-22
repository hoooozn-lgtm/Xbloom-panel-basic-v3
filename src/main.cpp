// xBloom Panel firmware for Elecrow CrowPanel Basic 5.0" DIS07050H V3.0.
#include "sdkconfig.h"

#if !defined(CONFIG_SPIRAM_XIP_FROM_PSRAM) || !CONFIG_SPIRAM_XIP_FROM_PSRAM
#error "PSRAM XIP is required: RGB bounce buffering cannot remain stable during flash/NVS writes"
#endif
#if !defined(CONFIG_SPIRAM_FETCH_INSTRUCTIONS) || !CONFIG_SPIRAM_FETCH_INSTRUCTIONS
#error "Instruction fetch from PSRAM is required for PSRAM XIP"
#endif
#if !defined(CONFIG_SPIRAM_RODATA) || !CONFIG_SPIRAM_RODATA
#error "Read-only data in PSRAM is required for PSRAM XIP"
#endif
#if !defined(CONFIG_ESP32S3_DATA_CACHE_LINE_64B) || !CONFIG_ESP32S3_DATA_CACHE_LINE_64B
#error "64-byte ESP32-S3 data cache line is required for RGB bounce-buffer mode"
#endif
#if !defined(CONFIG_SPIRAM_USE_MALLOC) || !CONFIG_SPIRAM_USE_MALLOC
#error "PSRAM-backed malloc is required to protect internal DMA memory"
#endif
#if defined(CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP) && CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP
#error "Keep Wi-Fi/lwIP buffers out of PSRAM to reduce RGB DMA bandwidth contention"
#endif
#if !defined(CONFIG_LCD_RGB_ISR_IRAM_SAFE) || !CONFIG_LCD_RGB_ISR_IRAM_SAFE
#error "RGB LCD ISR must be IRAM-safe for reliable DMA operation"
#endif
#if defined(CONFIG_LCD_RGB_RESTART_IN_VSYNC) && CONFIG_LCD_RGB_RESTART_IN_VSYNC
#error "Do not force a GDMA restart every VSYNC unless hardware diagnostics prove it is required"
#endif
#include <Arduino.h>
#include <algorithm>
#include <Wire.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <driver/ledc.h>

#include "ble_link.h"
#include "cloud.h"
#include "panel_net.h"
#include "pins_config.h"
#include "ui.h"
#include "touch.h"

static esp_lcd_panel_handle_t rgb_panel = nullptr;
static SemaphoreHandle_t vsync_sem = nullptr;
static volatile uint32_t display_vsync_count = 0;
static volatile uint32_t display_flush_timeouts = 0;
static volatile uint32_t display_flush_errors = 0;
static uint32_t display_restart_requests = 0;

static bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *) {
  ++display_vsync_count;
  if (!vsync_sem) return false;
  BaseType_t woken = pdFALSE;
  xSemaphoreGiveFromISR(vsync_sem, &woken);
  return woken == pdTRUE;
}

static void disp_flush(lv_display_t *disp, const lv_area_t *, uint8_t *px) {
  // DIRECT mode uses the two full-screen RGB framebuffers supplied by
  // esp_lcd_rgb_panel_get_frame_buffer(). LVGL renders all invalidated areas
  // into the back buffer and swaps only on the final flush. Select that full
  // framebuffer once, after all areas are ready; passing a partial area here
  // would switch buffers before the frame is complete.
  if (lv_display_flush_is_last(disp) && vsync_sem && rgb_panel) {
    (void)xSemaphoreTake(vsync_sem, 0);  // discard a VSYNC from the previous frame
    const esp_err_t draw_result = esp_lcd_panel_draw_bitmap(rgb_panel, 0, 0, LCD_H_RES, LCD_V_RES, px);
    if (draw_result == ESP_OK) {
      if (xSemaphoreTake(vsync_sem, pdMS_TO_TICKS(100)) != pdTRUE) ++display_flush_timeouts;
    } else {
      ++display_flush_errors;
      Serial.printf("[display] framebuffer switch failed: 0x%X\n", (unsigned)draw_result);
    }
  }
  lv_display_flush_ready(disp);
}

// ---------------------------------------------------------------------------
// Screen sleep: dim after 1 min idle; after 3 min show a dim clock (or go dark
// if the clock is off, the time isn't known yet, or it's night and "Off at
// night" is on). Never while the machine is working (recipe loaded/brewing,
// grinding, pouring, stopwatch). Wakes on a touch, a cup on
// the scale, or activity on the machine.
// ---------------------------------------------------------------------------
// Set in Settings > Screen > "Sleep after" (minutes, 0 = never). Dims at 1 min,
// or halfway when sleep is 1 min.
static uint32_t off_after_ms() { const int m = net::pref_sleep_min(); return m <= 0 ? UINT32_MAX : (uint32_t)m * 60000; }
static uint32_t dim_after_ms() { return net::pref_sleep_min() == 1 ? 30000 : 60000; }
static const uint8_t BL_OFF = 0;
enum class Screen { On, Dim, Clock, Off };
static Screen screen = Screen::On;
static bool backlight_pwm_ready = false;
static int applied_brightness = -1;
static bool swallow_touch = false;  // the touch that wakes the screen does nothing else

static void backlight(uint8_t level) {
  // Prefer high-frequency PWM to move modulation above the visible flicker range.
  // If LEDC setup fails, retain a safe binary backlight instead of writing to an
  // unattached LEDC pin.
  if (backlight_pwm_ready) ledcWrite(2, level);
  else digitalWrite(2, level ? HIGH : LOW);
}

static uint8_t brightness_level(uint8_t relative_percent) {
  const int user = net::pref_brightness();
  const int level = (user * relative_percent * 255 + 5000) / 10000;
  return (uint8_t)std::max(0, std::min(255, level));
}

static uint8_t last_backlight_level = 255;
static void apply_screen_backlight() {
  const uint8_t level = screen == Screen::On ? brightness_level(100)
                      : screen == Screen::Dim ? brightness_level(50)
                      : screen == Screen::Clock ? brightness_level(28) : BL_OFF;
  if (level == last_backlight_level) return;
  last_backlight_level = level;
  backlight(level);
  Serial.printf("[backlight] mode=%s duty=%u user=%d%% screen=%u\n",
                backlight_pwm_ready ? "PWM" : "binary", level,
                net::pref_brightness(), (unsigned)screen);
}

static void set_screen(Screen s) {
  if (s == screen) return;
  screen = s;
  ui::show_clock(s == Screen::Clock);
  apply_screen_backlight();
  static const char *names[] = {"on", "dim", "clock", "off"};
  Serial.printf("[screen] %s\n", names[(int)s]);
}

static void wake_screen() {
  lv_display_trigger_activity(nullptr);
  set_screen(Screen::On);
}

static bool touch_log_down = false;

static void touch_read(lv_indev_t *, lv_indev_data_t *data) {
  // Elecrow's V3.0 PlatformIO driver returns panel-oriented 800x480 points.
  // It probes GT911 directly and acknowledges only fresh controller frames.
  static int16_t last_x = 0;
  static int16_t last_y = 0;
  const bool pressed = touch_read_point(last_x, last_y);

  if (pressed && screen != Screen::On) {
    swallow_touch = true;
    wake_screen();
  }
  if (!pressed) {
    swallow_touch = false;
    touch_log_down = false;
  }

  if (pressed && !swallow_touch) {
    data->state = LV_INDEV_STATE_PRESSED;
    data->point.x = last_x;
    data->point.y = last_y;
    if (!touch_log_down) {
      Serial.printf("[touch] GT911 x=%d y=%d\n", last_x, last_y);
      touch_log_down = true;
    }
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
    data->point.x = last_x;
    data->point.y = last_y;
  }
  data->continue_reading = false;
}

static void update_screen_power() {
  const int requested_brightness = net::pref_brightness();
  if (requested_brightness != applied_brightness) {
    applied_brightness = requested_brightness;
    apply_screen_backlight();
  }
  if (ui::take_wake() || ui::busy()) {
    if (screen != Screen::On) wake_screen();
    else lv_display_trigger_activity(nullptr);
    return;
  }
  const uint32_t idle = lv_display_get_inactive_time(nullptr);
  if (idle < dim_after_ms()) return set_screen(Screen::On);
  if (idle < off_after_ms()) return set_screen(Screen::Dim);
  struct tm t;
  const bool have_time = net::local_time(&t);
  const bool night = have_time && (t.tm_hour >= 23 || t.tm_hour < 6);
  const bool clock = net::pref_clock() && have_time && !(night && net::pref_night_off());
  set_screen(clock ? Screen::Clock : Screen::Off);
}

// OTA rollback is intentionally omitted: the 4MB target uses a single factory app slot.

static uint32_t tick_ms() { return millis(); }

static void bring_up_bus_and_backlight_off() {
  // One I2C initialization only. Elecrow's V3.0 touch driver performs the
  // exact PCA9557 reset sequence, probes both GT911 addresses, and reads
  // fresh point frames without rewriting the controller configuration.
  Wire.begin(19, 20);
  Wire.setClock(400000);
  delay(50);
  // V3.0 sequencing: reset the touch controller through PCA9557 before LCD
  // power-up, but keep the backlight disabled until the first complete UI frame.
  touch_prepare();
  pinMode(2, OUTPUT);
  digitalWrite(2, LOW);
}

static void bring_up_display() {
  vsync_sem = xSemaphoreCreateBinary();
  if (!vsync_sem) {
    Serial.println("[display] VSYNC semaphore allocation failed");
    abort();
  }
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_PLL160M;
  // Match Elecrow's official Basic V3.0 factory timing exactly.
  // PSRAM XIP and the 64-byte cache line are enabled for bounce-buffer stability.
  cfg.timings.pclk_hz = 15000000;
  cfg.timings.h_res = LCD_H_RES;
  cfg.timings.v_res = LCD_V_RES;
  cfg.timings.hsync_pulse_width = 4;
  cfg.timings.hsync_back_porch = 43;
  cfg.timings.hsync_front_porch = 8;
  cfg.timings.vsync_pulse_width = 4;
  cfg.timings.vsync_back_porch = 12;
  cfg.timings.vsync_front_porch = 8;
  cfg.timings.flags.pclk_active_neg = 1;
  cfg.timings.flags.pclk_idle_high = 0;
  cfg.timings.flags.de_idle_high = 0;
  cfg.data_width = 16;
  cfg.bits_per_pixel = 16;
  cfg.num_fbs = 2;
  // 10 lines (as in Espressif's RGB example): the two bounce buffers live in the small
  // internal RAM, which Wi-Fi + TLS also need to reach xBloom.
  // 10 scan lines per DMA bounce buffer (32 KB total for RGB565), matching
  // Espressif's baseline SRAM budget while keeping Wi-Fi buffers off PSRAM.
  cfg.bounce_buffer_size_px = LCD_H_RES * 10;
  cfg.psram_trans_align = 64;  // 64-byte alignment required for PSRAM RGB framebuffers
  cfg.hsync_gpio_num = GPIO_NUM_39;
  cfg.vsync_gpio_num = GPIO_NUM_41;
  cfg.de_gpio_num = GPIO_NUM_40;
  cfg.pclk_gpio_num = GPIO_NUM_0;
  cfg.disp_gpio_num = -1;
  const int pins[16] = {8, 3, 46, 9, 1, 5, 6, 7, 15, 16, 4, 45, 48, 47, 21, 14};
  for (int i = 0; i < 16; ++i) cfg.data_gpio_nums[i] = pins[i];
  cfg.flags.fb_in_psram = 1;
  cfg.flags.bb_invalidate_cache = 1;

  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&cfg, &rgb_panel));
  esp_lcd_rgb_panel_event_callbacks_t cbs = {};
  cbs.on_vsync = on_vsync;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(rgb_panel, &cbs, nullptr));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(rgb_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(rgb_panel));

  lv_init();
  lv_tick_set_cb(tick_ms);

  // Elecrow's V3.0 factory sequence initializes the LCD, then LVGL, then GT911.
  // The PCA9557 reset was already performed before LCD initialization.
  delay(100);
  touch_init();

  const size_t fb_size = LCD_H_RES * LCD_V_RES * sizeof(uint16_t);
  void *fb1 = nullptr, *fb2 = nullptr;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(rgb_panel, 2, &fb1, &fb2));
  memset(fb1, 0, fb_size);
  memset(fb2, 0, fb_size);

  lv_display_t *d = lv_display_create(LCD_H_RES, LCD_V_RES);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(d, disp_flush);
  lv_display_set_buffers(d, fb1, fb2, fb_size, LV_DISPLAY_RENDER_MODE_DIRECT);

  lv_indev_t *in = lv_indev_create();
  lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(in, touch_read);
}

// TLS (signing in to xBloom) needs ~40 KB of buffers. By default they come from
// the small internal RAM, which the display, Bluetooth and Wi-Fi already fill,
// so the connection failed ("can't reach xBloom"). Put them in the 8 MB PSRAM.
static void *tls_calloc(size_t n, size_t size) {
  return heap_caps_calloc_prefer(n, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
static void tls_free(void *p) { heap_caps_free(p); }

void setup() {
  mbedtls_platform_set_calloc_free(tls_calloc, tls_free);  // before anything opens a TLS connection
  Serial.begin(115200);
  Serial.printf("\nxBloom Panel %s starting\n", FW_VERSION);
  Serial.println("[board] PSRAM XIP=on DCache=64B RGB=800x480 PCLK=15MHz bounce=10lines WiFiPSRAM=off RTOS=1kHz");
  bring_up_bus_and_backlight_off();
  bring_up_display();
  net::begin();  // before the UI: it loads the saved settings the Settings tab shows
  cloud::begin();
  ui::begin();

  // GPIO2 drives the MT9201 backlight driver's EN/PWM input. Its datasheet
  // specifies unfiltered PWM from 20 kHz to 1 MHz; 25 kHz is within range.
  // Enable only after the first UI frame is ready to avoid startup flashes.
  backlight_pwm_ready = ledcAttach(2, 25000, 8);
  if (!backlight_pwm_ready) {
    Serial.println("[board] GPIO2 LEDC attach failed; using binary backlight");
  }
  applied_brightness = net::pref_brightness();
  apply_screen_backlight();

  ble_link::begin();
  Serial.printf("[mem] internal free %u, largest block %u, PSRAM free %u\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  Serial.println("ready");
}

void loop() {
  ui::tick();
  update_screen_power();
  lv_timer_handler();

  // A field diagnostic for intermittent RGB DMA desynchronization. A stable
  // panel should keep receiving VSYNCs continuously; flush timeouts/errors
  // are counted instead of being silently ignored.
  static uint32_t last_display_diag_ms = 0;
  static uint32_t last_vsync_count = 0;
  static uint32_t last_timeouts = 0, last_errors = 0, last_restart_ms = 0;
  if (millis() - last_display_diag_ms >= 5000) {
    last_display_diag_ms = millis();
    const uint32_t current_vsync = display_vsync_count;
    const uint32_t frames = current_vsync - last_vsync_count;
    const uint32_t timeouts = display_flush_timeouts;
    const uint32_t errors = display_flush_errors;
    const bool unhealthy = frames < 150 || timeouts > last_timeouts || errors > last_errors;
    if (unhealthy) {
      Serial.println("[display] WARNING: RGB synchronization needs investigation");
      if (rgb_panel && millis() - last_restart_ms >= 15000) {
        const esp_err_t restart_err = esp_lcd_rgb_panel_restart(rgb_panel);
        last_restart_ms = millis();
        if (restart_err == ESP_OK) ++display_restart_requests;
        Serial.printf("[display] recovery request=%lu result=%s\n",
                      (unsigned long)display_restart_requests, esp_err_to_name(restart_err));
      }
    }
    Serial.printf("[display] vsync/5s=%lu flush-timeouts=%lu switch-errors=%lu restarts=%lu\n",
                  (unsigned long)frames, (unsigned long)timeouts,
                  (unsigned long)errors, (unsigned long)display_restart_requests);
    last_timeouts = timeouts;
    last_errors = errors;
    last_vsync_count = current_vsync;
  }

  static uint32_t last_memory_diag_ms = 0;
  if (millis() - last_memory_diag_ms >= 30000) {
    last_memory_diag_ms = millis();
    const size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const size_t internal_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    const size_t internal_minimum = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    const size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    Serial.printf("[mem] internal free=%u largest=%u minimum=%u PSRAM free=%u\n",
                  (unsigned)internal_free, (unsigned)internal_largest,
                  (unsigned)internal_minimum, (unsigned)psram_free);
    if (internal_largest < 16 * 1024) Serial.println("[mem] WARNING: low internal DMA-capable heap");
  }
  delay(2);
}
