#include "panel_language.h"

#include <Preferences.h>

namespace panel_language {
namespace {
Preferences prefs;
Language current = Language::English;
bool ready = false;
constexpr const char *NAMESPACE = "panel_ui";
constexpr const char *KEY_LANGUAGE = "lang";
}  // namespace

bool begin() {
  ready = prefs.begin(NAMESPACE, false);
  if (!ready) {
    current = Language::English;
    return false;
  }
  const uint8_t stored = prefs.getUChar(KEY_LANGUAGE, 0);
  current = stored == static_cast<uint8_t>(Language::Arabic)
                ? Language::Arabic
                : Language::English;
  return true;
}

Language get() {
  return current;
}

bool set(Language language) {
  if (language != Language::English && language != Language::Arabic) return false;
  current = language;
  if (!ready) {
    ready = prefs.begin(NAMESPACE, false);
    if (!ready) return false;
  }
  return prefs.putUChar(KEY_LANGUAGE, static_cast<uint8_t>(language)) == 1;
}

const char *code(Language language) {
  return language == Language::Arabic ? "ar" : "en";
}

}  // namespace panel_language
