-- ตารางตาม ER Diagram ในบทที่ 3
CREATE TABLE IF NOT EXISTS users (
  id serial PRIMARY KEY,
  name text UNIQUE NOT NULL,
  password_hash text NOT NULL,
  role text NOT NULL CHECK (role IN ('admin','keeper'))
);
-- เพิ่มทุกครั้งที่เปลี่ยนรหัสผ่าน ทำให้ token เก่าใช้ไม่ได้
ALTER TABLE users ADD COLUMN IF NOT EXISTS token_version int NOT NULL DEFAULT 0;
CREATE TABLE IF NOT EXISTS greenhouses (id serial PRIMARY KEY, name text NOT NULL, location text, crop_name text);
CREATE TABLE IF NOT EXISTS sensors (
  id serial PRIMARY KEY, greenhouse_id int REFERENCES greenhouses, address int UNIQUE, type text, position text
);
CREATE TABLE IF NOT EXISTS actuators (id text PRIMARY KEY, greenhouse_id int REFERENCES greenhouses, type text);
CREATE TABLE IF NOT EXISTS readings (
  id bigserial PRIMARY KEY, sensor_id int REFERENCES sensors,
  temperature real, humidity real,
  read_at timestamptz NOT NULL, received_at timestamptz NOT NULL DEFAULT now(), seq_no bigint,
  UNIQUE (sensor_id, seq_no)            -- คัดข้อมูลซ้ำตอนส่งย้อนหลัง
);
CREATE INDEX IF NOT EXISTS readings_time ON readings (read_at);
CREATE TABLE IF NOT EXISTS control_rules (
  id serial PRIMARY KEY, config jsonb NOT NULL, user_id int REFERENCES users, created_at timestamptz DEFAULT now()
);
CREATE TABLE IF NOT EXISTS commands (
  id uuid PRIMARY KEY, user_id int REFERENCES users, actuator_id text REFERENCES actuators,
  action text NOT NULL, duration_s int, expires_at timestamptz NOT NULL,
  status text NOT NULL DEFAULT 'pending', reason text, created_at timestamptz DEFAULT now()
);
CREATE TABLE IF NOT EXISTS command_events (
  id serial PRIMARY KEY, command_id uuid REFERENCES commands, status text, detail text, created_at timestamptz DEFAULT now()
);
CREATE TABLE IF NOT EXISTS alerts (
  id serial PRIMARY KEY, greenhouse_id int REFERENCES greenhouses, type text, message text,
  created_at timestamptz DEFAULT now(), ack_by int REFERENCES users, ack_at timestamptz
);
-- การส่ง Telegram: NULL = ไม่ต้องส่ง (รวมแถวเก่าก่อนมีคอลัมน์นี้), pending, sent, failed
ALTER TABLE alerts ADD COLUMN IF NOT EXISTS notify_status text;
ALTER TABLE alerts ADD COLUMN IF NOT EXISTS notify_tries int NOT NULL DEFAULT 0;
ALTER TABLE alerts ADD COLUMN IF NOT EXISTS notify_queued_at timestamptz;
CREATE TABLE IF NOT EXISTS device_events (   -- พัดลม/ปั๊มเปิดปิดเมื่อไรและเพราะอะไร (รวมที่ตู้ทำเองอัตโนมัติ)
  id serial PRIMARY KEY, greenhouse_id int REFERENCES greenhouses, actuator text NOT NULL, is_on boolean NOT NULL,
  reason text NOT NULL, detail text, happened_at timestamptz NOT NULL,
  UNIQUE (greenhouse_id, actuator, is_on, happened_at)   -- คัดซ้ำตอนส่งย้อนหลัง
);
CREATE TABLE IF NOT EXISTS audit_logs (
  id serial PRIMARY KEY, user_id int REFERENCES users, action text, target text, created_at timestamptz DEFAULT now()
);
INSERT INTO greenhouses (id, name, location, crop_name) VALUES (1, 'โรงเรือน 1', 'พื้นที่สาธิต', 'ผักใบเขียว')
  ON CONFLICT DO NOTHING;
INSERT INTO sensors (id, greenhouse_id, address, type, position)
  SELECT n, 1, n, 'XY-MD02', 'จุดที่ ' || n FROM generate_series(1,3) n ON CONFLICT DO NOTHING;
INSERT INTO actuators (id, greenhouse_id, type) VALUES ('fan',1,'พัดลม'), ('pump',1,'ปั๊มน้ำ'), ('estop',1,'หยุดฉุกเฉิน')
  ON CONFLICT DO NOTHING;
