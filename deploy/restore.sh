#!/bin/bash
# กู้ไฟล์สำรองลงฐานข้อมูลใหม่ชื่อ greenhouse_restore: ./deploy/restore.sh ไฟล์.dump
# ไม่แตะฐานข้อมูลที่ใช้งานอยู่ การสลับไปใช้ข้อมูลที่กู้ดูใน deploy/README.md
set -euo pipefail

if [ $# -ne 1 ] || [ ! -f "$1" ]; then
  echo "วิธีใช้: ./deploy/restore.sh ไฟล์.dump" >&2; exit 1
fi
file="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
cd "$(dirname "$0")"
db() { docker compose exec -T db "$@"; }

db createdb -U greenhouse greenhouse_restore   # มีอยู่แล้วจะหยุดตรงนี้
if ! db pg_restore -U greenhouse -d greenhouse_restore --single-transaction < "$file"; then
  db dropdb -U greenhouse greenhouse_restore   # ลบเฉพาะฐานเปล่าที่เพิ่งสร้าง
  echo "กู้ข้อมูลไม่สำเร็จ ฐานข้อมูลที่ใช้งานอยู่ไม่เปลี่ยน" >&2; exit 1
fi

echo "จำนวนแถว (ฐานที่ใช้งานอยู่อาจมากกว่า เพราะมีข้อมูลเข้าหลังสำรอง)"
for name in greenhouse greenhouse_restore; do
  echo "- $name: $(db psql -U greenhouse -d "$name" -Atc "SELECT 'readings ' || (SELECT count(*) FROM readings)
    || ', commands ' || (SELECT count(*) FROM commands) || ', alerts ' || (SELECT count(*) FROM alerts)
    || ', users ' || (SELECT count(*) FROM users) || ', ค่าล่าสุด ' || coalesce((SELECT max(read_at)::text FROM readings), '-')" < /dev/null)"
done
