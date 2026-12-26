// xBloom Panel firmware for Elecrow CrowPanel Basic 5.0" DIS07050H V3.0.
#include <Arduino.h>
#include <Wire.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lvgl.h>
#include <esp_lcd_panel_ops.h>
#include <esp_lcd_panel_rgb.h>

#include <esp_heap_caps.h>
#include <mbedtls/platform.h>

#include "ble_link.h"
#include "cloud.h"
#include "panel_net.h"
#include "pins_config.h"
#include "ui.h"
#include "touch.h"

static esp_lcd_panel_handle_t rgb_panel = nullptr;
static TaskHandle_t lvgl_task_handle = nullptr;
// Shared display state is protected by this mux; volatile alone is not synchronization.
static portMUX_TYPE display_completion_mux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t display_frame_complete_count = 0;
static uint32_t display_completion_seq = 0;
static uint32_t display_flush_completion_target = 0;
static bool display_flush_submit_failed = false;
static uint32_t display_vsync_count = 0;
static uint32_t display_vsync_last_us = 0;
static uint32_t display_vsync_max_interval_us = 0;
static uint32_t display_vsync_late_count = 0;
static uint32_t display_frame_last_us = 0;
static uint32_t display_frame_max_interval_us = 0;
static uint32_t display_frame_late_count = 0;
static uint32_t display_flush_count = 0;
static uint32_t display_flush_max_submit_ms = 0;
static uint32_t display_flush_wait_count = 0;
static uint32_t display_flush_max_wait_ms = 0;
static uint32_t display_flush_wait_overrun_count = 0;
static uint32_t display_flush_wait_overrun_max_ms = 0;
static uint32_t display_flush_error_count = 0;
static uint32_t display_lvgl_max_handler_ms = 0;
static bool display_flush_fault_latched = false;
static char diagnostic_stage = '?';
static bool diagnostic_wifi_enabled = false;
static bool diagnostic_ble_enabled = false;

// VSYNC timing is measured separately from framebuffer-reuse completion.
static bool IRAM_ATTR on_display_vsync(
    esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *) {
  const uint32_t now_us = (uint32_t)esp_timer_get_time();
  portENTER_CRITICAL_ISR(&display_completion_mux);
  ++display_vsync_count;
  const uint32_t previous_us = display_vsync_last_us;
  display_vsync_last_us = now_us;
  if (previous_us != 0) {
    const uint32_t interval_us = now_us - previous_us;
    if (interval_us > display_vsync_max_interval_us) display_vsync_max_interval_us = interval_us;
    if (interval_us > 43092) ++display_vsync_late_count;
  }
  portEXIT_CRITICAL_ISR(&display_completion_mux);
  return false;
}

// ISR only notifies the Arduino loop task. LVGL APIs stay out of interrupt context.
static bool IRAM_ATTR on_frame_buf_complete(
    esp_lcd_panel_handle_t, const esp_lcd_rgb_panel_event_data_t *, void *user_ctx) {
  (void)user_ctx;
  portENTER_CRITICAL_ISR(&display_completion_mux);
  ++display_completion_seq;
  ++display_frame_complete_count;
  portEXIT_CRITICAL_ISR(&display_completion_mux);
  // Nominal Basic V3 scan period at 15 MHz is about 28.7 ms.
  const uint32_t now_us = (uint32_t)esp_timer_get_time();
  portENTER_CRITICAL_ISR(&display_completion_mux);
  const uint32_t previous_us = display_frame_last_us;
  display_frame_last_us = now_us;
  if (previous_us != 0) {
    const uint32_t interval_us = now_us - previous_us;
    if (interval_us > display_frame_max_interval_us) display_frame_max_interval_us = interval_us;
    if (interval_us > 43092) ++display_frame_late_count;
  }
  portEXIT_CRITICAL_ISR(&display_completion_mux);
  BaseType_t higher_priority_task_woken = pdFALSE;
  if (lvgl_task_handle) vTaskNotifyGiveFromISR(lvgl_task_handle, &higher_priority_task_woken);
  return higher_priority_task_woken == pdTRUE;
}

