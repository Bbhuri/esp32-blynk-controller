// ตัวควบคุมอุณหภูมิ/ความชื้น (เขียนใหม่) - เว็บในตัว ไม่ใช้คลาวด์
// main.cpp ทำหน้าที่ลำดับเริ่มต้นกับวนลูปเท่านั้น ตรรกะอยู่ในโมดูล (ดู CODE_EXPLAINED.md):
//   config      ค่าคงที่/ขา        settings    เกณฑ์ที่ผู้ใช้ตั้ง (เก็บในแฟลช)
//   relays      รีเลย์ พัดลม/ปั๊ม   xymd02      ไดรเวอร์เซนเซอร์ Modbus
//   sensors     หลายเซนเซอร์ + median   controller  ตรรกะควบคุม + โหมดปลอดภัย
//   wifi_service  Wi-Fi ไม่บล็อก    web_server / web_pages  หน้าเว็บ
//   buttons / lcd_display / menu  ปุ่มและจอหน้าตู้

#include <Arduino.h>
#include <esp_task_wdt.h>

#include "buttons.h"
#include "controller.h"
#include "lcd_display.h"
#include "menu.h"
#include "mqtt_link.h"
#include "relays.h"
#include "sensors.h"
#include "settings.h"
#include "time_sync.h"
#include "web_server.h"
#include "wifi_service.h"

void setup() {
  relays::begin();  // ปิดรีเลย์ก่อนเสมอ (ไฟกลับมาก็เริ่มจากปิด)

  Serial.begin(115200);
  controller::begin();  // โหลดค่าตั้ง + กู้สถานะหลังไฟดับ
  buttons::begin();

  lcd_display::begin();
  lcd_display::printLine(0, "Controller starting");
  lcd_display::printLine(1, "Scanning sensors...");

  sensors::begin();
  sensors::scan();

  wifi_service::begin();  // ไม่รอ ไม่บล็อก
  time_sync::begin();     // ขอเวลา NTP เมื่อ Wi-Fi ต่อได้
  mqtt_link::begin();     // ต่อ broker เมื่อมีเครือข่าย (ถ้าตั้งที่อยู่ไว้)
  web_server::begin();
  menu::begin();

  // ถ้าลูปหลักค้างเกิน 30 วินาที ให้รีบูต (รีเลย์เริ่มจากปิดเสมอ)
  esp_task_wdt_init(30, true);
  esp_task_wdt_add(nullptr);
}

void loop() {
  esp_task_wdt_reset();
  web_server::handleClient();
  menu::update();
  wifi_service::update();
  controller::update();
}
