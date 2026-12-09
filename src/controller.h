// ตรรกะควบคุมพัดลม/ปั๊ม: อ่านเซนเซอร์ทุกรอบเวลา แล้วตัดสินใจ (มี hysteresis + โหมดปลอดภัย)
#pragma once

namespace controller {

// เรียกใน loop() บ่อยๆ: ถึงรอบ (kSensorPollIntervalMs) แล้วจะอ่านเซนเซอร์และสั่งรีเลย์ให้เอง
void update();

}  // namespace controller
