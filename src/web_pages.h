// หน้า HTML ที่ฝังในเฟิร์มแวร์ (เก็บในแฟลช ไม่กิน RAM)
// id/name ของช่องกรอกในหน้าหลัก ต้องตรงกับ key ของ "cfg" ใน /api/status และชื่อ field ของ POST /save:
//   fanOnTemp, fanOffTemp, pumpOnHum, pumpOffHum
#pragma once

namespace web_pages {

extern const char kMainPage[];   // หน้าหลัก: ค่าปัจจุบัน + สถานะ + ฟอร์มตั้งเกณฑ์
extern const char kWifiPage[];   // หน้าตั้งค่า Wi-Fi

}  // namespace web_pages
