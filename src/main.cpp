// xBloom Panel firmware for Elecrow CrowPanel Basic 5.0" DIS07050H V3.0.
#include <Arduino.h>
#include <Wire.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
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
#include "LovyanGFX_Driver.h"

static LGFX gfx;
static uint32_t display_flush_count = 0;
static uint32_t display_flush_max_ms = 0;
static uint32_t display_flush_error_count = 0;

// LVGL renders into small partial buffers. LovyanGFX copies each completed
// area into its continuously scanned RGB framebuffer before LVGL reuses it.
static void disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
  const uint32_t started_ms = millis();
  const int32_t width = area->x2 - area->x1 + 1;
  const int32_t height = area->y2 - area->y1 + 1;
  if (width <= 0 || height <= 0) {
    ++display_flush_error_count;
    lv_display_flush_ready(disp);
    return;
  }
  gfx.pushImage(area->x1, area->y1, width, height,
                reinterpret_cast<lgfx::rgb565_t *>(px));
  ++display_flush_count;
  const uint32_t elapsed_ms = millis() - started_ms;
  if (elapsed_ms > display_flush_max_ms) display_flush_max_ms = elapsed_ms;
  lv_display_flush_ready(disp);
}

// ---------------------------------------------------------------------------
// Screen sleep: dim after 1 min idle; after 3 min show a dim clock (or go dark
// if the clock is off, the time isn't known yet, or it's night and "Off at
// night" is on). Never while the machine is working (recipe loaded/brewing,
// grinding, pouring, stopwatch, update installing). Wakes on a touch, a cup on
// the scale, or activity on the machine.
// ---------------------------------------------------------------------------
// Set in Settings > Screen > "Sleep after" (minutes, 0 = never). Dims at 1 min,
// or halfway when sleep is 1 min.
static uint32_t off_after_ms() { const int m = net::pref_sleep_min(); return m <= 0 ? UINT32_MAX : (uint32_t)m * 60000; }
static uint32_t dim_after_ms() { return net::pref_sleep_min() == 1 ? 30000 : 60000; }
static const uint8_t BL_ON = 255, BL_DIM = 128, BL_CLOCK = 72, BL_OFF = 0;  // GPIO2 PWM, active-high
enum class Screen { On, Dim, Clock, Off };
static Screen screen = Screen::On;
static bool swallow_touch = false;  // the touch that wakes the screen does nothing else

static void backlight(uint8_t level) {
  // Basic 5.0 V3.0 drives the backlight directly from active-high GPIO2.
  ledcWrite(2, level);
}

static void set_screen(Screen s) {
  if (s == screen) return;
  screen = s;
  ui::show_clock(s == Screen::Clock);
  backlight(s == Screen::On ? BL_ON : s == Screen::Dim ? BL_DIM : s == Screen::Clock ? BL_CLOCK : BL_OFF);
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

static void bring_up_power_and_touch() {
  // One I2C initialization only. Elecrow's V3.0 touch driver performs the
  // exact PCA9557 reset sequence, probes both GT911 addresses, and reads
  // fresh point frames without rewriting the controller configuration.
  Wire.begin(19, 20);
  Wire.setClock(400000);
  delay(50);
  touch_init();

  // Active-high backlight PWM on GPIO2; retain the UI's dim/clock/off states.
  if (!ledcAttach(2, 5000, 8)) Serial.println("[board] GPIO2 LEDC attach failed");
  backlight(BL_ON);
}

static void bring_up_display() {
  // LovyanGFX is the sole display engine. RGB remains the physical panel bus.
  if (!gfx.init()) {
    Serial.println("[display] LovyanGFX init failed");
    abort();
  }
  gfx.setRotation(0);
  gfx.setColorDepth(16);
  Serial.printf("[display] LovyanGFX ready, %ux%u, RGB565, PCLK=16MHz\\n",
                (unsigned)LCD_H_RES, (unsigned)LCD_V_RES);

  lv_init();
  lv_tick_set_cb(tick_ms);

  constexpr uint32_t DRAW_BUFFER_LINES = 20;
  const size_t draw_buffer_size = LCD_H_RES * DRAW_BUFFER_LINES * sizeof(lv_color_t);
  void *draw_buffer_1 = heap_caps_malloc(draw_buffer_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  void *draw_buffer_2 = heap_caps_malloc(draw_buffer_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!draw_buffer_1 || !draw_buffer_2) {
    Serial.printf("[display] LVGL draw buffer allocation failed (%u bytes each)\\n",
                  (unsigned)draw_buffer_size);
    abort();
  }

  lv_display_t *d = lv_display_create(LCD_H_RES, LCD_V_RES);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(d, disp_flush);
  lv_display_set_buffers(d, draw_buffer_1, draw_buffer_2,
                         draw_buffer_size, LV_DISPLAY_RENDER_MODE_PARTIAL);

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
  bring_up_power_and_touch();
  bring_up_display();
  net::begin();  // before the UI: it loads the saved settings the Settings tab shows
  cloud::begin();
  ui::begin();
  ble_link::begin();
  Serial.printf("[mem] internal free %u, largest block %u, PSRAM free %u\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  Serial.println("ready");
}

void loop() {
  static uint32_t last_display_diag_ms = 0;
  if (millis() - last_display_diag_ms >= 1000) {
    last_display_diag_ms = millis();
    const uint32_t flushes = display_flush_count;
    const uint32_t errors = display_flush_error_count;
    const uint32_t max_ms = display_flush_max_ms;
    display_flush_count = 0;
    display_flush_error_count = 0;
    display_flush_max_ms = 0;
    Serial.printf("[display-diag] lvgl_flushes=%u flush_errors=%u max_flush_ms=%u internal_free=%u internal_largest=%u psram_free=%u\\n",
                  flushes, errors, max_ms,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  }
  ui::tick();
  update_screen_power();
  lv_timer_handler();
  delay(2);
}
