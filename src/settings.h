// ค่าตั้งของตู้ เก็บในแฟลช (NVS) ใช้ชนิดเดียวกับแกนควบคุม gl::Config
// ส่วน "ผู้ใช้แก้ค่า" ต้องผ่าน controller::applyThresholds() เพื่อให้ซิงก์กับเซิร์ฟเวอร์และบันทึกให้
#pragma once

#include <Arduino.h>

#include "config_model.h"

// มุมมองเฉพาะเกณฑ์ 4 ค่าที่หน้าจอตู้และเว็บในตู้แก้ได้
struct Settings {
  float fanOnTempC;          // อุณหภูมิสูงกว่านี้ -> เปิดพัดลม
  float fanOffTempC;         // อุณหภูมิต่ำกว่านี้ -> ปิดพัดลม
  float pumpOnHumidityPct;   // ความชื้นต่ำกว่านี้ -> เปิดปั๊ม
  float pumpOffHumidityPct;  // ความชื้นสูงกว่านี้ -> ปิดปั๊ม
};

namespace settings {

void load();                                // อ่านจากแฟลช (ไม่เคยบันทึก -> ค่าเริ่มต้น; ค่าเพี้ยน -> ค่าเริ่มต้น)
const gl::Config& config();                 // ค่าตั้งเต็ม ณ ตอนโหลด/บันทึกล่าสุด
const Settings& current();                  // เฉพาะเกณฑ์ 4 ค่า (ตามค่าตั้งที่บันทึกล่าสุด)
bool isValid(const Settings& candidate);    // ตรวจว่าเกณฑ์ 4 ค่าสมเหตุสมผล
gl::Config withThresholds(const gl::Config& base, const Settings& candidate);
void save(const gl::Config& config);        // บันทึกลงแฟลช (เขียนเฉพาะเมื่อค่าเปลี่ยน)

// สถานะที่ต้องรอดหลังไฟดับ
struct Runtime {
  bool estop;
  bool resting;  // ไฟดับตอนปั๊มอยู่ในช่วงพัก
  bool fanOff;   // ผู้ใช้กดปิดพัดลมค้างไว้
  bool pumpOff;  // ผู้ใช้กดปิดปั๊มค้างไว้
};
Runtime loadRuntime();
void saveEstop(bool on);
void saveResting(bool on);
void saveFanOff(bool on);
void savePumpOff(bool on);

}  // namespace settings
