# ติดตั้งระบบจริงบน VM

VM ต้องมี git, Docker Engine และ compose plugin ชุดนี้ไม่มีตู้จำลอง ใช้กับตู้จริงเท่านั้น

```
ผู้ใช้ --HTTPS 443--> caddy --> app --> db
ตู้ ESP32 --MQTT 1883--> mqtt <--> app
```

## ติดตั้ง
รันจากโฟลเดอร์หลักของ repo

```bash
./deploy/init-env.sh IP_ของ_VM ชื่อโดเมน
```

```bash
docker compose -f deploy/docker-compose.yml up -d --build --wait
```

- ไม่มีโดเมนให้ใส่แค่ IP
- คำสั่งแรกสุ่มรหัสผ่านลง `deploy/.env` (อ่านได้เฉพาะเจ้าของไฟล์) รหัสครั้งแรกของ `keeper` และ `admin` อยู่ในนั้น เข้าเว็บแล้วเปลี่ยนได้เลย
- `DB_PASSWORD` มีผลเฉพาะตอนสร้างฐานข้อมูลครั้งแรก ห้ามแก้ทีหลัง
- VM รีบูตแล้วทุกอย่างกลับมาเอง ถ้า Docker ถูกตั้งให้เปิดพร้อมเครื่อง (`sudo systemctl enable docker`)

## บัญชี MQTT และการตั้งตู้
| บัญชี | ใช้ที่ | ทำอะไรได้ |
|---|---|---|
| `cabinet` | ตู้ | ส่งค่าที่วัดได้ สถานะ และแจ้งเตือน ส่งคำสั่งหรือแก้ค่าตั้งผ่าน MQTT ไม่ได้ |
| `backend` | server เท่านั้น | ส่งคำสั่งและค่าตั้ง ห้ามเอาไปใส่ในตู้ |

ที่ `http://<IP ของตู้>/wifi` กรอก IP ของ VM, พอร์ต 1883, ชื่อผู้ใช้ `cabinet` และรหัสจาก `MQTT_CABINET_PASSWORD` ใน `deploy/.env`

- เปลี่ยนรหัส MQTT: แก้ใน `deploy/.env` รันคำสั่งที่สองอีกครั้ง ถ้าเป็นรหัสของ `cabinet` ให้แก้ที่ตู้ด้วย
- บัญชีละหนึ่งการเชื่อมต่อ: ถ้าใช้บัญชี `cabinet` จากเครื่องอื่นระหว่างที่ตู้ต่ออยู่ ตู้จะหลุดสลับไปมา
- สิทธิ์อยู่ใน `deploy/mosquitto/acl` เพิ่มหัวข้อ MQTT ใหม่ในโค้ดต้องเพิ่มที่นี่ด้วย ไม่งั้นข้อความหายเงียบๆ

## HTTPS
ตั้ง `TLS` ใน `deploy/.env` แล้วรันคำสั่งที่สองอีกครั้ง

