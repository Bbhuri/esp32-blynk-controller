"""รัน: demo/.venv/bin/python -m unittest discover demo/simulator"""
import unittest

from control_logic import Controller

DAY = "2026-12-11 "


class ControlLogicTest(unittest.TestCase):
    def test_fan_hysteresis(self):
        c = Controller()
        c.step(0, DAY + "10:00", 37, 50, False)
        self.assertTrue(c.fan)
        c.step(10, DAY + "10:00", 34, 50, False)
        self.assertTrue(c.fan)
        c.step(20, DAY + "10:00", 32, 50, False)
        self.assertFalse(c.fan)

    def test_fan_rests_before_restarting(self):
        c = Controller()
        c.step(0, DAY + "10:00", 37, 50, False)
        c.step(10, DAY + "10:00", 32, 50, False)
        c.step(11, DAY + "10:00", 37, 50, False)
        self.assertFalse(c.fan)
        self.assertEqual(c.fan_wait_seconds(11), 59)
        c.step(70, DAY + "10:01", 34, 50, False)
        self.assertTrue(c.fan)

    def cycle(self, **changes):
        c = Controller()
        c.config.update({"fan_max_run_minutes": 10, "fan_cut_rest_minutes": 2, "fan_rest_seconds": 0, **changes})
        return c

    def test_fan_cuts_after_max_run_and_resumes(self):
        for temp in (38, 34):
            c = self.cycle()
            c.step(0, DAY + "10:00", 37, 50, False)
            c.step(599, DAY + "10:09", temp, 50, False)
            self.assertTrue(c.fan)
            c.events = []
            self.assertEqual(c.step(600, DAY + "10:10", temp, 50, False), [])
            self.assertFalse(c.fan)
            self.assertEqual(self.drain(c), [("fan", False, "fan_cutoff", "10")])
            c.step(719, DAY + "10:11", temp, 50, False)
            self.assertFalse(c.fan)
            c.step(720, DAY + "10:12", temp, 50, False)
            self.assertTrue(c.fan)

    def test_fan_cut_applies_to_manual_and_zero_means_unlimited(self):
        c = self.cycle()
        c.set_manual("fan", True, 10000)
        c.step(1, DAY + "10:00", 30, 50, False)
        c.step(601, DAY + "10:10", 30, 50, False)
        self.assertFalse(c.fan)
        self.assertNotIn("fan", c.manual)
        d = self.cycle(fan_max_run_minutes=0)
        d.step(0, DAY + "10:00", 37, 50, False)
        d.step(24 * 3600, DAY + "10:00", 37, 50, False)
        self.assertTrue(d.fan)

    def test_fan_estop_during_cut_rest_does_not_shorten_it(self):
        c = self.cycle()
        c.step(0, DAY + "10:00", 37, 50, False)
        c.step(600, DAY + "10:10", 37, 50, False)
        c.set_estop(True)
        c.step(610, DAY + "10:10", 37, 50, False)
        c.set_estop(False)
        c.step(620, DAY + "10:10", 37, 50, False)
        self.assertFalse(c.fan)
        c.step(720, DAY + "10:12", 37, 50, False)
        self.assertTrue(c.fan)

    def test_watering_length_change_applies_to_current_round(self):
        for minutes in (5, 2):
            c = Controller()
            c.config.update({"water_minutes": 10, "max_run_minutes": 15})
            c.step(0, DAY + "07:00", 30, 50, False)
            c.config["water_minutes"] = minutes
            c.step(180, DAY + "07:03", 30, 50, False)
            self.assertEqual(c.pump, minutes > 3)
            c.step(300, DAY + "07:05", 30, 50, False)
            self.assertFalse(c.pump)
            c.config["water_minutes"] = 14
            c.step(301, DAY + "07:05", 30, 50, False)
            self.assertFalse(c.pump)

    def test_scheduled_watering_even_when_sensors_lost(self):
        c = Controller()
        c.step(0, DAY + "07:00", None, None, True)
        self.assertTrue(c.pump)
        self.assertFalse(c.fan)
        c.step(301, DAY + "07:05", None, None, True)
        self.assertFalse(c.pump)

    def test_pump_cut_after_max_run_then_rest_60_minutes(self):
        c = Controller()
        c.step(0, DAY + "10:00", 30, 20, False)
        self.assertTrue(c.pump)
        alerts = c.step(600, DAY + "10:10", 30, 20, False)
        self.assertFalse(c.pump)
        self.assertEqual(alerts[0][0], "pump_cutoff")
        c.step(600 + 3599, DAY + "11:09", 30, 20, False)
        self.assertFalse(c.pump)
        c.step(600 + 3600, DAY + "11:10", 30, 20, False)
        self.assertTrue(c.pump)

    def test_zero_rest_still_stops_once(self):
        c = Controller()
        c.config["rest_minutes"] = 0
        c.step(0, DAY + "10:00", 30, 20, False)
        c.step(600, DAY + "10:10", 30, 20, False)
        self.assertFalse(c.pump)
        self.assertEqual(c.step(602, DAY + "10:10", 30, 20, False), [])
        self.assertTrue(c.pump)

    def test_manual_command_expires_and_cannot_beat_lock(self):
        c = Controller()
        c.set_manual("pump", True, 100)
        c.step(0, DAY + "10:00", 30, 50, False)
        self.assertTrue(c.pump)
        c.step(100, DAY + "10:01", 30, 50, False)
        self.assertFalse(c.pump)
        c.locked_until = 1000
        c.set_manual("pump", True, 900)
        c.step(200, DAY + "10:03", 30, 50, False)
        self.assertFalse(c.pump)

    def drain(self, c):
        events, c.events = c.events, []
        return [(e["actuator"], e["on"], e["reason"], e["detail"]) for e in events]

    def test_fan_events_say_why(self):
        c = Controller()
        c.config["fan_rest_seconds"] = 0  # ข้อนี้ทดสอบเหตุผลของเหตุการณ์ ไม่ใช่การพักพัดลม
        c.step(0, DAY + "10:00", 32, 50, False)
        self.assertEqual(self.drain(c), [])
        c.step(10, DAY + "10:00", 37.24, 50, False)
        self.assertEqual(self.drain(c), [("fan", True, "temp_high", "37.2")])
        c.step(20, DAY + "10:00", 34, 50, False)
        self.assertEqual(self.drain(c), [])
        c.step(30, DAY + "10:00", 32, 50, False)
        self.assertEqual(self.drain(c), [("fan", False, "temp_ok", "32.0")])
        c.step(40, DAY + "10:00", 37, 50, False)
        c.step(50, DAY + "10:00", None, None, True)
        self.assertEqual(self.drain(c)[-1], ("fan", False, "sensors_lost", ""))

    def test_pump_events_tell_schedule_from_humidity(self):
        c = Controller()
        c.step(0, DAY + "07:00", 30, 50, False)
        self.assertEqual(self.drain(c), [("pump", True, "schedule", "07:00")])
        c.step(301, DAY + "07:05", 30, 50, False)
        self.assertEqual(self.drain(c), [("pump", False, "schedule_end", "")])
        c.step(400, DAY + "10:00", 30, 20, False)
        self.assertEqual(self.drain(c), [("pump", True, "humidity_low", "20.0")])
        c.step(410, DAY + "10:00", 30, 45, False)
        self.assertEqual(self.drain(c), [("pump", False, "humidity_ok", "45.0")])

    def test_cutoff_manual_and_estop_events(self):
        c = Controller()
        c.config["fan_rest_seconds"] = 0  # ข้อนี้ทดสอบเหตุผลของเหตุการณ์ ไม่ใช่การพักพัดลม
        c.step(0, DAY + "10:00", 30, 20, False)
        self.drain(c)
        c.step(600, DAY + "10:10", 30, 20, False)
        self.assertEqual(self.drain(c), [("pump", False, "cutoff", "10")])
        c.set_manual("fan", True, 700)
        c.step(601, DAY + "10:10", 30, 50, False)
        c.step(700, DAY + "10:12", 30, 50, False)
        self.assertEqual(self.drain(c), [("fan", True, "manual", ""), ("fan", False, "manual_end", "")])
        c.step(701, DAY + "10:12", 40, 50, False)
        self.drain(c)
        c.set_estop(True)
        c.step(702, DAY + "10:12", 40, 50, False)
        self.assertEqual(self.drain(c), [("fan", False, "estop", "")])

    def test_emergency_stop_turns_everything_off(self):
        c = Controller()
        c.step(0, DAY + "10:00", 40, 20, False)
        c.set_estop(True)
        c.step(10, DAY + "10:00", 40, 20, False)
        self.assertEqual((c.fan, c.pump), (False, False))


if __name__ == "__main__":
    unittest.main()
