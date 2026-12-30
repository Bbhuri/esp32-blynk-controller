#!/bin/bash
# สร้าง deploy/.env พร้อมรหัสผ่านสุ่ม: ./deploy/init-env.sh IP_ของ_VM [ชื่อโดเมน]
# ไม่เขียนทับไฟล์เดิม และไม่แสดงรหัสผ่านบนจอ
set -euo pipefail
cd "$(dirname "$0")"

ip="${1:-}" site="${2:-${1:-}}"
if ! [[ $ip =~ ^[0-9]+(\.[0-9]+){3}$ && $site =~ ^[A-Za-z0-9.-]+$ ]]; then
  echo "วิธีใช้: ./deploy/init-env.sh IP_ของ_VM [ชื่อโดเมน]" >&2; exit 1
fi
if [ -e .env ]; then
  echo "มี deploy/.env อยู่แล้ว ไม่เขียนทับ (จะแก้ค่าให้เปิดไฟล์นั้นแก้เอง)" >&2; exit 1
fi

# สุ่มให้ครบก่อนค่อยเขียนไฟล์ ถ้าสุ่มไม่สำเร็จจะไม่ได้ไฟล์ที่รหัสว่าง
cabinet=$(openssl rand -hex 16) backend=$(openssl rand -hex 16) db=$(openssl rand -hex 16) jwt=$(openssl rand -hex 32)
keeper=$(openssl rand -hex 6) admin=$(openssl rand -hex 6)
umask 077
set -o noclobber
sed -e "s/^SITE_ADDRESS=.*/SITE_ADDRESS=$site/" -e "s/^MQTT_BIND=.*/MQTT_BIND=$ip/" \
    -e "s/^MQTT_CABINET_PASSWORD=.*/MQTT_CABINET_PASSWORD=$cabinet/" \
    -e "s/^MQTT_BACKEND_PASSWORD=.*/MQTT_BACKEND_PASSWORD=$backend/" -e "s/^DB_PASSWORD=.*/DB_PASSWORD=$db/" \
    -e "s/^JWT_SECRET=.*/JWT_SECRET=$jwt/" -e "s/^KEEPER_PASSWORD=.*/KEEPER_PASSWORD=$keeper/" \
    -e "s/^ADMIN_PASSWORD=.*/ADMIN_PASSWORD=$admin/" env.example > .env
echo "สร้าง deploy/.env แล้ว รหัสผ่านของ keeper และ admin อยู่ในไฟล์นั้น"
