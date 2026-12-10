"""กฎควบคุมของตู้ (ต้นแบบก่อนย้ายไปเขียนใน C++) ไม่มี I/O จึงทดสอบได้ตรงๆ

ลำดับความสำคัญ: หยุดฉุกเฉิน > ตัดปั๊มตามเวลา > คำสั่งผู้ใช้ > กฎอัตโนมัติ
ถ้าเซนเซอร์เสียทั้งหมด: ปิดพัดลม แต่ปั๊มยังรดตามเวลาเช้า-เย็น
"""
from dataclasses import dataclass, field

DEFAULT_CONFIG = {
    "fan_on_temp": 36.0,
    "fan_off_temp": 33.0,
    "pump_on_hum": 35.0,
    "pump_off_hum": 40.0,
    "water_times": ["07:00", "16:00"],
    "water_minutes": 5.0,
    "max_run_minutes": 10.0,
    "rest_minutes": 60.0,
}


@dataclass
class Controller:
    config: dict = field(default_factory=lambda: dict(DEFAULT_CONFIG))
    estop: bool = False
    fan: bool = False
    pump: bool = False
    manual: dict = field(default_factory=dict)  # actuator -> (on, expires_at)
    humidity_demand: bool = False
    pump_since: float | None = None
    locked_until: float = 0.0
    watering_until: float = 0.0
    last_water_key: str = ""
    sensors_lost: bool = False

    def set_manual(self, actuator, on, expires_at):
        self.manual[actuator] = (on, expires_at)

    def set_estop(self, on):
        self.estop = on
        self.manual.clear()

    def step(self, now, clock, temp, hum, sensors_lost):
        """now = เวลาเป็นวินาที, clock = "YYYY-MM-DD HH:MM" ของเครื่อง คืนรายการแจ้งเตือน (type, message)"""
        cfg, alerts = self.config, []
        for name, (_, expires) in list(self.manual.items()):
            if now >= expires:
                del self.manual[name]

        if sensors_lost and not self.sensors_lost:
            alerts.append(("sensor_lost", "ไม่มีข้อมูลเซนเซอร์ ปิดพัดลม ปั๊มรดตามเวลาเท่านั้น"))
        self.sensors_lost = sensors_lost

        # เวลารดน้ำเช้า-เย็น (เริ่มครั้งเดียวต่อรอบเวลา)
        if clock[-5:] in cfg["water_times"] and clock != self.last_water_key:
            self.last_water_key = clock
            self.watering_until = now + cfg["water_minutes"] * 60

        if sensors_lost:
            fan_auto, self.humidity_demand = False, False
        else:
            if temp > cfg["fan_on_temp"]:
                fan_auto = True
            elif temp < cfg["fan_off_temp"]:
                fan_auto = False
            else:
                fan_auto = self.fan
            if hum < cfg["pump_on_hum"]:
                self.humidity_demand = True
            elif hum > cfg["pump_off_hum"]:
                self.humidity_demand = False
        pump_auto = self.humidity_demand or now < self.watering_until

        fan = self.manual["fan"][0] if "fan" in self.manual else fan_auto
        pump = self.manual["pump"][0] if "pump" in self.manual else pump_auto

        # ตัดปั๊มเมื่อทำงานต่อเนื่องครบเวลาสูงสุด แล้วพัก (ใช้กับทุกกรณีรวมคำสั่งผู้ใช้)
        cut = False
        if self.pump and self.pump_since is not None and now - self.pump_since >= cfg["max_run_minutes"] * 60:
            cut = True
            self.locked_until = now + cfg["rest_minutes"] * 60
            self.watering_until = 0.0
            self.manual.pop("pump", None)
            alerts.append(("pump_cutoff", f"ตัดปั๊ม: ทำงานครบ {cfg['max_run_minutes']:g} นาที พัก {cfg['rest_minutes']:g} นาที"))
        if cut or now < self.locked_until:  # cut: ต้องหยุดอย่างน้อยหนึ่งรอบแม้ตั้งพัก 0 นาที
            pump = False

        if self.estop:
            fan, pump = False, False

        if pump and not self.pump:
            self.pump_since = now
        if not pump:
            self.pump_since = None
        self.fan, self.pump = fan, pump
        return alerts

    def mode(self, now):
        if self.estop:
            return "หยุดฉุกเฉิน"
        if now < self.locked_until:
            return "ปั๊มพัก"
        if self.manual:
            return "สั่งด้วยผู้ใช้"
        return "อัตโนมัติ"
