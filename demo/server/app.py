"""Backend: FastAPI + PostgreSQL + MQTT และเสิร์ฟหน้าเว็บ React ที่ build แล้ว"""
import csv
import io
import json
import os
import re
import threading
import time
import uuid
from contextlib import asynccontextmanager
from datetime import datetime, timedelta, timezone
from pathlib import Path

import bcrypt
import jwt
import paho.mqtt.client as mqtt
import psycopg
from fastapi import Depends, FastAPI, Header, HTTPException
from fastapi.responses import Response
from fastapi.staticfiles import StaticFiles
from psycopg.rows import dict_row
from pydantic import BaseModel, ConfigDict, Field

BASE = "gl/gh1/"
ROOT = Path(__file__).parent
DB_URL = f"postgresql://greenhouse:{os.environ['DB_PASSWORD']}@127.0.0.1:{os.environ.get('DB_PORT', 5433)}/greenhouse"
SECRET = os.environ["JWT_SECRET"]
ACK_TIMEOUT_S = 10

state = {"data": None, "received": 0.0}
waiting = {}  # command_id -> Event ของคำขอที่รอผลจากตู้อยู่
bus = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="backend")


def query(sql, params=(), one=False):
    with psycopg.connect(DB_URL, row_factory=dict_row, autocommit=True) as conn:
        cur = conn.execute(sql, params)
        if cur.description is None:
            return None
        return cur.fetchone() if one else cur.fetchall()


def audit(user_id, action, target=""):
    query("INSERT INTO audit_logs (user_id, action, target) VALUES (%s,%s,%s)", (user_id, action, target))


def too_long(password):
    return len(password.encode()) > 72  # ข้อจำกัดของ bcrypt


def hash_password(password):
    return bcrypt.hashpw(password.encode(), bcrypt.gensalt()).decode()


def init_db():
    for attempt in range(30):
        try:
            with psycopg.connect(DB_URL, autocommit=True) as conn:
                conn.execute((ROOT / "schema.sql").read_text(encoding="utf-8"))
            break
        except psycopg.OperationalError:
            if attempt == 29:
                raise
            time.sleep(1)
    # บัญชีทดสอบของ demo (รหัสอยู่ใน demo/.env)
    for name, env, role in (("keeper", "KEEPER_PASSWORD", "keeper"), ("admin", "ADMIN_PASSWORD", "admin")):
        query("INSERT INTO users (name, password_hash, role) VALUES (%s,%s,%s) ON CONFLICT (name) DO NOTHING",
              (name, hash_password(os.environ[env]), role))


def current_config():
    row = query("SELECT config FROM control_rules ORDER BY id DESC LIMIT 1", one=True)
    # ค่าตั้งที่บันทึกไว้ก่อนมีช่องใหม่ จะได้ค่าเริ่มต้นของช่องนั้น
    return {**DEFAULTS.model_dump(), **row["config"]} if row else None


def check_fan_long_run(data):
    """พัดลมเปิดต่อเนื่องเกินเวลาที่ตั้ง -> แจ้งเตือนอย่างเดียว ไม่ปิดพัดลม กดรับทราบแล้วนับเวลาใหม่และเตือนซ้ำเมื่อครบอีกรอบ"""
    limit = (current_config() or DEFAULTS.model_dump())["fan_alert_minutes"]
    if not data.get("fan") or not limit:
        return
    last = query("SELECT is_on, happened_at FROM device_events WHERE actuator='fan' ORDER BY happened_at DESC, id DESC LIMIT 1", one=True)
    if not last or not last["is_on"]:
        return
    on_at = since = last["happened_at"]
    alert = query("SELECT created_at, ack_at FROM alerts WHERE type='fan_long_run' ORDER BY id DESC LIMIT 1", one=True)
    if alert and alert["created_at"] > on_at:
        if alert["ack_at"] is None:
            return  # ยังไม่รับทราบ ไม่เตือนซ้อน
        since = alert["ack_at"]
    now = datetime.now(timezone.utc)
    if (now - since).total_seconds() < limit * 60:
        return
    minutes = (now - on_at).total_seconds() / 60
    duration = f"{minutes / 60:.1f} ชั่วโมง" if minutes >= 60 else f"{max(1, round(minutes))} นาที"
    temp = f" อุณหภูมิ {data['temp']} °C" if data.get("temp") is not None else ""
    query("INSERT INTO alerts (greenhouse_id, type, message) VALUES (1,'fan_long_run',%s)",
          (f"พัดลมเปิดต่อเนื่อง {duration}{temp} ตรวจพัดลมและเซนเซอร์",))


