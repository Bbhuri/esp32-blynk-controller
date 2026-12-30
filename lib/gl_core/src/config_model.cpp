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
  c.checkSeconds = 10;
  c.recordSeconds = 60;
  c.manualMinutes = 5;
  c.lostRounds = 3;
  c.fanRestSeconds = 60;
  c.fanMaxRunMinutes = 60.0f;
  c.fanCutRestMinutes = 5.0f;
  return c;
}

bool sameConfig(const Config& a, const Config& b) {
  if (a.waterCount != b.waterCount) return false;
  for (int i = 0; i < a.waterCount && i < kMaxWaterTimes; i++)
    if (a.waterTimes[i] != b.waterTimes[i]) return false;
  return a.fanOnTempC == b.fanOnTempC && a.fanOffTempC == b.fanOffTempC &&
         a.pumpOnHumidityPct == b.pumpOnHumidityPct && a.pumpOffHumidityPct == b.pumpOffHumidityPct &&
         a.waterMinutes == b.waterMinutes && a.maxRunMinutes == b.maxRunMinutes && a.restMinutes == b.restMinutes &&
         a.checkSeconds == b.checkSeconds && a.recordSeconds == b.recordSeconds &&
         a.manualMinutes == b.manualMinutes && a.lostRounds == b.lostRounds &&
         a.fanRestSeconds == b.fanRestSeconds &&
         a.fanMaxRunMinutes == b.fanMaxRunMinutes && a.fanCutRestMinutes == b.fanCutRestMinutes && a.updatedAtMs == b.updatedAtMs;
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
  if (c.checkSeconds < 2 || c.checkSeconds > 60) return "รอบอ่านเซนเซอร์ต้องอยู่ระหว่าง 2 ถึง 60 วินาที";
  if (c.recordSeconds < 5 || c.recordSeconds > 3600) return "รอบบันทึกต้องอยู่ระหว่าง 5 ถึง 3600 วินาที";
  if (c.recordSeconds < c.checkSeconds) return "รอบบันทึกต้องไม่ถี่กว่ารอบอ่านเซนเซอร์";
  if (c.manualMinutes < 1 || c.manualMinutes > 120) return "เวลาคำสั่งต้องอยู่ระหว่าง 1 ถึง 120 นาที";
  if (c.lostRounds < 1 || c.lostRounds > 10) return "จำนวนรอบที่ถือว่าเสียต้องอยู่ระหว่าง 1 ถึง 10";
  if (c.fanRestSeconds > 600) return "เวลาพักพัดลมต้องอยู่ระหว่าง 0 ถึง 600 วินาที";
  if (!(c.fanMaxRunMinutes >= 0.0f && c.fanMaxRunMinutes <= 1440.0f)) return "เวลาพัดลมเปิดต่อเนื่องต้องอยู่ระหว่าง 0 ถึง 1440 นาที";
  if (!(c.fanCutRestMinutes > 0.0f && c.fanCutRestMinutes <= 60.0f)) return "เวลาพักพัดลมหลังเปิดครบเวลาต้องมากกว่า 0 และไม่เกิน 60 นาที";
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
