#include "settings.h"

#include <Preferences.h>

namespace settings {

namespace {
const char* kNamespace = "ctrl";  // key เดิม (fanOn, fanOff, pumpOn, pumpOff) คงไว้ ค่าที่เคยบันทึกยังใช้ได้
gl::Config config_ = gl::defaultConfig();
Settings view_;

void refreshView() {
  view_.fanOnTempC = config_.fanOnTempC;
  view_.fanOffTempC = config_.fanOffTempC;
  view_.pumpOnHumidityPct = config_.pumpOnHumidityPct;
  view_.pumpOffHumidityPct = config_.pumpOffHumidityPct;
}
}  // namespace

void load() {
  Preferences prefs;
  prefs.begin(kNamespace, true);
  gl::Config d = gl::defaultConfig();
  gl::Config c = d;
  c.fanOnTempC = prefs.getFloat("fanOn", d.fanOnTempC);
  c.fanOffTempC = prefs.getFloat("fanOff", d.fanOffTempC);
  c.pumpOnHumidityPct = prefs.getFloat("pumpOn", d.pumpOnHumidityPct);
  c.pumpOffHumidityPct = prefs.getFloat("pumpOff", d.pumpOffHumidityPct);
  c.waterMinutes = prefs.getFloat("waterMin", d.waterMinutes);
  c.maxRunMinutes = prefs.getFloat("maxRun", d.maxRunMinutes);
  c.restMinutes = prefs.getFloat("rest", d.restMinutes);
  if (prefs.isKey("wCount")) {
    c.waterCount = prefs.getUChar("wCount", 0);
    for (int i = 0; i < gl::kMaxWaterTimes; i++) {
      char key[4] = {'w', (char)('0' + i), 0, 0};
      c.waterTimes[i] = prefs.getUShort(key, 0);
    }
  }
  c.checkSeconds = prefs.getUShort("checkS", d.checkSeconds);
  c.recordSeconds = prefs.getUShort("recordS", d.recordSeconds);
  c.manualMinutes = prefs.getUShort("manualM", d.manualMinutes);
  c.lostRounds = prefs.getUShort("lostN", d.lostRounds);
  c.fanRestSeconds = prefs.getUShort("fanRest", d.fanRestSeconds);
  c.fanMaxRunMinutes = prefs.getFloat("fanMax", d.fanMaxRunMinutes);
  c.fanCutRestMinutes = prefs.getFloat("fanCutR", d.fanCutRestMinutes);
  c.updatedAtMs = prefs.getULong64("stamp", 0);
  prefs.end();
  config_ = (gl::validate(c) == nullptr) ? c : d;  // ค่าในแฟลชเพี้ยน -> กลับไปค่าเริ่มต้น
  refreshView();
}

const gl::Config& config() { return config_; }
const Settings& current() { return view_; }

bool isValid(const Settings& s) {
  gl::Config c = withThresholds(config_, s);
  return gl::validate(c) == nullptr;
}

gl::Config withThresholds(const gl::Config& base, const Settings& s) {
  gl::Config c = base;
  c.fanOnTempC = s.fanOnTempC;
  c.fanOffTempC = s.fanOffTempC;
  c.pumpOnHumidityPct = s.pumpOnHumidityPct;
  c.pumpOffHumidityPct = s.pumpOffHumidityPct;
  return c;
}

void save(const gl::Config& c) {
  if (gl::sameConfig(c, config_)) return;  // ไม่เปลี่ยน ไม่เขียนแฟลช (ถนอมอายุ)
  config_ = c;
  refreshView();
  Preferences prefs;
  prefs.begin(kNamespace, false);
  prefs.putFloat("fanOn", c.fanOnTempC);
  prefs.putFloat("fanOff", c.fanOffTempC);
  prefs.putFloat("pumpOn", c.pumpOnHumidityPct);
  prefs.putFloat("pumpOff", c.pumpOffHumidityPct);
  prefs.putFloat("waterMin", c.waterMinutes);
  prefs.putFloat("maxRun", c.maxRunMinutes);
  prefs.putFloat("rest", c.restMinutes);
  prefs.putUChar("wCount", c.waterCount);
  for (int i = 0; i < gl::kMaxWaterTimes; i++) {
    char key[4] = {'w', (char)('0' + i), 0, 0};
    prefs.putUShort(key, c.waterTimes[i]);
  }
  prefs.putUShort("checkS", c.checkSeconds);
  prefs.putUShort("recordS", c.recordSeconds);
  prefs.putUShort("manualM", c.manualMinutes);
  prefs.putUShort("lostN", c.lostRounds);
  prefs.putUShort("fanRest", c.fanRestSeconds);
  prefs.putFloat("fanMax", c.fanMaxRunMinutes);
  prefs.putFloat("fanCutR", c.fanCutRestMinutes);
  prefs.putULong64("stamp", c.updatedAtMs);
  prefs.end();
}

Runtime loadRuntime() {
  Preferences prefs;
  prefs.begin(kNamespace, true);
  Runtime r = {prefs.getBool("estop", false), prefs.getBool("resting", false), prefs.getBool("fanOffM", false),
               prefs.getBool("pumpOffM", false)};
  prefs.end();
  return r;
}

static void saveFlag(const char* key, bool on) {
  Preferences prefs;
  prefs.begin(kNamespace, false);
  prefs.putBool(key, on);
  prefs.end();
}
void saveEstop(bool on) { saveFlag("estop", on); }
void saveResting(bool on) { saveFlag("resting", on); }
void saveFanOff(bool on) { saveFlag("fanOffM", on); }
void savePumpOff(bool on) { saveFlag("pumpOffM", on); }

}  // namespace settings
