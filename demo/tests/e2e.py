"""ทดสอบทั้งวงจร: เว็บ API -> MQTT -> ตู้จำลอง -> ฐานข้อมูล (รันผ่าน demo/test.sh)"""
import json
import os
import socketserver
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

DEMO = Path(__file__).resolve().parent.parent
URL = f"http://127.0.0.1:{os.environ['APP_PORT']}"
failures = []
processes = {}
server_log = tempfile.NamedTemporaryFile(prefix="e2e-server-", suffix=".log", delete=False)


class LoopbackServer(ThreadingHTTPServer):
    """ไม่ค้นชื่อเครื่องตอนเปิด (HTTPServer ปกติเรียก getfqdn ซึ่งทำให้ macOS ถามสิทธิ์เครือข่ายในวง)"""

    def server_bind(self):
        socketserver.TCPServer.server_bind(self)
        self.server_name, self.server_port = self.server_address[:2]


class FakeTelegram(BaseHTTPRequestHandler):
    """รับ sendMessage แทน Telegram จริง down = ล่มชั่วคราว"""
    down = False
    messages = []

    def do_POST(self):
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        ok = not FakeTelegram.down
        if ok:
            FakeTelegram.messages.append(body["text"])
        self.send_response(200 if ok else 500)
        self.end_headers()
        self.wfile.write(b"{}")

    def log_message(self, *args):
        pass


def sent(text):
    return [m for m in FakeTelegram.messages if text in m]


def start_server(**env):
    processes["server"] = subprocess.Popen(
        [str(DEMO / ".venv/bin/uvicorn"), "app:app", "--app-dir", str(DEMO / "server"),
         "--host", "127.0.0.1", "--port", os.environ["APP_PORT"], "--log-level", "warning"],
        env={**os.environ, "PYTHONUNBUFFERED": "1", **env}, stdout=server_log, stderr=subprocess.STDOUT)
    for _ in range(60):
        try:
            urllib.request.urlopen(URL + "/", timeout=2)
            return
        except OSError:
            time.sleep(0.5)
    raise SystemExit("server did not start")


def start_sim():
    script = "vcab_bridge.py" if os.environ.get("CABINET") == "cpp" else "device_sim.py"  # cpp = โค้ด C++ ชุดเดียวกับบอร์ด
    processes["sim"] = subprocess.Popen([str(DEMO / ".venv/bin/python"), script], cwd=DEMO / "simulator")


def stop(name):
    processes[name].terminate()
    processes[name].wait(timeout=15)


def compose(*args):
    subprocess.run(["docker", "compose", "-f", str(DEMO / "tests/compose.yml"), *args], check=True,
                   capture_output=True)


def call(path, method="GET", body=None, token=None, ip=None):
    request = urllib.request.Request(
        URL + "/api" + path, method=method, data=None if body is None else json.dumps(body).encode(),
        headers={"Content-Type": "application/json", "Authorization": f"Bearer {token}",
                 **({"X-Forwarded-For": ip} if ip else {})})  # server เชื่อหัวนี้เฉพาะจาก proxy ในเครื่อง
    try:
        with urllib.request.urlopen(request, timeout=15) as r:
            raw = r.read().decode()
            return r.status, json.loads(raw) if r.headers.get_content_type() == "application/json" else raw
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode()


def page_status(path):
    try:
        with urllib.request.urlopen(URL + path, timeout=15) as r:
            return r.status
    except urllib.error.HTTPError as e:
        return e.code


def check(name, ok, detail=""):
    print("PASS" if ok else "FAIL", name, "" if ok else str(detail)[:300], flush=True)
    if not ok:
        failures.append(name)


def wait_for(condition, seconds=10):
    end = time.time() + seconds
    while time.time() < end:
        try:
            if condition():
                return True
        except (KeyError, TypeError, IndexError):
            pass
        time.sleep(0.5)
    return False


def login(name, password, ip=None):
    return call("/login", "POST", {"name": name, "password": password}, ip=ip)