// LVGL DIRECT mode releases the source framebuffer only after the RGB driver
// confirms that it is safe to reuse. VSYNC is measured separately and is not
// accepted as a framebuffer-reuse signal.
static void disp_flush_wait(lv_display_t *disp) {
  if (!lv_display_flush_is_last(disp)) {
    lv_display_flush_ready(disp);
    return;
  }

  const uint32_t started_ms = millis();
  bool overrun_recorded = false;
  uint32_t last_wait_notice_ms = 0;

  for (;;) {
    uint32_t completed_seq;
    uint32_t target_seq;
    bool submit_failed;
    portENTER_CRITICAL(&display_completion_mux);
    completed_seq = display_completion_seq;
    target_seq = display_flush_completion_target;
    submit_failed = display_flush_submit_failed;
    portEXIT_CRITICAL(&display_completion_mux);

    if (submit_failed) {
      portENTER_CRITICAL(&display_completion_mux);
      display_flush_fault_latched = true;
      portEXIT_CRITICAL(&display_completion_mux);
      Serial.println("[display] submit failed; LVGL source framebuffer retained (flush_ready withheld)");
      return;
    }

    if (target_seq != 0 && (int32_t)(completed_seq - target_seq) >= 0) {
      const uint32_t elapsed = millis() - started_ms;
      portENTER_CRITICAL(&display_completion_mux);
      ++display_flush_wait_count;
      if (elapsed > display_flush_max_wait_ms) display_flush_max_wait_ms = elapsed;
      display_flush_completion_target = 0;
      portEXIT_CRITICAL(&display_completion_mux);

      if (overrun_recorded) {
        Serial.printf("[display] late framebuffer-reuse callback received after %lu ms; buffer released safely\n",
                      (unsigned long)elapsed);
      }
      lv_display_flush_ready(disp);
      return;
    }

    const uint32_t elapsed = millis() - started_ms;
    if (!overrun_recorded && elapsed >= 100) {
      overrun_recorded = true;
      portENTER_CRITICAL(&display_completion_mux);
      ++display_flush_wait_overrun_count;
      if (elapsed > display_flush_wait_overrun_max_ms)
        display_flush_wait_overrun_max_ms = elapsed;
      portEXIT_CRITICAL(&display_completion_mux);
      Serial.printf("[display] framebuffer completion wait exceeded 100 ms; source retained, elapsed=%lu ms\n",
                    (unsigned long)elapsed);
    }

    if (overrun_recorded && elapsed - last_wait_notice_ms >= 1000) {
      last_wait_notice_ms = elapsed;
      Serial.printf("[display] still waiting for framebuffer-reuse callback: %lu ms; no flush_ready\n",
                    (unsigned long)elapsed);
    }

    // Wake in short intervals so the diagnostic can report a prolonged wait.
    // No timeout path releases the source framebuffer.
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(20));
  }
}

static void disp_flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
  (void)area;
  const uint32_t started_ms = millis();
  if (!lv_display_flush_is_last(disp)) {
    lv_display_flush_ready(disp);
    return;
  }
  // Discard obsolete wake-ups before submitting. Arm the target only after
  // draw_bitmap returns: an event racing with submission may then cause one
  // extra frame of waiting, but can never release the source buffer too early.
  ulTaskNotifyTake(pdTRUE, 0);
  const esp_err_t err = esp_lcd_panel_draw_bitmap(rgb_panel, 0, 0, LCD_H_RES, LCD_V_RES, px);
  if (err != ESP_OK) {
    portENTER_CRITICAL(&display_completion_mux);
    ++display_flush_error_count;
    display_flush_submit_failed = true;
    display_flush_completion_target = 0;
    portEXIT_CRITICAL(&display_completion_mux);
    Serial.printf("[display] framebuffer submit failed: %s\n", esp_err_to_name(err));
    if (lvgl_task_handle) xTaskNotifyGive(lvgl_task_handle);
    return;
  }
  portENTER_CRITICAL(&display_completion_mux);
  display_flush_completion_target = display_completion_seq + 1;
  display_flush_submit_failed = false;
  portEXIT_CRITICAL(&display_completion_mux);
  const uint32_t elapsed = millis() - started_ms;
  portENTER_CRITICAL(&display_completion_mux);
  ++display_flush_count;
  if (elapsed > display_flush_max_submit_ms) display_flush_max_submit_ms = elapsed;
  portEXIT_CRITICAL(&display_completion_mux);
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

static void backlight(uint8_t) {
  // Diagnostic-only: hold the active-high backlight on; do not run PWM.
  digitalWrite(2, HIGH);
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

  // Diagnostic-only: constant HIGH isolates backlight PWM from image tearing.
  pinMode(2, OUTPUT);
  digitalWrite(2, HIGH);
}

