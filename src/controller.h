// ตัวต่อระหว่างแกนควบคุม (lib/gl_core) กับฮาร์ดแวร์: อ่านเซนเซอร์ -> ตัดสินใจ -> สั่งรีเลย์
// กฎทั้งหมดอยู่ใน gl::Control (ทดสอบบน Mac) ที่นี่มีแค่การส่งค่าเข้าและนำผลไปสั่งรีเลย์
#pragma once

#include "cabinet.h"
#include "config_model.h"
#include "panel.h"
#include "settings.h"

namespace controller {

void begin();   // โหลดค่าตั้ง กู้สถานะหยุดฉุกเฉิน/พักปั๊มหลังไฟดับ
void update();  // เรียกใน loop() บ่อยๆ: ถึงรอบ (kSensorPollIntervalMs) แล้วอ่านเซนเซอร์และสั่งรีเลย์ให้เอง

// ผู้ใช้แก้เกณฑ์จากหน้าตู้/เว็บในตู้ ผ่านการตรวจแล้วบันทึกและใช้ทันที คืน false ถ้าไม่ผ่าน
bool applyThresholds(const Settings& candidate);

// แก้ค่าตั้งเต็ม (เกณฑ์ เวลารดน้ำ เวลาปั๊ม) จากหน้าตู้ ผ่านการตรวจแล้วบันทึกและซิงก์ คืน false ถ้าไม่ผ่าน
const gl::Config& currentConfig();
bool applyConfig(const gl::Config& candidate);

// สถานะสำหรับแสดงบนจอ
const char* modeText();       // "Auto" / "Manual" / "Rest" / "E-STOP" (ภาษาอังกฤษ เพราะ LCD ไม่มีอักษรไทย)
bool serverOnline();          // เซิร์ฟเวอร์ออนไลน์ผ่าน MQTT

// สั่งพัดลม/ปั๊มจากปุ่มหน้าตู้ สั่งรีเลย์ทันที คืนเหตุผลถ้าถูกปฏิเสธ (หยุดฉุกเฉิน หรืออยู่ในช่วงพัก)
gl::ManualResult manualCommand(gl::Actuator who, gl::ManualAction action);
void fillPanelView(gl::PanelView& view);  // ส่วนที่มาจากกฎควบคุม (พัดลม ปั๊ม หยุดฉุกเฉิน)

// ตั้งหรือยกเลิกหยุดฉุกเฉินจากหน้าตู้ (บันทึกให้รอดหลังไฟดับ)
void setEstop(bool on);
bool estopActive();

}  // namespace controller
