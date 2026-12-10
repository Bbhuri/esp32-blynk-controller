#!/bin/bash
# ทดสอบทั้งระบบ: ./demo/test.sh        เปิดชุดทดสอบค้างไว้ที่ http://localhost:8010: ./demo/test.sh serve
set -e
cd "$(dirname "$0")"
set -a; . tests/test.env; set +a
docker compose -f tests/compose.yml up -d --wait
trap 'docker compose -f tests/compose.yml stop' EXIT
(cd web && npm run build)
if [ "$1" = serve ]; then
  (cd simulator && exec ../.venv/bin/python device_sim.py) &
  SIM=$!
  trap 'kill $SIM 2>/dev/null; docker compose -f tests/compose.yml stop' EXIT
  .venv/bin/uvicorn app:app --app-dir server --host 127.0.0.1 --port "$APP_PORT"
else
  .venv/bin/python -m unittest discover -s simulator
  .venv/bin/python tests/e2e.py
fi
