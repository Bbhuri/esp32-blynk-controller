#include "settings.h"

#include <Preferences.h>

namespace settings {

namespace {
Settings current_ = defaults();
const char* kNamespace = "ctrl";
}  // namespace

Settings defaults() {
  Settings s;
  s.fanOnTempC = 36.0f;
  s.fanOffTempC = 33.0f;
  s.pumpOnHumidityPct = 35.0f;
  s.pumpOffHumidityPct = 40.0f;
  return s;
}

void load() {
  Preferences prefs;
  prefs.begin(kNamespace, true);
  Settings d = defaults();
  current_.fanOnTempC = prefs.getFloat("fanOn", d.fanOnTempC);
  current_.fanOffTempC = prefs.getFloat("fanOff", d.fanOffTempC);
  current_.pumpOnHumidityPct = prefs.getFloat("pumpOn", d.pumpOnHumidityPct);
  current_.pumpOffHumidityPct = prefs.getFloat("pumpOff", d.pumpOffHumidityPct);
  prefs.end();
  if (!isValid(current_)) current_ = d;  // ค่าในแฟลชเพี้ยน -> กลับไปค่าเริ่มต้น
}

const Settings& current() { return current_; }

bool isValid(const Settings& s) {
  return s.fanOffTempC < s.fanOnTempC && s.pumpOnHumidityPct < s.pumpOffHumidityPct && s.fanOnTempC < 80.0f &&
         s.fanOffTempC > -10.0f && s.pumpOnHumidityPct >= 0.0f && s.pumpOffHumidityPct <= 100.0f;
}

bool apply(const Settings& candidate) {
  if (!isValid(candidate)) return false;
  current_ = candidate;
  Preferences prefs;
  prefs.begin(kNamespace, false);
  prefs.putFloat("fanOn", current_.fanOnTempC);
  prefs.putFloat("fanOff", current_.fanOffTempC);
  prefs.putFloat("pumpOn", current_.pumpOnHumidityPct);
  prefs.putFloat("pumpOff", current_.pumpOffHumidityPct);
  prefs.end();
  return true;
}

}  // namespace settings