# ---------- MQTT ----------
def on_connect(client, *_):
    for topic in ("telemetry", "state", "ack", "alert", "event", "config_state"):
        client.subscribe(BASE + topic, qos=1)
    client.publish(BASE + "server", json.dumps({"online": True}), qos=1, retain=True)
    config = current_config()
    if config:
        client.publish(BASE + "config", json.dumps(config), qos=1, retain=True)


def on_message(client, userdata, message):
    try:
        data = json.loads(message.payload)
        topic = message.topic.removeprefix(BASE)
        if topic == "state":
            # ค่าที่ค้างใน broker (retain) เอาไว้แสดง แต่ไม่นับว่าตู้ยังออนไลน์
            state.update(data=data, received=0.0 if message.retain else time.time())
            if not message.retain:
                check_fan_long_run(data)
        elif topic == "telemetry":
            query("INSERT INTO readings (sensor_id, temperature, humidity, read_at, seq_no) VALUES (%s,%s,%s,%s,%s) "
                  "ON CONFLICT DO NOTHING", (data["addr"], data["temp"], data["hum"], data["read_at"], data["seq"]))
        elif topic == "ack":
            row = query("UPDATE commands SET status=%s, reason=%s WHERE id=%s RETURNING id",
                        (data["status"], data.get("reason", ""), data["command_id"]), one=True)
            if row:
                query("INSERT INTO command_events (command_id, status, detail) VALUES (%s,%s,%s)",
                      (row["id"], data["status"], data.get("reason", "")))
                if event := waiting.get(str(row["id"])):
                    event.set()
        elif topic == "event":
            if data["actuator"] in ("fan", "pump"):
                query("INSERT INTO device_events (greenhouse_id, actuator, is_on, reason, detail, happened_at) "
                      "VALUES (1,%s,%s,%s,%s,%s) ON CONFLICT DO NOTHING",
                      (data["actuator"], bool(data["on"]), str(data["reason"])[:40], str(data.get("detail", ""))[:40], data["time"]))
        elif topic == "config_state":
            accept_device_config(client, data)
        elif topic == "alert":
            query("INSERT INTO alerts (greenhouse_id, type, message, created_at) VALUES (1,%s,%s,%s)",
                  (data["type"], data["message"], data["time"]))
    except Exception as error:  # ข้อความเสียหนึ่งรายการต้องไม่ทำให้เธรด MQTT หยุด
        print("MQTT message error:", error)


@asynccontextmanager
async def lifespan(_):
    init_db()
    bus.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
    bus.on_connect, bus.on_message = on_connect, on_message
    bus.will_set(BASE + "server", json.dumps({"online": False}), qos=1, retain=True)
    bus.reconnect_delay_set(1, 5)
    bus.connect_async("127.0.0.1", int(os.environ.get("MQTT_PORT", 1883)))
    bus.loop_start()
    yield
    if bus.is_connected():
        bus.publish(BASE + "server", json.dumps({"online": False}), qos=1, retain=True).wait_for_publish(2)
    bus.disconnect()
    bus.loop_stop()


app = FastAPI(title="GreenLeaf demo", lifespan=lifespan)


# ---------- สิทธิ์ ----------
class Login(BaseModel):
    name: str
    password: str


def current_user(authorization: str = Header(default="")):
    try:
        claims = jwt.decode(authorization.removeprefix("Bearer "), SECRET, algorithms=["HS256"])
    except jwt.PyJWTError:
        raise HTTPException(401, "กรุณาเข้าสู่ระบบ")
    user = query("SELECT id, name, role FROM users WHERE id=%s", (int(claims["sub"]),), one=True)
    if not user:
        raise HTTPException(401, "ไม่พบผู้ใช้")
    return user


def require(role):
    def check(user=Depends(current_user)):
        if user["role"] != role:
            raise HTTPException(403, "บทบาทนี้ไม่มีสิทธิ์")
        return user
    return check


keeper, admin = require("keeper"), require("admin")


