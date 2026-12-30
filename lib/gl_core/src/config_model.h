// ค่าตั้งของระบบควบคุม (ตรงกับ Config ของเซิร์ฟเวอร์) ไม่พึ่ง Arduino จึงทดสอบบน Mac ได้
#pragma once

#include <stdint.h>

namespace gl {

constexpr int kMaxWaterTimes = 6;

struct Config {
  float fanOnTempC;
  float fanOffTempC;
  float pumpOnHumidityPct;
  float pumpOffHumidityPct;
  uint8_t waterCount;                // จำนวนเวลารดน้ำที่ใช้ (0 = ปิดการรดตามเวลา)
  uint16_t waterTimes[kMaxWaterTimes];  // นาทีของวัน 0..1439 เรียงจากน้อยไปมาก ไม่ซ้ำ
  float waterMinutes;
  float maxRunMinutes;
  float restMinutes;
  uint16_t checkSeconds;             // อ่านเซนเซอร์ทุกกี่วินาที (กฎตัดสินทุก 1 วินาทีเสมอ)
  uint16_t recordSeconds;            // บันทึกค่าเซนเซอร์ทุกกี่วินาที
  uint16_t manualMinutes;            // คำสั่งจากผู้ใช้มีผลกี่นาที (เซิร์ฟเวอร์ใส่ลงในคำสั่ง)
  uint16_t lostRounds;               // อ่านไม่ได้กี่รอบติดจึงถือว่าเซนเซอร์เสีย
  uint16_t fanRestSeconds;           // พัดลมปิดแล้วต้องพักกี่วินาทีก่อนเปิดใหม่ (0 = ไม่พัก)
  float fanMaxRunMinutes;            // พัดลมเปิดต่อเนื่องได้กี่นาทีก่อนปิดพัก (0 = ไม่จำกัด)
  float fanCutRestMinutes;           // พักกี่นาทีหลังถูกปิดเพราะเปิดครบเวลา
  uint64_t updatedAtMs;              // เวลา (epoch ms) ที่แก้ล่าสุด ใช้ตัดสินว่าใครแก้ล่าสุด 0 = ค่าเริ่มต้น
};

Config defaultConfig();
bool sameConfig(const Config& a, const Config& b);  // เทียบทีละช่อง (ไม่เทียบไบต์ว่างในโครงสร้าง)

// ตรวจกฎเดียวกับเซิร์ฟเวอร์ คืน nullptr ถ้าผ่าน ไม่งั้นคืนข้อความสาเหตุ
const char* validate(const Config& config);

// เรียงเวลารดน้ำและตัดตัวซ้ำ (เรียกก่อน validate เมื่อรับค่ามาจากข้างนอก)
void normalizeWaterTimes(Config& config);

// "07:00" -> 420 คืน -1 ถ้ารูปแบบผิด
int parseClock(const char* text);

}  // namespace gl
