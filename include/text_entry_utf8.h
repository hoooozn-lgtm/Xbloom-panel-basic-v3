#pragma once

#include <stddef.h>
#include <stdint.h>

namespace panel_text {

inline size_t utf8_next(const char *s, size_t pos) {
  const unsigned char c = static_cast<unsigned char>(s[pos]);
  if (!c) return pos;
  size_t n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 :
             (c & 0xF8) == 0xF0 ? 4 : 1;
  while (n > 1 && s[pos + n - 1] == '\0') --n;
  return pos + n;
}

inline size_t utf8_prev(const char *s, size_t pos) {
  if (!pos) return 0;
  --pos;
  while (pos && ((static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80)) --pos;
  return pos;
}

inline int utf8_count(const char *s) {
  int count = 0;
  for (size_t i = 0; s[i]; i = utf8_next(s, i)) ++count;
  return count;
}

inline uint32_t decode_codepoint(const char *s, size_t pos) {
  const unsigned char a = static_cast<unsigned char>(s[pos]);
  if (a < 0x80) return a;
  if ((a & 0xE0) == 0xC0)
    return ((a & 0x1F) << 6) | (static_cast<unsigned char>(s[pos + 1]) & 0x3F);
  if ((a & 0xF0) == 0xE0)
    return ((a & 0x0F) << 12) |
           ((static_cast<unsigned char>(s[pos + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[pos + 2]) & 0x3F);
  if ((a & 0xF8) == 0xF0)
    return ((a & 0x07) << 18) |
           ((static_cast<unsigned char>(s[pos + 1]) & 0x3F) << 12) |
           ((static_cast<unsigned char>(s[pos + 2]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[pos + 3]) & 0x3F);
  return a;
}

inline bool is_lam_alef(uint32_t cp) {
  return cp == 0x0622 || cp == 0x0623 || cp == 0x0625 || cp == 0x0627;
}

// LVGL 9.1 Arabic shaping displays lam + alef as one presentation-form glyph.
// Map the raw UTF-8 cursor prefix to the corresponding displayed codepoint index.
inline int display_cursor(const char *raw, size_t cursor, bool masked = false) {
  if (masked) return utf8_count(raw);
  int count = 0;
  for (size_t i = 0; i < cursor;) {
    const size_t next = utf8_next(raw, i);
    const uint32_t cp = decode_codepoint(raw, i);
    if (cp == 0x0644 && next < cursor) {
      const size_t after_next = utf8_next(raw, next);
      if (is_lam_alef(decode_codepoint(raw, next))) {
        ++count;
        i = after_next;
        continue;
      }
    }
    ++count;
    i = next;
  }
  return count;
}

}  // namespace panel_text