@app.post("/api/login")
def login(body: Login):
    user = query("SELECT * FROM users WHERE name=%s", (body.name,), one=True)
    if not user or too_long(body.password) or not bcrypt.checkpw(body.password.encode(), user["password_hash"].encode()):
        raise HTTPException(401, "ชื่อหรือรหัสผ่านไม่ถูกต้อง")
    token = jwt.encode({"sub": str(user["id"]), "exp": datetime.now(timezone.utc) + timedelta(hours=12)}, SECRET)
    audit(user["id"], "เข้าสู่ระบบ")
    return {"token": token, "name": user["name"], "role": user["role"]}


# ---------- ข้อมูล ----------
@app.get("/api/state")
def get_state(user=Depends(current_user)):
    online = time.time() - state["received"] < 8
    return {"online": online, "state": state["data"],
            "server_time": datetime.now().astimezone().isoformat(timespec="seconds"),
            "open_alerts": query("SELECT count(*) AS n FROM alerts WHERE ack_at IS NULL", one=True)["n"]}


@app.get("/api/readings")
def get_readings(minutes: int = 30, user=Depends(current_user)):
    minutes = max(1, min(minutes, 60 * 24 * 14))
    bucket = max(5, minutes * 60 // 120)  # รวมเป็นไม่เกินราว 120 จุด
    return query(
        "SELECT to_timestamp(floor(extract(epoch FROM read_at) / %s) * %s) AS t, "
        "percentile_cont(0.5) WITHIN GROUP (ORDER BY temperature) AS temp, "
        "percentile_cont(0.5) WITHIN GROUP (ORDER BY humidity) AS hum "
        "FROM readings WHERE read_at > now() - make_interval(mins => %s) GROUP BY 1 ORDER BY 1",
        (bucket, bucket, minutes))


@app.get("/api/export.csv")
def export_csv(user=Depends(current_user)):
    rows = query("SELECT read_at, sensor_id, temperature, humidity FROM readings ORDER BY read_at DESC LIMIT 20000")
    out = io.StringIO()
    writer = csv.writer(out)
    writer.writerow(["read_at", "sensor", "temperature_c", "humidity_pct"])
    writer.writerows([[r["read_at"].astimezone().isoformat(), r["sensor_id"], r["temperature"], r["humidity"]] for r in rows])
    return Response(out.getvalue(), media_type="text/csv",
                    headers={"Content-Disposition": "attachment; filename=readings.csv"})


# ---------- คำสั่ง ----------
class Command(BaseModel):
    actuator: str = Field(pattern="^(fan|pump|estop)$")
    action: str = Field(pattern="^(on|off|auto)$")
    duration_s: int | None = Field(default=None, ge=10, le=7200)  # ไม่ส่งมา = ใช้ manual_minutes ในค่าตั้ง


@app.post("/api/commands")
def send_command(body: Command, user=Depends(keeper)):
    if not (bus.is_connected() and time.time() - state["received"] < 8):
        raise HTTPException(503, "ตู้ควบคุมออฟไลน์")
    command_id, expires = uuid.uuid4(), time.time() + 30
    duration_s = body.duration_s or (current_config() or DEFAULTS.model_dump())["manual_minutes"] * 60
    query("INSERT INTO commands (id, user_id, actuator_id, action, duration_s, expires_at) VALUES (%s,%s,%s,%s,%s,to_timestamp(%s))",
          (command_id, user["id"], body.actuator, body.action, duration_s, expires))
    audit(user["id"], "สั่งงาน", f"{body.actuator} {body.action}")
    # รอผลจากตู้แล้วตอบกลับในคำขอเดียว หน้าเว็บจึงไม่ต้องวนถามเอง
    answered = waiting[str(command_id)] = threading.Event()
    try:
        bus.publish(BASE + "command", json.dumps({"command_id": str(command_id), "actuator": body.actuator,
                    "action": body.action, "duration_s": duration_s, "expires_at": expires}), qos=1)
        answered.wait(ACK_TIMEOUT_S)
    finally:
        waiting.pop(str(command_id), None)
    query("UPDATE commands SET status='failed', reason='ไม่ได้รับการตอบรับ' WHERE id=%s AND status='pending'", (command_id,))
    row = query("SELECT status, reason FROM commands WHERE id=%s", (command_id,), one=True)
    # ตู้ส่งสถานะใหม่ก่อนตอบรับ ค่านี้จึงเป็นค่าหลังทำคำสั่งแล้ว
    return {"command_id": str(command_id), "status": row["status"], "reason": row["reason"], "state": state["data"]}


@app.get("/api/commands")
def list_commands(user=Depends(current_user)):
    query("UPDATE commands SET status='failed', reason='ไม่ได้รับการตอบรับ' "
          "WHERE status='pending' AND created_at < now() - make_interval(secs => %s)", (ACK_TIMEOUT_S,))
    return query("SELECT c.id, c.created_at, u.name AS user, c.actuator_id, c.action, c.duration_s, c.status, c.reason "
                 "FROM commands c JOIN users u ON u.id=c.user_id ORDER BY c.created_at DESC LIMIT 50")


# ---------- ค่าตั้ง ----------
class Config(BaseModel):
    fan_on_temp: float = Field(gt=-10, lt=80)
    fan_off_temp: float = Field(gt=-10, lt=80)
    pump_on_hum: float = Field(ge=0, le=100)
    pump_off_hum: float = Field(ge=0, le=100)
    water_times: list[str] = Field(max_length=6)
    water_minutes: float = Field(gt=0, le=120)
    max_run_minutes: float = Field(gt=0, le=120)
    rest_minutes: float = Field(ge=0, le=720)
    # รอบเวลาของตู้ (ค่าของจริง 10/60 วินาที ชุด demo ตั้ง DEFAULT_CHECK_SECONDS/DEFAULT_RECORD_SECONDS ให้สั้นลง)
    check_seconds: int = Field(default=int(os.environ.get("DEFAULT_CHECK_SECONDS", 10)), ge=2, le=60)
    record_seconds: int = Field(default=int(os.environ.get("DEFAULT_RECORD_SECONDS", 60)), ge=5, le=3600)
    manual_minutes: int = Field(default=5, ge=1, le=120)
    lost_rounds: int = Field(default=3, ge=1, le=10)
    # พัดลมปิดแล้วต้องพักก่อนเปิดใหม่ (กันเปิดปิดถี่) 0 = ไม่พัก
    fan_rest_seconds: int = Field(default=int(os.environ.get("DEFAULT_FAN_REST_SECONDS", 60)), ge=0, le=600)
    # เตือนเมื่อพัดลมเปิดต่อเนื่องเกินกี่นาที (0 = ไม่เตือน) ใช้ที่เซิร์ฟเวอร์อย่างเดียว ตู้ไม่ได้ใช้ค่านี้
    fan_alert_minutes: float = Field(default=180, ge=0, le=1440)


DEFAULTS = Config(fan_on_temp=36, fan_off_temp=33, pump_on_hum=35, pump_off_hum=40, water_times=["07:00", "16:00"],
                  water_minutes=5, max_run_minutes=10, rest_minutes=60)


@app.get("/api/config")
def get_config(user=Depends(current_user)):
    return current_config() or DEFAULTS.model_dump()


def check_config(body: Config):
    if body.record_seconds < body.check_seconds:
        raise HTTPException(400, "รอบบันทึกต้องไม่ถี่กว่ารอบอ่านเซนเซอร์")
    if body.fan_off_temp >= body.fan_on_temp or body.pump_on_hum >= body.pump_off_hum:
        raise HTTPException(400, "ค่าปิดและค่าเปิดสลับกัน")
    if not all(re.fullmatch(r"([01]\d|2[0-3]):[0-5]\d", t) for t in body.water_times):
        raise HTTPException(400, "เวลารดน้ำต้องเป็นรูปแบบ HH:MM")


def config_stamp(config):
    return int((config or {}).get("updated_at_ms", 0))


def accept_device_config(client, data):
    """ตู้ส่งค่าตั้งที่แก้ที่หน้าตู้มา: ใครแก้ล่าสุดชนะ (เทียบ updated_at_ms) ค่าที่เก่ากว่าถูกทิ้งและตู้ได้ค่าของเซิร์ฟเวอร์กลับไป"""
    current = current_config()
    try:
        # ตู้ไม่รู้จักค่าที่ใช้เฉพาะเซิร์ฟเวอร์ จึงคงค่าเดิมไว้
        keep = {"fan_alert_minutes": current["fan_alert_minutes"]} if current else {}
        body = Config(**{**data, **keep})
        check_config(body)
        stamp = int(data["updated_at_ms"])
    except (HTTPException, ValueError, TypeError, KeyError) as error:
        print("config_state ไม่ถูกต้อง:", error)
        return
    if stamp <= config_stamp(current):
        if current and stamp < config_stamp(current):
            client.publish(BASE + "config", json.dumps(current), qos=1, retain=True)
        return
    config = {**body.model_dump(), "updated_at_ms": stamp}
    query("INSERT INTO control_rules (config, user_id) VALUES (%s,NULL)", (json.dumps(config),))
    audit(None, "แก้ค่าตั้งที่ตู้", json.dumps(config))
    client.publish(BASE + "config", json.dumps(config), qos=1, retain=True)


@app.put("/api/config")
def put_config(body: Config, user=Depends(keeper)):
    check_config(body)
    stamp = max(int(time.time() * 1000), config_stamp(current_config()) + 1)  # ต้องใหม่กว่าของเดิมเสมอ
    config = {**body.model_dump(), "updated_at_ms": stamp}
    query("INSERT INTO control_rules (config, user_id) VALUES (%s,%s)", (json.dumps(config), user["id"]))
    audit(user["id"], "แก้ค่าตั้ง", json.dumps(config))
    bus.publish(BASE + "config", json.dumps(config), qos=1, retain=True)
    return config


# ---------- แจ้งเตือน / ประวัติ / ผู้ใช้ ----------
@app.get("/api/alerts")
def list_alerts(user=Depends(current_user)):
    return query("SELECT a.id, a.type, a.message, a.created_at, u.name AS ack_by FROM alerts a "
                 "LEFT JOIN users u ON u.id=a.ack_by ORDER BY a.id DESC LIMIT 50")


@app.post("/api/alerts/{alert_id}/ack")
def ack_alert(alert_id: int, user=Depends(keeper)):
    query("UPDATE alerts SET ack_by=%s, ack_at=now() WHERE id=%s AND ack_at IS NULL", (user["id"], alert_id))
    return {"ok": True}


@app.get("/api/events")
def list_events(user=Depends(current_user)):
    return query("SELECT id, happened_at, actuator, is_on, reason, detail FROM device_events "
                 "ORDER BY happened_at DESC, id DESC LIMIT 100")


@app.get("/api/audit")
def list_audit(user=Depends(current_user)):
    return query("SELECT a.created_at, COALESCE(u.name, 'ตู้ควบคุม') AS user, a.action, a.target FROM audit_logs a "
                 "LEFT JOIN users u ON u.id=a.user_id ORDER BY a.id DESC LIMIT 50")


class NewUser(BaseModel):
    model_config = ConfigDict(str_strip_whitespace=True)
    name: str = Field(min_length=3, max_length=40)
    password: str = Field(min_length=8, max_length=72)
    role: str = Field(pattern="^(admin|keeper)$")


@app.get("/api/users")
def list_users(user=Depends(admin)):
    return query("SELECT id, name, role FROM users ORDER BY id")


@app.post("/api/users")
def add_user(body: NewUser, user=Depends(admin)):
    if too_long(body.password):
        raise HTTPException(400, "รหัสผ่านยาวเกินไป (ภาษาไทยได้ไม่เกิน 24 ตัว)")
    row = query("INSERT INTO users (name, password_hash, role) VALUES (%s,%s,%s) ON CONFLICT (name) DO NOTHING RETURNING id",
                (body.name, hash_password(body.password), body.role), one=True)
    if not row:
        raise HTTPException(409, "มีชื่อผู้ใช้นี้แล้ว")
    audit(user["id"], "เพิ่มผู้ใช้", body.name)
    return {"ok": True}


# ---------- จำลองสภาพอากาศ (เฉพาะ demo) ----------
class Weather(BaseModel):
    temp: float | None = Field(default=None, gt=-10, lt=80)
    hum: float | None = Field(default=None, ge=0, le=100)
    sensor_fail: bool | None = None


@app.post("/api/sim")
def simulate(body: Weather, user=Depends(keeper)):
    bus.publish(BASE + "sim", json.dumps(body.model_dump(exclude_none=True)), qos=1)
    return {"ok": True}


dist = ROOT.parent / "web" / "dist"
if dist.exists():
    app.mount("/", StaticFiles(directory=dist, html=True), name="web")