static void bring_up_display() {
  // Native ESP-IDF RGB pipeline with two full-screen PSRAM framebuffers.
  // Keep Build #329's 15 MHz PCLK and the existing Basic V3 sync timings.
  esp_lcd_rgb_panel_config_t cfg = {};
  cfg.clk_src = LCD_CLK_SRC_PLL160M;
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

  ESP_ERROR_CHECK(esp_lcd_new_rgb_panel(&cfg, &rgb_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_reset(rgb_panel));
  ESP_ERROR_CHECK(esp_lcd_panel_init(rgb_panel));

  lv_init();
  lv_tick_set_cb(tick_ms);

  void *fb1 = nullptr;
  void *fb2 = nullptr;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_get_frame_buffer(rgb_panel, 2, &fb1, &fb2));
  if (!fb1 || !fb2) {
    Serial.println("[display] RGB framebuffer allocation returned null");
    abort();
  }
  const size_t framebuffer_size = LCD_H_RES * LCD_V_RES * sizeof(uint16_t);
  memset(fb1, 0, framebuffer_size);
  memset(fb2, 0, framebuffer_size);

  lv_display_t *d = lv_display_create(LCD_H_RES, LCD_V_RES);
  lv_display_set_user_data(d, rgb_panel);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  lv_display_set_flush_cb(d, disp_flush);
  lv_display_set_flush_wait_cb(d, disp_flush_wait);
  lv_display_set_buffers(d, fb1, fb2, framebuffer_size, LV_DISPLAY_RENDER_MODE_DIRECT);

  esp_lcd_rgb_panel_event_callbacks_t callbacks = {};
  callbacks.on_vsync = on_display_vsync;
  callbacks.on_frame_buf_complete = on_frame_buf_complete;
  ESP_ERROR_CHECK(esp_lcd_rgb_panel_register_event_callbacks(rgb_panel, &callbacks, d));
  Serial.printf("[display] esp_lcd RGB ready, %ux%u, RGB565, PCLK=15MHz, dual framebuffer\n",
                (unsigned)LCD_H_RES, (unsigned)LCD_V_RES);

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

static char wait_for_diagnostic_stage() {
  Serial.println("[diag] Send one phase letter in Serial Monitor: A, B, C, or D.");
  Serial.println("[diag] A=offline, B=Wi-Fi only, C=BLE only, D=Wi-Fi+BLE. Reboot between phases.");
  uint32_t last_prompt_ms = millis();
  for (;;) {
    while (Serial.available() > 0) {
      char c = (char)Serial.read();
      if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
      if (c == 'A' || c == 'B' || c == 'C' || c == 'D') return c;
    }
    if (millis() - last_prompt_ms >= 5000) {
      Serial.println("[diag] Waiting for phase A/B/C/D...");
      last_prompt_ms = millis();
    }
    delay(10);
  }
}

static const char *wifi_state_name(net::Wifi s) {
  switch (s) {
    case net::Wifi::Connecting: return "CONNECTING";
    case net::Wifi::Connected: return "CONNECTED";
    case net::Wifi::WrongPassword: return "WRONG_PASSWORD";
    case net::Wifi::NotFound: return "NOT_FOUND";
    default: return "OFF";
  }
}

static const char *ble_state_name(LinkState s) {
  switch (s) {
    case LinkState::Scanning: return "SCANNING";
    case LinkState::Connecting: return "CONNECTING";
    case LinkState::Connected: return "CONNECTED";
    default: return "IDLE";
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("\\nxBloom Panel %s starting\\n", FW_VERSION);
  bring_up_power_and_touch();
  bring_up_display();

  diagnostic_stage = wait_for_diagnostic_stage();
  diagnostic_wifi_enabled = diagnostic_stage == 'B' || diagnostic_stage == 'D';
  diagnostic_ble_enabled = diagnostic_stage == 'C' || diagnostic_stage == 'D';

  // Load saved panel preferences in every phase. In A/C, the Wi-Fi radio and
  // network task remain disabled; B/D start the normal saved-network flow.
  net::begin(diagnostic_wifi_enabled);
  // Cloud is intentionally not started in any phase.
  ui::begin();
  if (diagnostic_ble_enabled) ble_link::begin();

  Serial.printf("[diag] PHASE=%c WIFI=%s BLE=%s CLOUD=OFF GPIO2=HIGH PCLK=15MHz CLK=PLL160M\\n",
                diagnostic_stage,
                diagnostic_wifi_enabled ? "ON" : "OFF",
                diagnostic_ble_enabled ? "ON" : "OFF");
  Serial.printf("[diag] service-state WIFI=%s BLE=%s CLOUD=OFF\\n",
                wifi_state_name(net::state()), ble_state_name(ble_link::state()));
  Serial.printf("[mem] internal_free=%u internal_largest=%u psram_free=%u\\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  Serial.println("[diag] ready; keep this phase running and save its Serial log before rebooting.");
}

void loop() {
  static uint32_t last_diag_ms = 0;
  const uint32_t now_ms = millis();
  if (now_ms - last_diag_ms >= 5000) {
    last_diag_ms = now_ms;
    uint32_t completed, vsyncs, max_vsync_interval_us, late_vsyncs;
    uint32_t max_frame_interval_us, late_frames, flushes, errors;
    uint32_t max_submit_ms, wait_count, max_wait_ms, wait_overruns, max_overrun_ms, max_handler_ms;
    portENTER_CRITICAL(&display_completion_mux);
    completed = display_frame_complete_count;
    vsyncs = display_vsync_count;
    max_vsync_interval_us = display_vsync_max_interval_us;
    late_vsyncs = display_vsync_late_count;
    max_frame_interval_us = display_frame_max_interval_us;
    late_frames = display_frame_late_count;
    flushes = display_flush_count;
    errors = display_flush_error_count;
    max_submit_ms = display_flush_max_submit_ms;
    wait_count = display_flush_wait_count;
    max_wait_ms = display_flush_max_wait_ms;
    wait_overruns = display_flush_wait_overrun_count;
    max_overrun_ms = display_flush_wait_overrun_max_ms;
    max_handler_ms = display_lvgl_max_handler_ms;
    const uint32_t flush_fault = display_flush_fault_latched ? 1U : 0U;
    display_frame_complete_count = 0;
    display_vsync_count = 0;
    display_vsync_max_interval_us = 0;
    display_vsync_late_count = 0;
    display_frame_max_interval_us = 0;
    display_frame_late_count = 0;
    display_flush_count = 0;
    display_flush_error_count = 0;
    display_flush_max_submit_ms = 0;
    display_flush_wait_count = 0;
    display_flush_max_wait_ms = 0;
    display_flush_wait_overrun_count = 0;
    display_flush_wait_overrun_max_ms = 0;
    display_lvgl_max_handler_ms = 0;
    portEXIT_CRITICAL(&display_completion_mux);

    Serial.printf("[diag] phase=%c wifi_enabled=%u wifi_state=%s ble_enabled=%u ble_state=%s cloud=OFF vsync=%u max_vsync_gap_us=%u late_vsync=%u frame_reusable=%u max_frame_gap_us=%u late_frame_gaps=%u frame_submit=%u submit_errors=%u max_submit_ms=%u flush_waits=%u max_wait_ms=%u wait_overruns_100ms=%u max_overrun_ms=%u max_lvgl_ms=%u flush_fault=%u internal_free=%u internal_largest=%u psram_free=%u\\n",
                  diagnostic_stage, diagnostic_wifi_enabled ? 1U : 0U, wifi_state_name(net::state()),
                  diagnostic_ble_enabled ? 1U : 0U, ble_state_name(ble_link::state()),
                  vsyncs, max_vsync_interval_us, late_vsyncs, completed, max_frame_interval_us, late_frames,
                  flushes, errors, max_submit_ms, wait_count, max_wait_ms, wait_overruns, max_overrun_ms,
                  max_handler_ms, flush_fault,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
  }

  ui::tick();
  lvgl_task_handle = xTaskGetCurrentTaskHandle();
  const uint32_t lvgl_started_ms = millis();
  lv_timer_handler();
  const uint32_t lvgl_elapsed_ms = millis() - lvgl_started_ms;
  portENTER_CRITICAL(&display_completion_mux);
  if (lvgl_elapsed_ms > display_lvgl_max_handler_ms) display_lvgl_max_handler_ms = lvgl_elapsed_ms;
  portEXIT_CRITICAL(&display_completion_mux);
  delay(2);
}
