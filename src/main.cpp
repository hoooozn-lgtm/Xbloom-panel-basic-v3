// xBloom Panel firmware for Elecrow CrowPanel Basic 5.0" DIS07050H V3.0.
#include <Arduino.h>
#include <Wire.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include <TAMC_GT911.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <driver/ledc.h>

#include "ble_link.h"
#include "cloud.h"
#include "panel_net.h"
#include "pins_config.h"
#include "ui.h"

static TAMC_GT911 touch(19, 20, -1, -1, 800, 480);
static esp_lcd_panel_handle_t rgb_panel = nullptr;
static SemaphoreHandle_t vsync_sem = nullptr;

static bool IRAM_ATTR on_vsync(esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *) {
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
    if (esp_lcd_panel_draw_bitmap(rgb_panel, 0, 0, LCD_H_RES, LCD_V_RES, px) == ESP_OK)
      (void)xSemaphoreTake(vsync_sem, pdMS_TO_TICKS(100));
  }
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

static lv_point_t last_touch_point = {0, 0};
static bool touch_log_down = false;
static uint32_t touch_diag_last_ms = 0;

static void touch_read(lv_indev_t *, lv_indev_data_t *data) {
  // Read GT911 on every LVGL input cycle and emit throttled status even
  // when no touch is detected. This separates controller-read failures
  // from coordinate mapping and screen-wake handling.
  touch.read();
  const bool pressed = touch.isTouched;
  const uint32_t now = millis();
  if (now - touch_diag_last_ms >= 500) {
    touch_diag_last_ms = now;
    Serial.printf("[touch-diag] touched=%u count=%u raw_x=%u raw_y=%u screen=%u swallow=%u\\n",
                  pressed ? 1U : 0U, (unsigned)touch.touches,
                  (unsigned)touch.points[0].x, (unsigned)touch.points[0].y,
                  (unsigned)screen, swallow_touch ? 1U : 0U);
  }

  if (pressed && screen != Screen::On) {
    swallow_touch = true;
    wake_screen();
  }
  if (!pressed) {
    swallow_touch = false;
    touch_log_down = false;
  }

  if (pressed && !swallow_touch) {
    const int32_t controller_x = touch.points[0].x;
    const int32_t controller_y = touch.points[0].y;
    int32_t x = map(controller_x, 800, 0, 0, LCD_H_RES - 1);
    int32_t y = map(controller_y, 480, 0, 0, LCD_V_RES - 1);
    x = constrain(x, 0, LCD_H_RES - 1);
    y = constrain(y, 0, LCD_V_RES - 1);
    last_touch_point.x = x;
    last_touch_point.y = y;
    data->state = LV_INDEV_STATE_PRESSED;

    if (!touch_log_down) {
      Serial.printf("[touch] GT911 x=%ld y=%ld -> LVGL x=%ld y=%ld\\n",
                    (long)controller_x, (long)controller_y, (long)x, (long)y);
      touch_log_down = true;
    }
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }

  data->continue_reading = false;
  data->point = last_touch_point;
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

static bool i2c_present(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}

static bool pca9557_write(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(0x18);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

static void bring_up_power_and_touch() {
  // V3.0 touch timing controller (PCA9557 @ 0x18), as in Elecrow's sample.
  Wire.begin(19, 20);
  Wire.setClock(400000);
  delay(50);
  if (!i2c_present(0x18)) {
    Serial.println("[board] PCA9557 not detected at 0x18");
  } else {
    // Configuration register 0x03: all outputs; output register 0x01:
    // IO0/IO1 low, then IO0 high to release the GT911 timing/reset line.
    const bool ok = pca9557_write(0x03, 0x00) &&
                    pca9557_write(0x01, 0x00);
    delay(20);
    const bool released = pca9557_write(0x01, 0x01);
    delay(100);
    const bool input = pca9557_write(0x03, 0x02); // IO1 input
    if (!ok || !released || !input) Serial.println("[board] PCA9557 sequence write failed");
    else Serial.println("[board] PCA9557 touch timing ready");
  }

  // GPIO38 is Elecrow's exposed GPIO_D connector; leave it untouched.

  // Active-high backlight PWM on GPIO2; retain the UI's dim/clock/off states.
  if (!ledcAttach(2, 5000, 8)) Serial.println("[board] GPIO2 LEDC attach failed");
  backlight(BL_ON);

  // The official Elecrow V3.0 example uses TAMC_GT911 after the PCA9557
  // timing sequence. Do not initialize/read the same controller via LovyanGFX.
  touch.begin(GT911_ADDR1);
  touch.setRotation(ROTATION_NORMAL);
  Serial.println("[touch] TAMC_GT911 initialized (Elecrow V3.0 mapping)");
}

static void bring_up_display() {
  vsync_sem = xSemaphoreCreateBinary();
  if (!vsync_sem) {
    Serial.println("[display] VSYNC semaphore allocation failed");
    abort();
  }
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_DEFAULT;
  // Elecrow Basic 5.0 V3.0 timing: 15 MHz RGB clock.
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
  cfg.bounce_buffer_size_px = LCD_H_RES * 10;
  cfg.dma_burst_size = 64;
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
  ui::tick();
  update_screen_power();
  lv_timer_handler();
  delay(2);
}