| กรณี | ค่าของ `TLS` |
|---|---|
| มีแค่ IP (ชั่วคราว เบราว์เซอร์จะเตือน) | `internal` |
| มีโดเมน และมหาวิทยาลัยให้ใบรับรอง | `/certs/fullchain.pem /certs/privkey.pem` แล้ววางสองไฟล์นี้ใน `deploy/certs/` |
| มีโดเมน และเข้าพอร์ต 80/443 จากอินเทอร์เน็ตได้ | อีเมลของผู้ดูแล (ขอ Let's Encrypt และต่ออายุเอง) |

ใบรับรองจากมหาวิทยาลัยต้องเปลี่ยนไฟล์เองก่อนหมดอายุ แล้วรัน `docker compose -f deploy/docker-compose.yml restart caddy`

## พอร์ต
เปิดออกเฉพาะ 80, 443 และ 1883 (1883 ไม่เข้ารหัส ให้ไฟร์วอลล์ของ ITDS รับเฉพาะจากตู้)
**`ufw` กั้นพอร์ตที่ Docker เปิดไม่ได้** ต้องลองต่อจากเครื่องนอกวงจริง ห้ามสรุปจาก `ufw status`

## ถ้ามหาวิทยาลัยมี proxy/HTTPS กลางให้
ไม่ต้องใช้ caddy ของเรา ผู้ใช้จะเข้าผ่าน proxy ของมหาวิทยาลัยมาที่ `app` พอร์ต 8000 โดยตรง ไม่ต้องแก้โค้ดของ app

**ลบ**
1. `deploy/docker-compose.yml`: ทั้งบล็อก `caddy:` และบรรทัด `caddy_data:` ท้ายไฟล์
2. ไฟล์ `deploy/Caddyfile` และโฟลเดอร์ `deploy/certs/` (ถ้ามีกุญแจจริงอยู่ เก็บสำรองก่อน)
3. `SITE_ADDRESS` และ `TLS` ใน `deploy/env.example` และ `deploy/.env`
4. หัวข้อ "HTTPS" ในไฟล์นี้

**แก้** บล็อก `app:` ใน `deploy/docker-compose.yml`

```yaml
    environment:
      FORWARDED_ALLOW_IPS: "IP_ของ_proxy"   # แทน "*"
    ports:
      - "${MQTT_BIND}:8000:8000"            # เพิ่ม
```

ต้องเปลี่ยน `*` เป็น IP ของ proxy เสมอ เพราะพอร์ต 8000 เปิดออกนอกแล้ว ถ้าปล่อยเป็น `*` ใครก็ปลอม IP เพื่อลองรหัสผ่านได้ไม่จำกัด

แล้วรัน (`--remove-orphans` เอาคอนเทนเนอร์ caddy เดิมออก ข้อมูลในฐานข้อมูลอยู่ครบ)

```bash
docker compose -f deploy/docker-compose.yml up -d --build --wait --remove-orphans
```

**ขอ ITDS**
- ส่งต่อมาที่ `http://IP_ของ_VM:8000` และแนบ IP ของผู้ใช้ใน `X-Forwarded-For`
- รอคำตอบอย่างน้อย 15 วินาที (การสั่งงานรอผลจากตู้ถึง 10 วินาที)
- ไฟร์วอลล์: 8000 รับเฉพาะจาก proxy และปิด 80/443 ของ VM

## ดูแลระบบ
อัปเดตเป็นเวอร์ชันล่าสุด (ข้อมูลอยู่ครบ):

```bash
git pull && docker compose -f deploy/docker-compose.yml up -d --build --wait
```

ดูสถานะ:

```bash
docker compose -f deploy/docker-compose.yml ps
```

ดู log:

```bash
docker compose -f deploy/docker-compose.yml logs --tail 100 app
```

หยุด (ข้อมูลอยู่ครบ):

```bash
docker compose -f deploy/docker-compose.yml stop
```

### ย้อนกลับไปเวอร์ชันก่อน
สำรองข้อมูลก่อน แล้วดูรายการเวอร์ชัน:

```bash
git log --oneline -10
```

เปลี่ยน `รหัสเวอร์ชัน` เป็นตัวที่ต้องการ:

```bash
git checkout รหัสเวอร์ชัน && docker compose -f deploy/docker-compose.yml up -d --build --wait
```

กลับมาเวอร์ชันล่าสุด: `git switch main` แล้วรันคำสั่งอัปเดตด้านบน การย้อนเวอร์ชันเปลี่ยนแค่โปรแกรม ไม่ย้อนข้อมูล

## สำรองข้อมูล
สำรองทั้งฐานข้อมูล: ค่าเซนเซอร์ ประวัติ ค่าตั้ง และบัญชีผู้ใช้ ทำตอนระบบเปิดอยู่ได้

```bash
mkdir -p ~/greenhouse-backups && ./deploy/backup.sh ~/greenhouse-backups
```

ได้ไฟล์ `greenhouse-วันที่-เวลา.dump` เฉพาะเมื่อสำเร็จ ถ้าล้มเหลวจะบอกและไม่เหลือไฟล์ที่ดูเหมือนสมบูรณ์

**ตั้งให้ทำทุกวันตอนตีสอง:** รัน `crontab -e` แล้วเพิ่มบรรทัดนี้ (แก้ที่อยู่ให้ตรงกับเครื่อง ผู้ใช้ต้องรัน `docker` ได้โดยไม่ใช้ sudo)

```
0 2 * * * /home/ผู้ใช้/esp32-blynk-controller/deploy/backup.sh /home/ผู้ใช้/greenhouse-backups >> /home/ผู้ใช้/greenhouse-backups/backup.log 2>&1
```

- **คัดลอกไฟล์ออกไปเก็บนอก VM ด้วย** ถ้า VM เสีย ไฟล์ที่อยู่ในเครื่องเดียวกันหายไปด้วย
- ไม่มีการแจ้งเตือนเมื่อสำรองไม่สำเร็จ ให้ดู `backup.log` หรือวันที่ของไฟล์ล่าสุดเป็นระยะ
- ไม่ลบไฟล์เก่าเอง ต้องลบเองเมื่อดิสก์ใกล้เต็ม
- ในไฟล์มีรหัสผ่านผู้ใช้แบบเข้ารหัสทางเดียว อย่าวางในที่สาธารณะ
- ไม่รวม `deploy/.env` และใบรับรอง

## กู้คืนข้อมูล
**1. กู้ลงฐานข้อมูลใหม่** ฐานที่ใช้งานอยู่ไม่เปลี่ยน แล้วดูว่าจำนวนแถวสมเหตุสมผล

```bash
./deploy/restore.sh ~/greenhouse-backups/ชื่อไฟล์.dump
```

**2. สลับไปใช้ข้อมูลที่กู้** ฐานเดิมเก็บไว้ในชื่อ `greenhouse_old` ข้อมูลที่เข้ามาหลังเวลาสำรองจะไม่อยู่ในฐานที่กู้

```bash
docker compose -f deploy/docker-compose.yml stop app
```

```bash
docker compose -f deploy/docker-compose.yml exec db psql -U greenhouse -d postgres -v ON_ERROR_STOP=1 -c 'ALTER DATABASE greenhouse RENAME TO greenhouse_old' -c 'ALTER DATABASE greenhouse_restore RENAME TO greenhouse'
```

```bash
docker compose -f deploy/docker-compose.yml up -d --wait
```

รหัสผ่านเว็บจะกลับเป็นของตอนที่สำรอง ถ้าจะกู้ซ้ำอีกครั้ง ฐานชื่อ `greenhouse_old` หรือ `greenhouse_restore` ที่ค้างอยู่ต้องเปลี่ยนชื่อก่อน

**VM ใหม่:** ติดตั้งตามปกติก่อน แล้วทำข้อ 1 และ 2 `deploy/.env` สร้างใหม่ได้ แต่ต้องใส่รหัส `cabinet` ใหม่ที่ตู้ และใส่ค่า Telegram อีกครั้ง

**ห้ามใช้ `down -v` หรือ `docker volume prune`** เพราะลบฐานข้อมูลทิ้งทั้งหมด
