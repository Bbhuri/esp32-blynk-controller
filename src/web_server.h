// เว็บเซิร์ฟเวอร์ (พอร์ต 80): หน้าหลัก, /api/status, /save, /wifi
#pragma once

namespace web_server {

void begin();         // ลงทะเบียนเส้นทางและเริ่มเซิร์ฟเวอร์
void handleClient();  // เรียกใน loop() เพื่อตอบคำขอ

}  // namespace web_server
