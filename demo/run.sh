#!/bin/bash
# เปิดชุด demo ทั้งหมด: ./demo/run.sh  (หยุดด้วย Ctrl+C)  ไม่ลบข้อมูลใดๆ
set -e
cd "$(dirname "$0")"

# ครั้งแรก: สุ่มรหัสผ่านของ demo เก็บใน .env (ไม่เข้า git)
if [ ! -f .env ]; then
  gen() { openssl rand -hex 6; }
  cat > .env <<EOF
MQTT_USER=cabinet
MQTT_PASSWORD=$(gen)
DB_PASSWORD=$(gen)
JWT_SECRET=$(openssl rand -hex 32)
KEEPER_PASSWORD=$(gen)
ADMIN_PASSWORD=$(gen)
EOF
fi
set -a; . ./.env; set +a

if curl -s -o /dev/null http://127.0.0.1:8000; then
  echo "มี demo รันอยู่แล้วที่ http://localhost:8000"; exit 1
fi
# รอบเวลาของ demo สั้นกว่าของจริง (10/60 วินาที) เพื่อให้เห็นผลเร็ว แก้ได้ที่หน้า "ตั้งค่า"
export ENABLE_SIM=1  # แผงจำลองสภาพอากาศและ /docs (ระบบจริงไม่ตั้ง)
export DEFAULT_CHECK_SECONDS=2 DEFAULT_RECORD_SECONDS=5 DEFAULT_FAN_REST_SECONDS=5
docker compose up -d --wait
(cd web && { [ -d node_modules ] || npm install; } && npm run build)

# ตู้ของ demo: ค่าเริ่มต้นคือโค้ด C++ ชุดเดียวกับบอร์ด (CABINET=py ใช้ตัวจำลอง Python แทน)
SIM_SCRIPT=device_sim.py
if [ "${CABINET:-cpp}" = cpp ]; then
  if ../host/build.sh; then SIM_SCRIPT=vcab_bridge.py
  else echo "คอมไพล์ตู้ C++ ไม่ได้ ใช้ตัวจำลอง Python แทน"; fi
fi
(cd simulator && exec ../.venv/bin/python "$SIM_SCRIPT") &
SIM=$!
trap 'kill $SIM 2>/dev/null' EXIT
echo "เปิดหน้าเว็บที่ http://localhost:8000  (ผู้ใช้ keeper หรือ admin รหัสอยู่ใน demo/.env)"
.venv/bin/uvicorn app:app --app-dir server --host 127.0.0.1 --port 8000
