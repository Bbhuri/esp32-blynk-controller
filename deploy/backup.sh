#!/bin/bash
# สำรองฐานข้อมูล: ./deploy/backup.sh โฟลเดอร์ปลายทาง
# ได้ไฟล์ greenhouse-วันที่-เวลา.dump เฉพาะเมื่อสำเร็จ ล้มเหลวจะออกด้วยรหัสผิดพลาด  ไม่ลบไฟล์เก่าเอง
set -euo pipefail
umask 077   # ในไฟล์มีบัญชีผู้ใช้ ให้อ่านได้เฉพาะเจ้าของ

if [ $# -ne 1 ] || [ ! -d "$1" ]; then
  echo "วิธีใช้: ./deploy/backup.sh โฟลเดอร์ปลายทาง (ต้องมีอยู่แล้ว)" >&2; exit 1
fi
dir="$(cd "$1" && pwd)"
cd "$(dirname "$0")"

file="$dir/greenhouse-$(date +%Y%m%d-%H%M%S).dump"
part="$(mktemp "$dir/.greenhouse-XXXXXX")"
trap 'rm -f "$part"' EXIT
trap 'echo "$(date "+%F %T") สำรองข้อมูลไม่สำเร็จ" >&2' ERR

docker compose exec -T db pg_dump -U greenhouse -Fc greenhouse > "$part"
# อ่านไฟล์ที่ได้จนจบ ไฟล์ขาดหรือเสียจะไม่ผ่านตรงนี้
docker compose exec -T db pg_restore -f /dev/null < "$part"
test ! -e "$file"      # ไม่เขียนทับไฟล์เดิม
mv "$part" "$file"     # ตั้งชื่อจริงเมื่อครบแล้วเท่านั้น
echo "$(date "+%F %T") สำรองแล้ว: $file ($(du -h "$file" | cut -f1))"
