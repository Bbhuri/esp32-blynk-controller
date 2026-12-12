"""ต่อตู้เสมือน (host/build/vcab, โค้ด C++ ชุดเดียวกับบอร์ด) เข้ากับ MQTT
ตู้คุยผ่าน stdin/stdout ส่วนสะพานนี้แค่ส่งต่อข้อความและบอกตู้ว่า broker หลุดไหม ไม่มีกฎควบคุมอยู่ที่นี่"""
import os
import subprocess
import threading
from pathlib import Path

import paho.mqtt.client as mqtt

BASE = "gl/gh1/"
VCAB = Path(__file__).resolve().parents[2] / "host/build/vcab"
TOPICS = ("command", "config", "sim", "server")


def main():
    cabinet = subprocess.Popen([str(VCAB)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
    lock = threading.Lock()

    def to_cabinet(topic, payload):
        with lock:
            try:
                cabinet.stdin.write(f"{topic}\t{payload}\n")
                cabinet.stdin.flush()
            except (BrokenPipeError, ValueError):
                os._exit(1)

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="cabinet-gh1")
    client.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
    client.on_connect = lambda c, *_: [c.subscribe(BASE + t, qos=1) for t in TOPICS]
    client.on_disconnect = lambda *_: to_cabinet("server", '{"online": false}')
    client.on_message = lambda c, u, m: to_cabinet(m.topic.removeprefix(BASE), m.payload.decode("utf-8", "replace"))
    client.reconnect_delay_set(1, 5)
    client.connect_async(os.environ.get("MQTT_HOST", "127.0.0.1"), int(os.environ.get("MQTT_PORT", 1883)))
    client.loop_start()

    for line in cabinet.stdout:
        topic, retain, payload = line.rstrip("\n").split("\t", 2)
        if client.is_connected():
            client.publish(BASE + topic, payload, qos=1, retain=retain == "1")
    os._exit(cabinet.wait() or 1)


if __name__ == "__main__":
    main()
