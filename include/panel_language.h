// Persistent UI language preference. The UI can build on this without changing
// BLE, Wi-Fi, display timing, or the existing xBloom account session.
#pragma once

#include <stdint.h>

namespace panel_language {

enum class Language : uint8_t {
  English = 0,
  Arabic = 1,
};

// Load the saved preference. Defaults to English on first boot.
bool begin();
Language get();
bool set(Language language);
const char *code(Language language);

}  // namespace panel_language
