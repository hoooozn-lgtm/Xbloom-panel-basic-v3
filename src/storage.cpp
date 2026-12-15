#include "panel_storage.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>

namespace storage {

bool begin() {
  Preferences state;
  if (!state.begin("panel_fs", false)) {
    Serial.println("[storage] cannot open filesystem state");
    return false;
  }
  const bool initialized = state.getBool("initialized", false);
  state.end();

  if (LittleFS.begin(false, "/fs", 5, "spiffs")) {
    if (!initialized) {
      if (!state.begin("panel_fs", false)) return false;
      const bool marked = state.putBool("initialized", true);
      state.end();
      if (!marked) return false;
    }
    return true;
  }

  // Format only on the first boot. If a previously initialized filesystem
  // fails to mount, preserve it for recovery instead of silently erasing data.
  if (initialized) {
    Serial.println("[storage] mount failed; refusing to format existing data");
    return false;
  }
  Serial.println("[storage] first-use filesystem format");
  if (!LittleFS.format() || !LittleFS.begin(false, "/fs", 5, "spiffs")) return false;
  if (!state.begin("panel_fs", false)) return false;
  const bool marked = state.putBool("initialized", true);
  state.end();
  return marked;
}

bool read(const char *path, std::string &out) {
  if (!path) return false;
  File f = LittleFS.open(path, "r");
  if (!f) return false;

  const size_t size = f.size();
  out.clear();
  if (size == 0) {
    f.close();
    return true;
  }

  out.resize(size);
  const size_t n = f.read(reinterpret_cast<uint8_t *>(&out[0]), size);
  f.close();
  if (n != size) {
    out.clear();
    return false;
  }
  return true;
}

bool write(const char *path, const std::string &data) {
  if (!path || !*path) return false;

  const std::string target(path);
  const std::string tmp = target + ".tmp";
  const std::string backup = target + ".bak";

  LittleFS.remove(tmp.c_str());
  File f = LittleFS.open(tmp.c_str(), "w");
  if (!f) return false;

  const bool written = data.empty() ||
      f.write(reinterpret_cast<const uint8_t *>(data.data()), data.size()) == data.size();
  f.flush();
  f.close();
  if (!written) {
    LittleFS.remove(tmp.c_str());
    return false;
  }

  // Keep the previous good file until the replacement has been renamed in.
  const bool had_original = LittleFS.exists(target.c_str());
  LittleFS.remove(backup.c_str());
  if (had_original && !LittleFS.rename(target.c_str(), backup.c_str())) {
    LittleFS.remove(tmp.c_str());
    return false;
  }

  if (!LittleFS.rename(tmp.c_str(), target.c_str())) {
    if (had_original) LittleFS.rename(backup.c_str(), target.c_str());
    LittleFS.remove(tmp.c_str());
    return false;
  }

  if (had_original) LittleFS.remove(backup.c_str());
  return true;
}

}  // namespace storage
