"""ส่งแจ้งเตือนด่วนเข้า Telegram จากเซิร์ฟเวอร์เท่านั้น (ตู้ไม่เก็บ token)

คิวคือคอลัมน์ notify_status ในตาราง alerts: pending -> sent / failed  เธรดนี้แยกจาก MQTT
เน็ตช้าหรือ Telegram ล่มจึงไม่ทำให้รับข้อมูลจากตู้สะดุด
URL ของ Telegram มี token อยู่ข้างใน ห้าม log URL หรือข้อความ exception ดิบ
"""
import json
import os
import time
import urllib.error
import urllib.request
from datetime import timedelta, timezone

URGENT = {"sensor_lost", "sensor_fault", "cabinet_offline", "clock_drift", "clock_unsynced",
          "pump_cutoff", "watering_skipped"}
TITLES = {
    "sensor_lost": "เซนเซอร์เสียทุกตัว", "sensor_fault": "เซนเซอร์เสียบางตัว", "cabinet_offline": "ตู้ควบคุมออฟไลน์",
    "clock_drift": "เวลาตู้ไม่ตรง", "clock_unsynced": "ตู้ยังไม่ได้ตั้งเวลา",
    "pump_cutoff": "ปั๊มถูกตัด", "watering_skipped": "ข้ามรอบรดน้ำ",
}
THAI_TIME = timezone(timedelta(hours=7))
GIVE_UP = timedelta(hours=24)
MAX_WAIT_S = 300

# ไม่ตั้งตัวใดตัวหนึ่ง = ปิดการส่ง ระบบอื่นทำงานปกติ
TOKEN = os.environ.get("TELEGRAM_BOT_TOKEN", "").strip()
CHAT_ID = os.environ.get("TELEGRAM_CHAT_ID", "").strip()
API_BASE = os.environ.get("TELEGRAM_API_BASE", "").strip() or "https://api.telegram.org"


def enabled():
    return bool(TOKEN and CHAT_ID)


def send(text):
    """คืน (ผล, วินาทีที่ต้องรอ) ผล = sent / failed / retry"""
    try:
        request = urllib.request.Request(
            f"{API_BASE}/bot{TOKEN}/sendMessage", data=json.dumps({"chat_id": CHAT_ID, "text": text}).encode(),
            headers={"Content-Type": "application/json"})
        with urllib.request.urlopen(request, timeout=10):
            return "sent", 0
    except urllib.error.HTTPError as error:
        print(f"ส่ง Telegram ไม่สำเร็จ: HTTP {error.code}")
        if error.code in (400, 401, 403):  # token หรือ chat id ผิด ลองอีกก็ไม่ได้
            return "failed", 0
        wait = 0
        if error.code == 429:
            try:
                wait = int(json.loads(error.read())["parameters"]["retry_after"])
            except (ValueError, KeyError, TypeError):
                pass
        return "retry", wait
    except Exception as error:  # เน็ตล่ม DNS หมดเวลา ฯลฯ: บอกแค่ชนิด
        print("ส่ง Telegram ไม่สำเร็จ:", type(error).__name__)
        return "retry", 0


def send_pending(query, next_try):
    """ส่งแถว pending ที่ถึงเวลา เรียงจากเก่าไปใหม่ next_try = id -> เวลาที่ลองใหม่ได้ (อยู่ในหน่วยความจำ)"""
    rows = query(
        "SELECT a.id, a.type, a.message, a.created_at, a.notify_tries, a.notify_queued_at < now() - %s AS expired, "
        "g.name AS greenhouse FROM alerts a LEFT JOIN greenhouses g ON g.id=a.greenhouse_id "
        "WHERE a.notify_status='pending' ORDER BY a.id LIMIT 20", (GIVE_UP,))
    for row in rows:
        if row["expired"]:
            query("UPDATE alerts SET notify_status='failed' WHERE id=%s", (row["id"],))
            continue
        if time.monotonic() < next_try.get(row["id"], 0):
            break  # รักษาลำดับ และไม่ยิงซ้ำตอนปลายทางยังล่ม
        when = row["created_at"].astimezone(THAI_TIME).strftime("%d/%m/%Y %H:%M:%S")
        result, wait = send(f"{row['greenhouse'] or 'โรงเรือน'}: {TITLES.get(row['type'], row['type'])}\n"
                            f"{row['message']}\nเวลา {when} น.")
        if result == "retry":
            wait = wait or min(MAX_WAIT_S, 2 ** min(row["notify_tries"] + 1, 9))
            next_try[row["id"]] = time.monotonic() + wait
            query("UPDATE alerts SET notify_tries=notify_tries+1 WHERE id=%s", (row["id"],))
            break
        query("UPDATE alerts SET notify_status=%s, notify_tries=notify_tries+1 WHERE id=%s", (result, row["id"]))
        next_try.pop(row["id"], None)
        time.sleep(1)  # Telegram รับได้ราว 1 ข้อความต่อวินาทีต่อห้อง


def run(stop, query):
    next_try = {}
    while not stop.wait(1):
        try:
            send_pending(query, next_try)
        except Exception as error:  # ฐานข้อมูลสะดุดต้องไม่ทำให้เธรดตาย
            print("คิวแจ้งเตือนผิดพลาด:", type(error).__name__)