def run():
    fake = LoopbackServer(("127.0.0.1", int(os.environ["TELEGRAM_API_BASE"].rsplit(":", 1)[1])), FakeTelegram)
    threading.Thread(target=fake.serve_forever, daemon=True).start()
    start_server()
    start_sim()
    keeper = login("keeper", os.environ["KEEPER_PASSWORD"])[1]["token"]
    admin = login("admin", os.environ["ADMIN_PASSWORD"])[1]["token"]

    def get(path):
        return call(path, token=keeper)[1]

    def state():
        return get("/state")["state"]

    def logged(actuator, is_on, reason):
        return wait_for(lambda: any((e["actuator"], e["is_on"], e["reason"]) == (actuator, is_on, reason)
                                    for e in get("/events")), 15)

    def sim(**body):
        call("/sim", "POST", body, keeper)

    def command(actuator, action):
        status, data = call("/commands", "POST", {"actuator": actuator, "action": action}, keeper)
        if status != 200:
            return status, str(data)
        if data["status"] == "pending":
            check(f"{actuator} {action}: ตอบกลับพร้อมผลคำสั่ง", False, data)
        elif data["status"] == "done" and actuator != "estop":
            if (actuator in data["state"]["manual"]) != (action != "auto"):
                check(f"{actuator} {action}: สถานะที่ตอบกลับเป็นค่าหลังทำคำสั่ง", False, data["state"])
        row = {}

        def answered():
            row.update(next(c for c in get("/commands") if c.get("id") == data["command_id"]))
            return row["status"] != "pending"

        wait_for(answered)
        return row.get("status"), row.get("reason")

    print("--- สิทธิ์และการเข้าสู่ระบบ")
    check("ไม่ล็อกอินถูกปฏิเสธ", call("/state")[0] == 401)
    check("รหัสผิดถูกปฏิเสธ", login("keeper", "wrong")[0] == 401)
    status = login("keeper", "x" * 200)[0]
    check("รหัสยาวผิดปกติไม่ทำให้ระบบล่ม", status == 401, status)
    status = call("/users", "POST", {"name": "thai", "password": "ก" * 40, "role": "keeper"}, admin)[0]
    check("รหัสภาษาไทยยาวเกินได้ข้อความผิดพลาด ไม่ใช่ 500", status in (400, 422), status)
    status = call("/users", "POST", {"name": "    ", "password": "long-enough-1", "role": "keeper"}, admin)[0]
    check("ชื่อผู้ใช้ว่างเปล่าถูกปฏิเสธ", status == 422, status)
    check("ผู้ดูแลระบบสั่งงานไม่ได้", call("/commands", "POST", {"actuator": "fan", "action": "on"}, admin)[0] == 403)
    check("ผู้ดูแลระบบแก้ค่าตั้งไม่ได้", call("/config", "PUT", get("/config"), admin)[0] == 403)
    check("ผู้ดูแลโรงเรือนจัดการผู้ใช้ไม่ได้", call("/users", token=keeper)[0] == 403)
    check("ผู้ดูแลระบบจำลองสภาพไม่ได้", call("/sim", "POST", {"temp": 40}, admin)[0] == 403)
    new = {"name": "somchai", "password": "long-enough-1", "role": "keeper"}
    check("เพิ่มผู้ใช้ได้", call("/users", "POST", new, admin)[0] == 200)
    check("ชื่อซ้ำถูกปฏิเสธ", call("/users", "POST", new, admin)[0] == 409)
    check("ผู้ใช้ใหม่ล็อกอินได้", login("somchai", "long-enough-1")[0] == 200)

    print("--- รหัสผ่าน")
    first = login("somchai", "long-enough-1")[1]["token"]
    statuses = [login("somchai", "wrong")[0] for _ in range(6)]
    check("ใส่รหัสผิด 5 ครั้ง -> ครั้งต่อไปถูกพัก", statuses == [401] * 5 + [429], statuses)
    check("ระหว่างพัก รหัสถูกก็ยังเข้าไม่ได้", login("somchai", "long-enough-1")[0] == 429)
    check("ผู้ใช้อื่นยังเข้าได้", login("keeper", os.environ["KEEPER_PASSWORD"])[0] == 200)
    check("ชื่อเดียวกันจากเครื่องอื่นยังเข้าได้", login("somchai", "long-enough-1", ip="10.9.9.9")[0] == 200)
    somchai = next(u["id"] for u in call("/users", token=admin)[1] if u["name"] == "somchai")
    reset = f"/users/{somchai}/password"
    check("ผู้ดูแลโรงเรือนตั้งรหัสให้คนอื่นไม่ได้", call(reset, "PUT", {"password": "long-enough-2"}, keeper)[0] == 403)
    check("ผู้ดูแลระบบตั้งรหัสใหม่ให้ได้", call(reset, "PUT", {"password": "long-enough-2"}, admin)[0] == 200)
    check("ตั้งรหัสใหม่แล้ว token เก่าใช้ไม่ได้", call("/state", token=first)[0] == 401)
    check("ตั้งรหัสใหม่แล้ว รหัสเก่าใช้ไม่ได้", login("somchai", "long-enough-1")[0] == 401)
    status, data = login("somchai", "long-enough-2")
    check("ตั้งรหัสใหม่แล้วเข้าได้เลย ไม่ต้องรอครบเวลาพัก", status == 200, data)
    second = data["token"]
    status = call("/me/password", "PUT", {"current": "wrong", "password": "long-enough-3"}, second)[0]
    check("เปลี่ยนรหัสตัวเองต้องใส่รหัสเดิมให้ถูก", status == 400, status)
    status, data = call("/me/password", "PUT", {"current": "long-enough-2", "password": "long-enough-3"}, second)
    check("เปลี่ยนรหัสตัวเองได้ และ token ใหม่ใช้ต่อได้", status == 200 and call("/state", token=data["token"])[0] == 200, data)
    check("เปลี่ยนรหัสแล้ว token เดิมใช้ไม่ได้", call("/state", token=second)[0] == 401)
    check("เปลี่ยนรหัสแล้ว รหัสเดิมใช้ไม่ได้", login("somchai", "long-enough-2")[0] == 401)

    print("--- ควบคุม")
    check("ตู้จำลองออนไลน์", wait_for(lambda: get("/state")["online"]))
    sim(temp=38, hum=60, sensor_fail=False)
    check("ร้อน -> พัดลมเปิด", wait_for(lambda: state()["fan"]))
    check("log: พัดลมเปิดเพราะอุณหภูมิสูง", logged("fan", True, "temp_high"))
    sim(temp=30)
    check("เย็นลง -> พัดลมปิด", wait_for(lambda: not state()["fan"]))
    check("log: พัดลมปิดเพราะอุณหภูมิลดลง", logged("fan", False, "temp_ok"))
    result = command("pump", "on")
    check("สั่งเปิดปั๊มสำเร็จ", result[0] == "done" and wait_for(lambda: state()["pump"]), result)
    check("log: ปั๊มเปิดเพราะผู้ใช้สั่ง", logged("pump", True, "manual"))
    command("estop", "on")
    check("หยุดฉุกเฉินปิดทุกอย่าง", wait_for(lambda: state()["estop"] and not state()["pump"]))
    check("log: ปั๊มปิดเพราะหยุดฉุกเฉิน", logged("pump", False, "estop"))
    result = command("fan", "on")
    check("สั่งตอนหยุดฉุกเฉินถูกปฏิเสธ", result[0] == "failed", result)
    command("estop", "off")
    command("pump", "auto")

    config = get("/config")
    check("ค่าตั้งมีรอบเวลาของตู้", (config["check_seconds"], config["record_seconds"], config["manual_minutes"]) == (2, 5, 5), config)
    check("รอบบันทึกถี่กว่ารอบอ่านถูกปฏิเสธ", call("/config", "PUT", {**config, "check_seconds": 30, "record_seconds": 10}, keeper)[0] == 400)
    call("/config", "PUT", {**config, "check_seconds": 20, "record_seconds": 20, "manual_minutes": 2}, keeper)
    time.sleep(3)
    offline = sum(not get("/state")["online"] for _ in range(24) if not time.sleep(1))
    check("อ่านเซนเซอร์ทุก 20 วินาที ตู้ก็ยังออนไลน์ตลอด", offline == 0, f"offline {offline} of 24 samples")
    command("fan", "on")
    check("เวลาคำสั่งใช้ค่าที่ตั้ง", get("/commands")[0]["duration_s"] == 120, get("/commands")[0])
    command("fan", "auto")
    sim(temp=40)
    check("ร้อน -> พัดลมเปิด (ก่อนลองปิดเอง)", wait_for(lambda: state()["fan"]))
    command("fan", "off")
    time.sleep(3)
    check("กดปิดเอง -> ปิดค้างแม้ยังร้อน", not state()["fan"] and "fan" in state()["manual"], state())
    command("fan", "auto")
    check("กดอัตโนมัติ -> กลับมาเปิดตามอุณหภูมิ", wait_for(lambda: state()["fan"], 20))

    # พัดลมทำงานเป็นรอบ: เปิดครบเวลาแล้วปิดพัก พักครบแล้วเปิดเอง
    sim(temp=30)
    wait_for(lambda: not state()["fan"])
    alerts_before = len(get("/alerts"))
    call("/config", "PUT", {**config, "fan_max_run_minutes": 0.1, "fan_cut_rest_minutes": 0.2}, keeper)
    time.sleep(6)
    sim(temp=40)
    check("ร้อน -> พัดลมเปิด (รอบทำงาน)", wait_for(lambda: state()["fan"]))
    check("ครบเวลา -> พัดลมปิดพัก", wait_for(lambda: not state()["fan"] and state()["fan_wait_seconds"] > 0, 20))
    sim(temp=34)
    check("log: พัดลมปิดเพราะเปิดครบเวลา", logged("fan", False, "fan_cutoff"))
    result = command("fan", "on")
    check("ระหว่างพักกดเปิดไม่ได้ พร้อมบอกเวลาที่เหลือ", result[0] == "failed" and "ช่วงพัก รออีก" in result[1], result)
    check("พักครบแล้วเปิดเองแม้อุณหภูมิอยู่ช่วงกลาง", wait_for(lambda: state()["fan"], 25))
    check("ตัดพัดลมตามรอบไม่สร้างแจ้งเตือน", len(get("/alerts")) == alerts_before, get("/alerts")[:2])
    call("/config", "PUT", config, keeper)
    sim(temp=30)
    wait_for(lambda: not state()["fan"])
    call("/config", "PUT", {**config, "fan_rest_seconds": 60}, keeper)
    time.sleep(3)
    command("fan", "on")
    command("fan", "off")
    result = command("fan", "on")
    check("พัดลมเพิ่งปิด -> สั่งเปิดทันทีไม่ได้", result[0] == "failed" and "พัดลมอยู่ในช่วงพัก" in result[1], result)
    check("สถานะบอกเวลาพักพัดลมที่เหลือ", wait_for(lambda: state().get("fan_wait_seconds", 0) > 0))
    command("fan", "auto")
    call("/config", "PUT", config, keeper)
    time.sleep(3)
    check("ค่าตั้งสลับกันถูกปฏิเสธ", call("/config", "PUT", {**config, "fan_off_temp": 40}, keeper)[0] == 400)
    check("เวลารูปแบบผิดถูกปฏิเสธ", call("/config", "PUT", {**config, "water_times": ["25:00"]}, keeper)[0] == 400)
    # ค่าตั้งที่แก้ที่ตู้: ใครแก้ล่าสุดชนะ (ส่งแทนตู้ผ่าน MQTT ตรงๆ)
    import paho.mqtt.client as mqtt
    bus = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="e2e-config")
    bus.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
    bus.connect("127.0.0.1", int(os.environ["MQTT_PORT"]))
    bus.loop_start()

    def from_cabinet(stamp, **changes):
        bus.publish("gl/gh1/config_state", json.dumps({**config, **changes, "updated_at_ms": stamp}), qos=1).wait_for_publish(5)

    old_stamp = get("/config").get("updated_at_ms", 0)
    from_cabinet(old_stamp + 10**9, fan_on_temp=37.5)
    check("ค่าที่ตู้แก้ใหม่กว่า -> เซิร์ฟเวอร์รับ", wait_for(lambda: get("/config")["fan_on_temp"] == 37.5))
    check("ประวัติบันทึกว่าตู้ควบคุมเป็นคนแก้", wait_for(lambda: any(a["user"] == "ตู้ควบคุม" for a in get("/audit"))))
    # ตู้เฟิร์มแวร์เก่าไม่ส่งคีย์ใหม่: ค่าที่ตั้งไว้ต้องไม่ถูกรีเซ็ต
    call("/config", "PUT", {**config, "fan_max_run_minutes": 90, "fan_cut_rest_minutes": 7}, keeper)
    old_cabinet = {k: v for k, v in config.items() if k not in ("fan_max_run_minutes", "fan_cut_rest_minutes")}
    stamp = get("/config")["updated_at_ms"] + 10**9
    bus.publish("gl/gh1/config_state", json.dumps({**old_cabinet, "fan_on_temp": 37.5, "updated_at_ms": stamp}), qos=1).wait_for_publish(5)
    check("config_state ที่ไม่มีคีย์ใหม่ไม่รีเซ็ตค่า", wait_for(lambda: get("/config")["updated_at_ms"] == stamp)
          and (get("/config")["fan_max_run_minutes"], get("/config")["fan_cut_rest_minutes"]) == (90, 7), get("/config"))
    from_cabinet(1, fan_on_temp=39)
    time.sleep(2)
    check("ค่าที่ตู้ส่งมาเก่ากว่า -> ถูกทิ้ง", get("/config")["fan_on_temp"] == 37.5)
    from_cabinet(old_stamp + 2 * 10**9, fan_on_temp=30, fan_off_temp=35)
    time.sleep(2)
    check("ค่าจากตู้ที่สลับกัน -> ถูกปฏิเสธ", get("/config")["fan_on_temp"] == 37.5)
    status, saved = call("/config", "PUT", {**config, "fan_on_temp": 36}, keeper)
    check("แก้จากเว็บหลังตู้ -> ใหม่กว่าเสมอ", status == 200 and saved["updated_at_ms"] > old_stamp + 10**9, saved)
    bus.loop_stop()

    now = time.localtime(time.time() + 61 - time.localtime().tm_sec)
    call("/config", "PUT", {**config, "water_times": [time.strftime("%H:%M", now)], "water_minutes": 0.1}, keeper)
    check("ถึงเวลารดน้ำ -> ปั๊มเปิดเอง", wait_for(lambda: state()["pump"], 75))
    check("log: ปั๊มเปิดเพราะถึงเวลารดน้ำ", logged("pump", True, "schedule"))
    check("ครบเวลารด -> ปั๊มปิด", wait_for(lambda: not state()["pump"], 20))
    check("log: ปั๊มปิดเพราะครบเวลารด", logged("pump", False, "schedule_end"))

    call("/config", "PUT", {**config, "water_times": [], "max_run_minutes": 0.1, "rest_minutes": 0}, keeper)
    before = len(get("/alerts"))
    sim(hum=20)
    time.sleep(15)
    cutoffs = len(get("/alerts")) - before
    check("พัก 0 นาที ไม่แจ้งเตือนรัว", cutoffs <= 3, f"{cutoffs} alerts in 15 s")
    call("/config", "PUT", {**config, "max_run_minutes": 0.1}, keeper)
    check("ปั๊มถูกตัดและเข้าช่วงพัก", wait_for(lambda: state()["locked_seconds"] > 3500 and not state()["pump"], 20))
    check("log: ปั๊มถูกตัดเพราะทำงานครบเวลา", logged("pump", False, "cutoff"))
    check("log: ปั๊มเปิดเพราะความชื้นต่ำ", logged("pump", True, "humidity_low"))
    result = command("pump", "on")
    check("สั่งปั๊มช่วงพักถูกปฏิเสธ", result[0] == "failed", result)
    sim(temp=38)
    check("ร้อนอีกครั้ง -> พัดลมเปิด", wait_for(lambda: state()["fan"]))
    sim(sensor_fail=True)
    check("เซนเซอร์เสีย -> พัดลมปิด", wait_for(lambda: state()["temp"] is None and not state()["fan"]))
    check("log: พัดลมปิดเพราะเซนเซอร์เสีย", logged("fan", False, "sensors_lost"))
    check("แจ้งเตือนเซนเซอร์เสีย", wait_for(lambda: any(a["type"] == "sensor_lost" for a in get("/alerts"))))
    alert = get("/alerts")[0]
    call(f"/alerts/{alert['id']}/ack", "POST", token=keeper)
    check("รับทราบการแจ้งเตือนได้", next(a for a in get("/alerts") if a["id"] == alert["id"])["ack_by"] == "keeper")
    sim(sensor_fail=False, hum=55, temp=32)
    call("/config", "PUT", config, keeper)

    print("--- เวลา")

    def alerts_of(kind):
        return [a for a in get("/alerts") if a["type"] == kind]

    def publish(topic, payload):
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="e2e-raw")
        client.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
        client.connect("127.0.0.1", int(os.environ["MQTT_PORT"]))
        client.loop_start()
        client.publish("gl/gh1/" + topic, json.dumps(payload), qos=1).wait_for_publish(5)
        client.disconnect()
        client.loop_stop()

    check("เวลาตรงกัน", wait_for(lambda: get("/state")["clock_ok"] and abs(get("/state")["clock_drift_s"]) <= 2), get("/state"))
    sim(clock_offset_s=40)
    check("นาฬิกาตู้เร็ว 40 วินาที -> เว็บรู้", wait_for(lambda: get("/state")["clock_ok"] is False), get("/state"))
    check("เวลาต่างเกินเกณฑ์ -> แจ้งเตือน", wait_for(lambda: len(alerts_of("clock_drift")) == 1, 20), alerts_of("clock_drift"))
    time.sleep(8)
    check("แจ้งเตือนเวลาต่างครั้งเดียว", len(alerts_of("clock_drift")) == 1, alerts_of("clock_drift"))
    status, data = command("fan", "on")
    check("เวลาต่าง -> คำสั่งทั่วไปได้ 409 พร้อมสาเหตุ", status == 409 and "นาฬิกาตู้เร็ว" in data, (status, data))
    result = command("estop", "on")
    check("เวลาต่าง -> หยุดฉุกเฉินยังทำงาน", result[0] == "done" and state()["estop"], result)
    sim(clock_offset_s=0)
    check("เวลากลับมาตรง", wait_for(lambda: get("/state")["clock_ok"]))
    command("estop", "off")
    sim(no_clock=True)
    check("ตู้ไม่มีเวลานาน -> แจ้งเตือน", wait_for(lambda: len(alerts_of("clock_unsynced")) == 1, 30), alerts_of("clock_unsynced"))
    sim(no_clock=False)
    publish("alert", {"type": "e2e_no_time", "message": "ทดสอบ", "time": ""})
    check("แจ้งเตือนที่ time ว่างถูกบันทึก", wait_for(lambda: len(alerts_of("e2e_no_time")) == 1))
    publish("event", {"actuator": "fan", "on": True, "reason": "e2e_no_time", "detail": "", "time": ""})
    check("เหตุการณ์ที่ time ว่างถูกบันทึก", wait_for(lambda: any(e["reason"] == "e2e_no_time" for e in get("/events"))))

    print("--- เซนเซอร์เสียบางตัว")
    sim(sensor_fail_addr=2, temp=31)
    check("เสียหนึ่งตัว -> แจ้งเตือนบอกหมายเลข", wait_for(lambda: any("ตัวที่ 2" in a["message"] for a in alerts_of("sensor_fault")), 20), get("/alerts")[:2])
    time.sleep(6)
    check("แจ้งเซนเซอร์เสียครั้งเดียว และยังอ่านค่าได้", len(alerts_of("sensor_fault")) == 1 and state()["temp"] is not None and len(state()["sensors"]) == 2, state())
    check("เซนเซอร์เสียหนึ่งตัว -> Telegram หนึ่งข้อความ บอกหมายเลข", wait_for(lambda: len(sent("ตัวที่ 2")) == 1) and "โรงเรือน 1" in sent("ตัวที่ 2")[0], FakeTelegram.messages[-3:])
    sim(sensor_fail_addr=0, temp=32)

    print("--- Telegram")
    check("เรื่องไม่ด่วนไม่ถูกส่ง", not sent("ทดสอบ"), sent("ทดสอบ"))
    FakeTelegram.down = True
    publish("alert", {"type": "watering_skipped", "message": "ทดสอบตอน Telegram ล่ม", "time": ""})
    check("Telegram ล่ม -> เว็บยังบันทึกแจ้งเตือน", wait_for(lambda: any(a["message"] == "ทดสอบตอน Telegram ล่ม" for a in get("/alerts")), 5))
    time.sleep(6)
    started = time.time()
    check("Telegram ล่ม -> เว็บและข้อมูลจากตู้ไม่สะดุด", get("/state")["online"] and time.time() - started < 2, time.time() - started)
    FakeTelegram.down = False
    check("Telegram กลับมา -> ส่งได้ครั้งเดียว", wait_for(lambda: len(sent("ทดสอบตอน Telegram ล่ม")) == 1, 30), FakeTelegram.messages[-3:])

    stop("server")
    start_server(TELEGRAM_BOT_TOKEN="", ENABLE_SIM="")
    check("ไม่ตั้ง ENABLE_SIM -> จำลองสภาพไม่ได้", call("/sim", "POST", {"temp": 40}, keeper)[0] in (404, 405))
    check("ไม่ตั้ง ENABLE_SIM -> ไม่มีหน้า docs", [page_status(p) for p in ("/docs", "/redoc", "/openapi.json")] == [404] * 3)
    publish_after = "ทดสอบตอนไม่ตั้ง token"
    wait_for(lambda: get("/state")["online"], 20)
    time.sleep(2)
    publish("alert", {"type": "watering_skipped", "message": publish_after, "time": ""})
    check("ไม่ตั้ง token -> ระบบทำงานปกติ", wait_for(lambda: any(a["message"] == publish_after for a in get("/alerts"))) and get("/state")["online"])
    stop("server")
    start_server()
    time.sleep(5)
    check("แจ้งเตือนที่บันทึกตอนปิดการส่งไม่ถูกส่งย้อนหลัง", not sent(publish_after), sent(publish_after))
    # อัปเกรดจากฐานข้อมูลเก่า (เฉพาะฐานข้อมูลทดสอบ): ตาราง alerts ยังไม่มีคอลัมน์การส่ง และค่าตั้งยังมีคีย์ที่เลิกใช้
    stop("server")
    old_alert = "แจ้งเตือนเก่าก่อนอัปเกรด"
    compose("exec", "-T", "db", "psql", "-v", "ON_ERROR_STOP=1", "-U", "greenhouse", "-d", "greenhouse", "-c",
            "ALTER TABLE alerts DROP COLUMN notify_status, DROP COLUMN notify_tries, DROP COLUMN notify_queued_at;"
            f"INSERT INTO alerts (greenhouse_id, type, message) VALUES (1,'watering_skipped','{old_alert}');"
            "INSERT INTO control_rules (config) SELECT config || '{\"fan_alert_minutes\":180}' "
            "FROM control_rules ORDER BY id DESC LIMIT 1;")
    start_server()
    time.sleep(5)
    check("แจ้งเตือนเก่าไม่ถูกส่งหลังอัปเกรด",
          any(a["message"] == old_alert for a in get("/alerts")) and not sent(old_alert), sent(old_alert))
    check("ค่าเก่า fan_alert_minutes ในฐานข้อมูลไม่หลุดออกทาง API",
          "fan_alert_minutes" not in get("/config") and "fan_max_run_minutes" in get("/config"), get("/config"))
    wait_for(lambda: get("/state")["online"], 20)

    print("--- ความทนทาน")

    def largest_gap():
        rows = get("/export.csv").splitlines()[1:]
        times = sorted({time.mktime(time.strptime(r[:19], "%Y-%m-%dT%H:%M:%S")) for r in rows if r.split(",")[1] == "1"})
        recent = [t for t in times if t >= times[-1] - 45]
        return max(b - a for a, b in zip(recent, recent[1:]))

    for label, down, up in (("broker ขาด", lambda: compose("stop", "mqtt"), lambda: compose("start", "mqtt")),
                            ("เซิร์ฟเวอร์ดับ", lambda: stop("server"), start_server)):
        time.sleep(12)
        down()
        time.sleep(20)
        if label == "broker ขาด":
            check("broker ขาด -> health เป็น 503", call("/health")[0] == 503)
        up()
        wait_for(lambda: get("/state")["online"], 30)
        time.sleep(12)
        gap = largest_gap()
        check(f"{label} 20 วินาที -> ส่งข้อมูลย้อนหลังครบ", gap <= 9, f"gap {gap:.0f} s")

    check("ทุกอย่างปกติ -> health เป็น 200", wait_for(lambda: call("/health")[0] == 200))
    compose("pause", "db")  # ฐานข้อมูลทดสอบอยู่ในหน่วยความจำ หยุดจริงแล้วข้อมูลหาย
    status = call("/health")[0]
    compose("unpause", "db")
    check("ฐานข้อมูลไม่ตอบ -> health เป็น 503", status == 503, status)
    check("ฐานข้อมูลกลับมา -> health เป็น 200", wait_for(lambda: call("/health")[0] == 200))

    offline_before = len(alerts_of("cabinet_offline"))
    stop("sim")
    check("ตู้ดับ -> แสดงออฟไลน์", wait_for(lambda: not get("/state")["online"], 20))
    check("ตู้หลุด -> แจ้งเตือน", wait_for(lambda: len(alerts_of("cabinet_offline")) == offline_before + 1, 45), alerts_of("cabinet_offline"))
    time.sleep(8)
    check("แจ้งตู้หลุดครั้งเดียว", len(alerts_of("cabinet_offline")) == offline_before + 1, alerts_of("cabinet_offline"))
    check("ตู้หลุด -> Telegram หนึ่งข้อความ", wait_for(lambda: len(sent("ตู้ควบคุมออฟไลน์")) == len(alerts_of("cabinet_offline")), 15), sent("ออฟไลน์"))
    check("ออฟไลน์แล้วสั่งงานไม่ได้", call("/commands", "POST", {"actuator": "fan", "action": "on"}, keeper)[0] == 503)
    stop("server")
    start_server()
    time.sleep(2)
    check("เซิร์ฟเวอร์รีสตาร์ตแล้วไม่โชว์ตู้ที่ดับว่าออนไลน์", not get("/state")["online"])
    log = Path(server_log.name).read_text(encoding="utf-8", errors="replace")
    check("ไม่มี token ใน log ของเซิร์ฟเวอร์ (และมีบันทึกการส่งไม่สำเร็จ)",
          "fake-token" not in log and "ส่ง Telegram ไม่สำเร็จ" in log, log[-500:])


try:
    run()
finally:
    for process in processes.values():
        process.terminate()
print(f"\nไม่ผ่าน {len(failures)} ข้อ" if failures else "\nผ่านทุกข้อ")
sys.exit(1 if failures else 0)
