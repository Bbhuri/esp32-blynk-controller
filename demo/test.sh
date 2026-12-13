#!/bin/bash
# ทดสอบทั้งระบบ: ./demo/test.sh        เปิดชุดทดสอบค้างไว้ที่ http://localhost:8010: ./demo/test.sh serve
# ตู้ที่ใช้ทดสอบคือโค้ด C++ (ต้องมี .venv-pio และเคยรัน pio test -e native) ใช้ตัวจำลอง Python: CABINET=py ./demo/test.sh
set -e
cd "$(dirname "$0")"
set -a; . tests/test.env; set +a
docker compose -f tests/compose.yml up -d --wait
trap 'docker compose -f tests/compose.yml stop' EXIT
(cd web && npm run build)
export CABINET="${CABINET:-cpp}"
export DEFAULT_CHECK_SECONDS=2 DEFAULT_RECORD_SECONDS=5 DEFAULT_FAN_REST_SECONDS=5
SIM_SCRIPT=device_sim.py
if [ "$CABINET" = cpp ]; then
  ../host/build.sh
  SIM_SCRIPT=vcab_bridge.py
fi
if [ "$1" = serve ]; then
  (cd simulator && exec ../.venv/bin/python "$SIM_SCRIPT") &
  SIM=$!
  trap 'kill $SIM 2>/dev/null; docker compose -f tests/compose.yml stop' EXIT
  .venv/bin/uvicorn app:app --app-dir server --host 127.0.0.1 --port "$APP_PORT"
else
  .venv/bin/python -m unittest discover -s simulator
  .venv/bin/python tests/e2e.py
fi
