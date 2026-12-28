#include <assert.h>
#include <stddef.h>
#include <string.h>
#include "text_entry_utf8.h"

using panel_text::display_cursor;
using panel_text::utf8_count;
using panel_text::utf8_next;
using panel_text::utf8_prev;

static void test_real_arabic_words() {
  const char *words[] = {
      "الإعدادات", "الآن", "السلام عليكم", "صلاة", "إسلام",
      "هدى", "مدرسة", "أحمد", "إيمان", "مسؤول",
      "افتح الإعدادات الآن Wi-Fi 123"
  };
  for (const char *word : words) {
    const size_t bytes = strlen(word);
    assert(utf8_count(word) > 0);
    assert(utf8_next(word, 0) > 0);
    assert(utf8_prev(word, bytes) < bytes);
    // Rendering/cursor mapping must never rewrite the original UTF-8 bytes.
    char raw[128];
    assert(bytes < sizeof(raw));
    memcpy(raw, word, bytes + 1);
    (void)display_cursor(raw, bytes);
    assert(strcmp(raw, word) == 0);
  }
}

static void test_lam_alef_cursor_mapping() {
  const char *forms[] = {"لا", "لآ", "لأ", "لإ"};
  for (const char *form : forms) {
    const size_t lam_end = utf8_next(form, 0);
    const size_t word_end = strlen(form);
    assert(utf8_count(form) == 2);
    assert(display_cursor(form, lam_end) == 1);
    assert(display_cursor(form, word_end) == 1);
    assert(display_cursor(form, word_end, true) == 2);
  }

  const char *embedded = "الإعدادات";
  const size_t end = strlen(embedded);
  assert(display_cursor(embedded, end) == 8);
}

static void test_utf8_cursor_boundaries() {
  const char *text = "سلا123";
  size_t p = strlen(text);
  int count = utf8_count(text);
  assert(count == 6);
  for (int i = 0; i < count; ++i) p = utf8_prev(text, p);
  assert(p == 0);
  for (int i = 0; i < count; ++i) p = utf8_next(text, p);
  assert(p == strlen(text));
}

int main() {
  test_real_arabic_words();
  test_lam_alef_cursor_mapping();
  test_utf8_cursor_boundaries();
  return 0;
}
