"""ตัวจำลองตู้ควบคุม: ทำตัวเหมือน ESP32 คุยผ่าน MQTT (ใช้ demo โดยไม่ต้องมีบอร์ดจริง)

หัวข้อ: gl/gh1/{telemetry,state,ack,alert} ส่งออก, gl/gh1/{command,config,sim} รับเข้า
"""
import json
import math
import os
import random
import statistics
import time
from collections import deque
from datetime import datetime

import paho.mqtt.client as mqtt

from control_logic import Controller

BASE = "gl/gh1/"
TICK_S = 2          # demo ตรวจทุก 2 วินาที (ของจริงในเอกสาร 10 วินาที)
TELEMETRY_S = 5     # demo บันทึกทุก 5 วินาที (ของจริง 60 วินาที)

controller = Controller()
weather = {"temp": 32.0, "hum": 55.0, "sensor_fail": False, "sensor_fail_addr": 0, "clock_offset_s": 0, "no_clock": False}
seen_commands = deque(maxlen=200)
server = {"online": False}                            # เซิร์ฟเวอร์พร้อมรับข้อมูลไหม
outbox = deque(maxlen=int(30 * 60 / TELEMETRY_S) * 3)  # เก็บได้ 30 นาทีตอนเน็ตหลุด


def cabinet_time():
    """เวลาที่ตู้เห็น (None = ยังไม่ได้ตั้งเวลา)"""
    return None if weather["no_clock"] else time.time() + weather["clock_offset_s"]


def iso(ts):
    return datetime.fromtimestamp(ts).astimezone().isoformat(timespec="seconds")


def now_iso():
    now = cabinet_time()
    return "" if now is None else iso(now)


sensor_fails = {}          # address -> อ่านไม่ได้ติดกันกี่รอบ
sensor_reported = set()    # แจ้ง sensor_fault ไปแล้ว
waiting_clock = []         # ค่าที่อ่านตอนยังไม่มีเวลา (เวลาแบบ monotonic, ข้อมูล)


def check_sensors(found):
    """เซนเซอร์บางตัวเสียครบ lost_rounds รอบ และยังมีตัวอื่นอ่านได้ -> แจ้งครั้งเดียว"""
    for addr in (1, 2, 3):
        if any(r["addr"] == addr for r in found):
            sensor_fails[addr] = 0
            sensor_reported.discard(addr)
            continue
        sensor_fails[addr] = sensor_fails.get(addr, 0) + 1
        if found and addr not in sensor_reported and sensor_fails[addr] >= controller.config.get("lost_rounds", 3):
            sensor_reported.add(addr)
            outbox.append(("alert", {"type": "sensor_fault", "time": now_iso(),
                                     "message": f"เซนเซอร์ตัวที่ {addr} อ่านไม่ได้ ใช้ค่าจากตัวที่เหลือ"}))


def publish(client, topic, payload, retain=False):
    client.publish(BASE + topic, json.dumps(payload, ensure_ascii=False), qos=1, retain=retain)


def handle_command(client, cmd):
    def ack(status, reason=""):
        publish(client, "ack", {"command_id": cmd.get("command_id"), "status": status, "reason": reason})

    if cmd.get("command_id") in seen_commands:
        return ack("failed", "รหัสคำสั่งซ้ำ")
    seen_commands.append(cmd.get("command_id"))
    actuator, action = cmd.get("actuator"), cmd.get("action")
    clock = cabinet_time()
    if clock is None and actuator != "estop":
        return ack("failed", "ตู้ยังไม่ได้ตั้งเวลา")
    # สั่งหยุดฉุกเฉินต้องทำเสมอ แม้นาฬิกาตู้กับเซิร์ฟเวอร์ไม่ตรงกัน
    if (actuator, action) != ("estop", "on") and clock is not None and clock > cmd.get("expires_at", 0):
        return ack("failed", "คำสั่งหมดอายุ")
    if actuator == "estop":
        controller.set_estop(action == "on")
    elif actuator in ("fan", "pump"):
        if controller.estop:
            return ack("failed", "อยู่ในโหมดหยุดฉุกเฉิน")
        if actuator == "pump" and action == "on" and time.time() < controller.locked_until:
            return ack("failed", "ปั๊มอยู่ในช่วงพัก")
        wait = controller.fan_wait_seconds(time.time())
        if actuator == "fan" and action == "on" and wait > 0:
            left = f"{math.ceil(wait / 60)} นาที" if wait > 60 else f"{wait} วินาที"
            return ack("failed", f"พัดลมอยู่ในช่วงพัก รออีก {left}")
        if action == "auto":
            controller.manual.pop(actuator, None)
        else:
            # เปิดเองมีเวลาหมดอายุ ปิดเองปิดค้างจนกว่าจะสั่งใหม่
            expires = time.time() + float(cmd.get("duration_s") or 300) if action == "on" else None
            controller.set_manual(actuator, action == "on", expires)
    else:
        return ack("failed", "ไม่รู้จักอุปกรณ์")
    tick(client)
    ack("done")


