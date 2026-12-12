#include "config_model.h"

#include <string.h>

namespace gl {

Config defaultConfig() {
  Config c;
  memset(&c, 0, sizeof(c));
  c.fanOnTempC = 36.0f;
  c.fanOffTempC = 33.0f;
  c.pumpOnHumidityPct = 35.0f;
  c.pumpOffHumidityPct = 40.0f;
  c.waterCount = 2;
  c.waterTimes[0] = 7 * 60;
  c.waterTimes[1] = 16 * 60;
  c.waterMinutes = 5.0f;
  c.maxRunMinutes = 10.0f;
  c.restMinutes = 60.0f;
  return c;
}

void normalizeWaterTimes(Config& c) {
  if (c.waterCount > kMaxWaterTimes) c.waterCount = kMaxWaterTimes;
  for (int i = 1; i < c.waterCount; i++) {  // เรียงแบบ insertion (ไม่เกิน 6 ตัว)
    uint16_t key = c.waterTimes[i];
    int j = i - 1;
    while (j >= 0 && c.waterTimes[j] > key) {
      c.waterTimes[j + 1] = c.waterTimes[j];
      j--;
    }
    c.waterTimes[j + 1] = key;
  }
  int kept = 0;
  for (int i = 0; i < c.waterCount; i++) {
    if (kept == 0 || c.waterTimes[kept - 1] != c.waterTimes[i]) c.waterTimes[kept++] = c.waterTimes[i];
  }
  c.waterCount = kept;
}

const char* validate(const Config& c) {
  if (!(c.fanOnTempC > -10.0f && c.fanOnTempC < 80.0f) || !(c.fanOffTempC > -10.0f && c.fanOffTempC < 80.0f))
    return "อุณหภูมิต้องอยู่ระหว่าง -10 ถึง 80";
  if (!(c.pumpOnHumidityPct >= 0.0f && c.pumpOnHumidityPct <= 100.0f) ||
      !(c.pumpOffHumidityPct >= 0.0f && c.pumpOffHumidityPct <= 100.0f))
    return "ความชื้นต้องอยู่ระหว่าง 0 ถึง 100";
  if (!(c.fanOffTempC < c.fanOnTempC) || !(c.pumpOnHumidityPct < c.pumpOffHumidityPct)) return "ค่าปิดและค่าเปิดสลับกัน";
  if (c.waterCount > kMaxWaterTimes) return "เวลารดน้ำเกิน 6 ช่วง";
  for (int i = 0; i < c.waterCount; i++) {
    if (c.waterTimes[i] >= 1440) return "เวลารดน้ำต้องเป็นรูปแบบ HH:MM";
    if (i > 0 && c.waterTimes[i] <= c.waterTimes[i - 1]) return "เวลารดน้ำซ้ำกันหรือไม่เรียง";
  }
  if (!(c.waterMinutes > 0.0f && c.waterMinutes <= 120.0f)) return "ระยะเวลารดต้องมากกว่า 0 และไม่เกิน 120 นาที";
  if (!(c.maxRunMinutes > 0.0f && c.maxRunMinutes <= 120.0f)) return "เวลาปั๊มสูงสุดต้องมากกว่า 0 และไม่เกิน 120 นาที";
  if (!(c.restMinutes >= 0.0f && c.restMinutes <= 720.0f)) return "เวลาพักต้องอยู่ระหว่าง 0 ถึง 720 นาที";
  return nullptr;
}

int parseClock(const char* t) {
  if (!t || strlen(t) != 5 || t[2] != ':') return -1;
  static const int digits[4] = {0, 1, 3, 4};
  for (int i = 0; i < 4; i++)
    if (t[digits[i]] < '0' || t[digits[i]] > '9') return -1;
  int h = (t[0] - '0') * 10 + (t[1] - '0');
  int m = (t[3] - '0') * 10 + (t[4] - '0');
  return (h > 23 || m > 59) ? -1 : h * 60 + m;
}

}  // namespace gl
