#include <Arduino.h>
#include <Wire.h>

#include "touch.h"

namespace {
constexpr uint8_t PCA9557_ADDRESS = 0x18;
constexpr uint8_t PCA9557_OUTPUT = 0x01;
constexpr uint8_t PCA9557_CONFIG = 0x03;
constexpr uint8_t GT911_ADDRESSES[] = {0x5D, 0x14};
constexpr uint16_t GT911_POINT_INFO = 0x814E;
constexpr uint16_t GT911_FIRST_POINT = 0x814F;
constexpr uint16_t GT911_PRODUCT_ID = 0x8140;

uint8_t gt911_address = 0;

bool expander_read(uint8_t reg, uint8_t &value) {
  Wire.beginTransmission(PCA9557_ADDRESS);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(PCA9557_ADDRESS, static_cast<uint8_t>(1)) != 1) return false;
  value = Wire.read();
  return true;
}

bool expander_write(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(PCA9557_ADDRESS);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool gt911_read_at(uint8_t address, uint16_t reg, uint8_t *data, size_t size) {
  Wire.beginTransmission(address);
  Wire.write(highByte(reg));
  Wire.write(lowByte(reg));
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(address, size) != size) return false;
  for (size_t i = 0; i < size; ++i) data[i] = Wire.read();
  return true;
}

bool gt911_read(uint16_t reg, uint8_t *data, size_t size) {
  return gt911_address && gt911_read_at(gt911_address, reg, data, size);
}

bool gt911_clear_status() {
  Wire.beginTransmission(gt911_address);
  Wire.write(highByte(GT911_POINT_INFO));
  Wire.write(lowByte(GT911_POINT_INFO));
  Wire.write(0);
  return Wire.endTransmission() == 0;
}

bool touch_reset() {
  // Exact PCA9557 sequence from Elecrow's official V3.0 PlatformIO driver.
  if (!expander_write(PCA9557_CONFIG, 0xFC)) return false;
  uint8_t output = 0;
  if (!expander_read(PCA9557_OUTPUT, output)) return false;
  if (!expander_write(PCA9557_OUTPUT, output & 0xFC)) return false;
  delay(20);
  uint8_t released = 0;
  if (!expander_read(PCA9557_OUTPUT, released)) return false;
  if (!expander_write(PCA9557_OUTPUT, released | 0x01)) return false;
  delay(100);
  uint8_t final_config = 0;
  if (!expander_read(PCA9557_CONFIG, final_config)) return false;
  if (!expander_write(PCA9557_CONFIG, final_config | 0x02)) return false;
  return true;
}
}

void touch_prepare() {
  if (!touch_reset()) {
    Serial.println("[touch] ERROR: PCA9557 reset sequence failed at 0x18");
  } else {
    Serial.println("[touch] PCA9557 V3.0 reset sequence complete");
  }
}

void touch_init() {
  gt911_address = 0;
  uint8_t product_id[4] = {};
  for (uint8_t address : GT911_ADDRESSES) {
    if (gt911_read_at(address, GT911_PRODUCT_ID, product_id, sizeof(product_id))) {
      gt911_address = address;
      Serial.printf("[touch] GT911 detected at 0x%02X, product ID %.4s\\n",
                    address, reinterpret_cast<const char *>(product_id));
      return;
    }
  }
  Serial.println("[touch] ERROR: GT911 not detected at 0x5D or 0x14");
}

bool touch_read_point(int16_t &x, int16_t &y) {
  static uint32_t last_diag_ms = 0;
  uint8_t status = 0;
  const bool status_ok = gt911_address && gt911_read(GT911_POINT_INFO, &status, 1);
  if (!status_ok) {
    if (millis() - last_diag_ms >= 1000) {
      last_diag_ms = millis();
      Serial.printf("[touch-diag] address=0x%02X status-read=FAIL\\n", gt911_address);
    }
    return false;
  }

  bool pressed = false;
  uint16_t raw_x = 0, raw_y = 0;
  if (status & 0x80) {
    const uint8_t count = status & 0x0F;
    uint8_t point[7] = {};
    const bool point_ok = count > 0 && count <= 5 &&
                          gt911_read(GT911_FIRST_POINT, point, sizeof(point));
    const bool clear_ok = gt911_clear_status();
    if (point_ok) {
      raw_x = static_cast<uint16_t>(point[1] | (point[2] << 8));
      raw_y = static_cast<uint16_t>(point[3] | (point[4] << 8));
      x = constrain(raw_x, 0, 799);
      y = constrain(raw_y, 0, 479);
      pressed = true;
    } else if (count > 0) {
      Serial.println("[touch] ERROR: fresh frame reported points but point data read failed");
    }
    if (!clear_ok) Serial.println("[touch] ERROR: failed to acknowledge GT911 frame");
  }

  if (millis() - last_diag_ms >= 500) {
    last_diag_ms = millis();
    Serial.printf("[touch-diag] address=0x%02X status=0x%02X fresh=%u count=%u pressed=%u raw_x=%u raw_y=%u\\n",
                  gt911_address, status, (status >> 7) & 1, status & 0x0F,
                  pressed ? 1U : 0U, raw_x, raw_y);
  }
  return pressed;
}