def on_message(client, userdata, message):
    try:
        data = json.loads(message.payload)
        topic = message.topic.removeprefix(BASE)
        if topic == "command":
            handle_command(client, data)
        elif topic == "config":
            controller.config.update(data)
            tick(client)
        elif topic == "server":
            server["online"] = bool(data.get("online"))
        elif topic == "sim":
            weather.update({k: data[k] for k in weather if k in data})
            tick(client)
    except (ValueError, TypeError, KeyError) as error:
        print("ข้อความไม่ถูกต้อง:", error)


def readings():
    if weather["sensor_fail"]:
        return []
    return [{"addr": a,
             "temp": round(weather["temp"] + random.uniform(-0.3, 0.3), 1),
             "hum": round(min(100, max(0, weather["hum"] + random.uniform(-1, 1))), 1)}
            for a in (1, 2, 3) if a != weather["sensor_fail_addr"]]


last_readings = []


def tick(client):
    global last_readings
    last_readings = readings()
    ok = bool(last_readings)
    temp = statistics.median(r["temp"] for r in last_readings) if ok else None
    hum = statistics.median(r["hum"] for r in last_readings) if ok else None
    check_sensors(last_readings)
    now = time.time()
    clock = cabinet_time()
    for kind, message in controller.step(now, "" if clock is None else datetime.fromtimestamp(clock).strftime("%Y-%m-%d %H:%M"), temp, hum, not ok):
        outbox.append(("alert", {"type": kind, "message": message, "time": now_iso()}))
    events, controller.events = controller.events, []
    for event in events:
        outbox.append(("event", {**event, "time": now_iso()}))
    publish(client, "state", {
        "time": now_iso(), "temp": temp, "hum": hum, "sensors": last_readings,
        "fan": controller.fan, "pump": controller.pump, "estop": controller.estop,
        "mode": controller.mode(now), "manual": list(controller.manual), "locked_seconds": max(0, int(controller.locked_until - now)), "fan_wait_seconds": controller.fan_wait_seconds(now),
        "sim": weather,
    }, retain=True)


def main():
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="cabinet-gh1")
    client.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
    client.on_connect = lambda c, *_: [c.subscribe(BASE + t, qos=1) for t in ("command", "config", "sim", "server")]
    client.on_disconnect = lambda *_: server.update(online=False)
    client.on_message = on_message
    client.reconnect_delay_set(1, 5)
    client.connect_async(os.environ.get("MQTT_HOST", "127.0.0.1"), int(os.environ.get("MQTT_PORT", 1883)))
    client.loop_start()

    seq, last_sent = int(time.time()), 0.0
    while True:
        tick(client)
        if time.time() - last_sent >= controller.config.get("record_seconds", TELEMETRY_S):
            last_sent = time.time()
            waiting_clock.extend((time.monotonic(), r) for r in last_readings)
            del waiting_clock[:-outbox.maxlen]
        # ได้เวลาแล้วจึงใส่ read_at/seq โดยคำนวณย้อนจากตอนที่อ่าน
        clock = cabinet_time()
        if clock is not None:
            for read_at, r in waiting_clock:
                seq += 1
                outbox.append(("telemetry", {"addr": r["addr"], "temp": r["temp"], "hum": r["hum"],
                                             "read_at": iso(clock - (time.monotonic() - read_at)), "seq": seq}))
            waiting_clock.clear()
        # ส่งเมื่อเซิร์ฟเวอร์พร้อมเท่านั้น ไม่อย่างนั้น broker รับแล้วทิ้ง
        while outbox and server["online"] and client.is_connected():
            publish(client, *outbox.popleft())
        time.sleep(TICK_S)


if __name__ == "__main__":
    main()
