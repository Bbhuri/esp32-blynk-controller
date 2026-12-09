// รีเลย์พัดลมและปั๊ม (active-low) ที่เดียวที่แตะขารีเลย์ ส่วนอื่นเรียกผ่านฟังก์ชันนี้
#pragma once

namespace relays {

void begin();  // ตั้งขาเป็น OUTPUT และสั่ง "ปิด" ทั้งสองตัวทันที
void setFan(bool on);
void setPump(bool on);
bool fanIsOn();
bool pumpIsOn();
void allOff();

}  // namespace relays
