"""กฎควบคุมของตู้ (ต้นแบบก่อนย้ายไปเขียนใน C++) ไม่มี I/O จึงทดสอบได้ตรงๆ

ลำดับความสำคัญ: หยุดฉุกเฉิน > ตัดปั๊ม/พัดลมตามเวลา > คำสั่งผู้ใช้ > กฎอัตโนมัติ
ถ้าเซนเซอร์เสียทั้งหมด: ปิดพัดลม แต่ปั๊มยังรดตามเวลาเช้า-เย็น
"""
import math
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
    "fan_rest_seconds": 60,
    "fan_max_run_minutes": 60.0,
    "fan_cut_rest_minutes": 5.0,
}


@dataclass
class Controller:
    config: dict = field(default_factory=lambda: dict(DEFAULT_CONFIG))
    estop: bool = False
    fan: bool = False
    pump: bool = False
    manual: dict = field(default_factory=dict)  # actuator -> (on, expires_at)
    humidity_demand: bool = False
    fan_off_at: float | None = None  # เวลาที่พัดลมปิดครั้งล่าสุด
    fan_waiting: bool = False  # กฎอัตโนมัติอยากเปิดแต่ยังพักอยู่
    fan_since: float = 0.0  # เวลาที่พัดลมเปลี่ยนจากปิดเป็นเปิดครั้งล่าสุด
    fan_cut: bool = False  # การปิดครั้งล่าสุดมาจากการเปิดครบเวลา จึงต้องพักนานกว่า
    pump_since: float | None = None
    locked_until: float = 0.0
    watering_since: float | None = None  # รอบรดตามเวลาเริ่มเมื่อไร (None = ไม่ได้อยู่ในรอบ)
    last_water_key: str = ""
    sensors_lost: bool = False
    events: list = field(default_factory=list)  # เหตุการณ์เปิด/ปิดที่ยังไม่ถูกส่ง ผู้เรียกเป็นคนดึงออก
    pump_on_reason: str = ""

    def set_manual(self, actuator, on, expires_at):
        self.manual[actuator] = (on, expires_at)

    def set_estop(self, on):
        self.estop = on
        self.manual.clear()

    def fan_wait_seconds(self, now):
        """พัดลมเพิ่งปิด: อีกกี่วินาทีจึงเปิดใหม่ได้ (ปัดขึ้น, 0 = เปิดได้)"""
        if self.fan or self.fan_off_at is None:
            return 0
        rest = self.config.get("fan_rest_seconds", 60)
        if self.fan_cut:
            rest = max(rest, self.config.get("fan_cut_rest_minutes", 5.0) * 60)
        return max(0, math.ceil(self.fan_off_at + rest - now))

    def step(self, now, clock, temp, hum, sensors_lost):
        """now = เวลาเป็นวินาที, clock = "YYYY-MM-DD HH:MM" ของเครื่อง คืนรายการแจ้งเตือน (type, message)"""
        cfg, alerts = self.config, []
        expired = set()
        for name, (_, expires) in list(self.manual.items()):
            if expires is not None and now >= expires:
                del self.manual[name]
                expired.add(name)

        if sensors_lost and not self.sensors_lost:
            alerts.append(("sensor_lost", "ไม่มีข้อมูลเซนเซอร์ ปิดพัดลม ปั๊มรดตามเวลาเท่านั้น"))
        self.sensors_lost = sensors_lost

        # เวลารดน้ำเช้า-เย็น (เริ่มครั้งเดียวต่อรอบเวลา)
        if clock[-5:] in cfg["water_times"] and clock != self.last_water_key:
            self.last_water_key = clock
            self.watering_since = now
        # เวลาจบคิดจากค่าตั้งปัจจุบัน แก้ระหว่างรดจึงมีผลทันที แต่รอบที่จบแล้วไม่กลับมา
        if self.watering_since is not None and now >= self.watering_since + cfg["water_minutes"] * 60:
            self.watering_since = None

        if sensors_lost:
            fan_auto, self.humidity_demand = False, False
        else:
            if temp > cfg["fan_on_temp"]:
                fan_auto = True
            elif temp < cfg["fan_off_temp"]:
                fan_auto = False
            else:
                fan_auto = self.fan or self.fan_waiting
            if hum < cfg["pump_on_hum"]:
                self.humidity_demand = True
            elif hum > cfg["pump_off_hum"]:
                self.humidity_demand = False
        pump_auto = self.humidity_demand or self.watering_since is not None

        fan = self.manual["fan"][0] if "fan" in self.manual else fan_auto
        pump = self.manual["pump"][0] if "pump" in self.manual else pump_auto

        # ตัดปั๊มเมื่อทำงานต่อเนื่องครบเวลาสูงสุด แล้วพัก (ใช้กับทุกกรณีรวมคำสั่งผู้ใช้)
        cut = False
        if self.pump and self.pump_since is not None and now - self.pump_since >= cfg["max_run_minutes"] * 60:
            cut = True
            self.locked_until = now + cfg["rest_minutes"] * 60
            self.watering_since = None
            self.manual.pop("pump", None)
            alerts.append(("pump_cutoff", f"ตัดปั๊ม: ทำงานครบ {cfg['max_run_minutes']:g} นาที พัก {cfg['rest_minutes']:g} นาที"))
        if cut or now < self.locked_until:  # cut: ต้องหยุดอย่างน้อยหนึ่งรอบแม้ตั้งพัก 0 นาที
            pump = False

        # กันพัดลมเปิดปิดถี่ ใช้กับทุกกรณี การปิดทำได้ทันทีเสมอ
        self.fan_waiting = fan and self.fan_wait_seconds(now) > 0 and "fan" not in self.manual
        if self.fan_wait_seconds(now) > 0:
            fan = False

        # พัดลมเปิดต่อเนื่องครบเวลา: ปิดพัก เป็นการทำงานปกติ ไม่สร้างแจ้งเตือน
        fan_max = cfg.get("fan_max_run_minutes", 60.0) * 60
        fan_cut = fan and self.fan and fan_max > 0 and now - self.fan_since >= fan_max
        if fan_cut:
            fan = False
            self.manual.pop("fan", None)
            self.fan_waiting = fan_auto  # จำไว้ว่ายังร้อน พักครบแล้วจึงกลับมาเปิดแม้อยู่ช่วงกลาง

        if self.estop:
            fan, pump = False, False
            self.fan_waiting = False
            fan_cut = False

        if pump and not self.pump:
            self.pump_since = now
        if not pump:
            self.pump_since = None
        if fan and not self.fan:
            self.fan_since = now
        self._record(fan, pump, now, clock, temp, hum, sensors_lost, expired, cut, fan_cut)
        if self.fan and not fan:
            self.fan_off_at = now
            self.fan_cut = fan_cut
        self.fan, self.pump = fan, pump
        return alerts

    def _record(self, fan, pump, now, clock, temp, hum, sensors_lost, expired, cut, fan_cut):
        """จดเหตุการณ์เมื่อพัดลมหรือปั๊มเปลี่ยนสถานะ พร้อมรหัสเหตุผล (หน้าเว็บแปลเป็นข้อความ)"""
        def add(actuator, on, reason, detail=""):
            self.events.append({"actuator": actuator, "on": on, "reason": reason, "detail": detail})

        if fan != self.fan:
            if self.estop:
                add("fan", fan, "estop")
            elif fan_cut:
                add("fan", fan, "fan_cutoff", f"{self.config['fan_max_run_minutes']:g}")
            elif "fan" in expired:
                add("fan", fan, "manual_end")
            elif "fan" in self.manual:
                add("fan", fan, "manual")
            elif sensors_lost:
                add("fan", fan, "sensors_lost")
            else:
                add("fan", fan, "temp_high" if fan else "temp_ok", f"{temp:.1f}")
        if pump != self.pump:
            if self.estop:
                add("pump", pump, "estop")
            elif cut and not pump:
                add("pump", pump, "cutoff", f"{self.config['max_run_minutes']:g}")
            elif "pump" in expired:
                add("pump", pump, "manual_end")
            elif "pump" in self.manual:
                add("pump", pump, "manual")
            elif pump:
                scheduled = self.watering_since is not None
                self.pump_on_reason = "schedule" if scheduled else "humidity_low"
                add("pump", pump, self.pump_on_reason, clock[-5:] if scheduled else f"{hum:.1f}")
            else:
                ended = self.pump_on_reason == "schedule"
                add("pump", pump, "schedule_end" if ended else "humidity_ok", "" if ended or hum is None else f"{hum:.1f}")

    def mode(self, now):
        if self.estop:
            return "หยุดฉุกเฉิน"
        if now < self.locked_until:
            return "ปั๊มพัก"
        if self.manual:
            return "สั่งด้วยผู้ใช้"
        return "อัตโนมัติ"
