import { useEffect, useRef, useState } from 'react';
import { api, session, timeText } from './api.js';
import Chart from './Chart.jsx';

/** ดึงข้อมูลซ้ำทุก ms */
export function usePoll(path, ms = 3000) {
  const [data, setData] = useState(null);
  const [tick, setTick] = useState(0);
  const [failed, setFailed] = useState(false);
  useEffect(() => {
    let alive = true;
    const load = () => api(path)
      .then((d) => { if (alive) { setData(d); setFailed(false); } })
      .catch(() => alive && setFailed(true));
    load();
    const timer = setInterval(load, ms);
    return () => { alive = false; clearInterval(timer); };
  }, [path, ms, tick]);
  return [data, () => setTick((n) => n + 1), failed];
}

const STATUS = { pending: '⏳ กำลังดำเนินการ', done: '✅ เสร็จสิ้น', failed: '❌ ผิดพลาด' };
const ACTION = { on: 'เปิด', off: 'ปิด', auto: 'อัตโนมัติ' };
const DEVICE = { fan: 'พัดลม', pump: 'ปั๊มน้ำ', estop: 'หยุดฉุกเฉิน' };

function Tile({ label, value, note }) {
  return (
    <div className="card tile">
      <span className="muted">{label}</span>
      <strong>{value}</strong>
      <span className="muted">{note}</span>
    </div>
  );
}

/** แถบเลื่อน: ใช้ค่าที่ผู้ใช้ลากไว้ก่อน จนกว่าค่าจากตู้จะตามมา */
function Slider({ label, unit, value, onChange, ...range }) {
  const [draft, setDraft] = useState(null);
  const timer = useRef();
  const move = (event) => {
    const next = +event.target.value;
    setDraft(next);
    onChange(next);
    clearTimeout(timer.current);
    timer.current = setTimeout(() => setDraft(null), 5000);
  };
  const shown = draft ?? value;
  return (
    <label>{label} {shown} {unit}
      <input type="range" {...range} value={shown} onChange={move} />
    </label>
  );
}

export function Dashboard({ live, role, notify }) {
  const [minutes, setMinutes] = useState(30);
  const [asTable, setAsTable] = useState(false);
  const [rows] = usePoll(`/readings?minutes=${minutes}`, 5000);
  const s = live?.state;
  const online = live?.online;

  const send = async (actuator, action) => {
    const name = `${DEVICE[actuator]} ${ACTION[action]}`;
    try {
      notify(`⏳ กำลังส่งคำสั่ง ${name}`);
      const { command_id: id } = await api('/commands', { method: 'POST', body: { actuator, action, duration_s: 300 } });
      for (let attempt = 0; attempt < 12; attempt += 1) {
        await new Promise((resolve) => setTimeout(resolve, 1000));
        const row = (await api('/commands')).find((c) => c.id === id);
        if (row && row.status !== 'pending') {
          return notify(row.status === 'done' ? `✅ ${name} สำเร็จ` : `❌ ${name} ไม่สำเร็จ: ${row.reason}`);
        }
      }
      return notify(`❌ ${name}: ไม่ได้รับการตอบรับ`);
    } catch (error) {
      return notify(error.message);
    }
  };
  const sim = (body) => api('/sim', { method: 'POST', body }).catch((e) => notify(e.message));

  const download = async () => {
    const response = await fetch('/api/export.csv', { headers: { Authorization: `Bearer ${session.get().token}` } }).catch(() => null);
    if (!response?.ok) return notify('ดาวน์โหลดไม่สำเร็จ');
    const link = document.createElement('a');
    link.href = URL.createObjectURL(await response.blob());
    link.download = 'readings.csv';
    link.click();
    return URL.revokeObjectURL(link.href);
  };

  const modeOf = (device) => (s.estop ? 'หยุดฉุกเฉิน' : s.manual?.includes(device) ? 'สั่งด้วยผู้ใช้' : 'อัตโนมัติ');

  if (!s) return <p className="card">ยังไม่ได้รับข้อมูลจากตู้ควบคุม</p>;

  return (
    <>
      {!online && <p className="card warn">⚠️ ตู้ออฟไลน์ ค่าที่เห็นเป็นค่าล่าสุดก่อนขาดการติดต่อ</p>}
      <div className="grid tiles">
        <Tile label="อุณหภูมิ" value={s.temp == null ? '—' : `${s.temp.toFixed(1)} °C`} note="ค่ากลางจาก 3 เซนเซอร์" />
        <Tile label="ความชื้นอากาศ" value={s.hum == null ? '—' : `${s.hum.toFixed(1)} %RH`} note="ค่ากลางจาก 3 เซนเซอร์" />
        <Tile label="พัดลม" value={s.fan ? '🟢 เปิด' : '⚪ ปิด'} note={modeOf('fan')} />
        <Tile label="ปั๊มน้ำ (รด + พ่นหมอก)" value={s.pump ? '🟢 เปิด' : '⚪ ปิด'}
          note={s.locked_seconds > 0 ? `พักอีก ${Math.ceil(s.locked_seconds / 60)} นาที` : modeOf('pump')} />
      </div>

      {role === 'keeper' && (
        <section className="card">
          <h3>สั่งงาน <span className="muted">(คำสั่งเปิด/ปิดมีผล 5 นาที แล้วกลับเป็นอัตโนมัติ)</span></h3>
          {['fan', 'pump'].map((device) => (
            <div className="row" key={device}>
              <span className="label">{DEVICE[device]}</span>
              {['on', 'off', 'auto'].map((action) => (
                <button key={action} disabled={!online || s.estop} onClick={() => send(device, action)}>{ACTION[action]}</button>
              ))}
            </div>
          ))}
          <button className="danger" disabled={!online} onClick={() => send('estop', s.estop ? 'off' : 'on')}>
            {s.estop ? 'ยกเลิกหยุดฉุกเฉิน' : '⛔ หยุดฉุกเฉิน'}
          </button>
        </section>
      )}

      {role === 'keeper' && <section className="card demo">
        <h3>จำลองสภาพโรงเรือน <span className="muted">(ใช้เฉพาะ demo แทนเซนเซอร์จริง)</span></h3>
        <div className="row">
          <Slider label="อุณหภูมิ" unit="°C" min="20" max="45" step="0.5" value={s.sim.temp} onChange={(temp) => sim({ temp })} />
          <Slider label="ความชื้น" unit="%RH" min="10" max="95" value={s.sim.hum} onChange={(hum) => sim({ hum })} />
          <button onClick={() => sim({ sensor_fail: !s.sim.sensor_fail })}>
            {s.sim.sensor_fail ? 'ซ่อมเซนเซอร์' : 'จำลองเซนเซอร์เสีย'}
          </button>
        </div>
      </section>}

      <div className="row filters">
        <label>ช่วงเวลา{' '}
          <select value={minutes} onChange={(e) => setMinutes(+e.target.value)}>
            <option value={30}>30 นาที</option>
            <option value={180}>3 ชั่วโมง</option>
            <option value={1440}>24 ชั่วโมง</option>
            <option value={20160}>14 วัน</option>
          </select>
        </label>
        <button onClick={() => setAsTable(!asTable)}>{asTable ? 'ดูเป็นกราฟ' : 'ดูเป็นตาราง'}</button>
        <button onClick={download}>ดาวน์โหลด CSV</button>
      </div>
      {asTable ? (
        <Table head={['เวลา', 'อุณหภูมิ (°C)', 'ความชื้น (%RH)']}
          rows={[...(rows || [])].reverse().map((r) => [timeText(r.t), r.temp?.toFixed(1), r.hum?.toFixed(1)])} />
      ) : (
        <div className="grid charts">
          <Chart title="อุณหภูมิ" unit="°C" color="#eb6834" rows={rows || []} field="temp" />
          <Chart title="ความชื้นอากาศ" unit="%RH" color="#2a78d6" rows={rows || []} field="hum" />
        </div>
      )}
    </>
  );
}

function Table({ head, rows }) {
  return (
    <div className="card scroll">
      <table>
        <thead><tr>{head.map((h) => <th key={h}>{h}</th>)}</tr></thead>
        <tbody>
          {rows.length === 0 && <tr><td colSpan={head.length} className="muted">ยังไม่มีรายการ</td></tr>}
          {rows.map((r, i) => <tr key={i}>{r.map((c, j) => <td key={j}>{c}</td>)}</tr>)}
        </tbody>
      </table>
    </div>
  );
}

const FIELDS = [
  ['fan_on_temp', 'เปิดพัดลมเมื่ออุณหภูมิสูงกว่า (°C)'],
  ['fan_off_temp', 'ปิดพัดลมเมื่อต่ำกว่า (°C)'],
  ['pump_on_hum', 'เปิดปั๊มเมื่อความชื้นต่ำกว่า (%RH)'],
  ['pump_off_hum', 'ปิดปั๊มเมื่อสูงกว่า (%RH)'],
  ['water_minutes', 'รดตามเวลาครั้งละ (นาที)'],
  ['max_run_minutes', 'ปั๊มทำงานต่อเนื่องสูงสุด (นาที)'],
  ['rest_minutes', 'พักหลังถูกตัด (นาที)'],
];

export function Settings({ role, notify }) {
  const [form, setForm] = useState(null);
  const show = (c) => setForm({ ...c, water_times: c.water_times.join(', ') });
  useEffect(() => {
    api('/config').then(show).catch((e) => notify(e.message));
  }, []);
  if (!form) return null;
  const readOnly = role !== 'keeper';

  const save = (event) => {
    event.preventDefault();
    const body = { ...form, water_times: form.water_times.split(/[,\s]+/).filter(Boolean).map((t) => t.replace('.', ':').padStart(5, '0')) };
    FIELDS.forEach(([key]) => { body[key] = Number(body[key]); });
    api('/config', { method: 'PUT', body }).then((saved) => { show(saved); notify('บันทึกค่าตั้งแล้ว'); }).catch((e) => notify(e.message));
  };

  return (
    <form className="card form" onSubmit={save}>
      <h3>กฎควบคุม {readOnly && <span className="muted">(ดูได้อย่างเดียว)</span>}</h3>
      <label>เวลารดน้ำ (เช้า, เย็น)
        <input value={form.water_times} disabled={readOnly} onChange={(e) => setForm({ ...form, water_times: e.target.value })} />
      </label>
      {!form.water_times.trim() && <p role="status">⚠️ ไม่ได้ใส่เวลา = ปิดการรดน้ำตามเวลา</p>}
      {FIELDS.map(([key, label]) => (
        <label key={key}>{label}
          <input type="number" step="any" required value={form[key]} disabled={readOnly}
            onChange={(e) => setForm({ ...form, [key]: e.target.value })} />
        </label>
      ))}
      {!readOnly && <button className="primary">บันทึก</button>}
    </form>
  );
}

/** แปลงค่าตั้งที่บันทึกไว้ (JSON) เป็นข้อความอ่านง่าย */
function detailText(target) {
  if (!target.startsWith('{')) {
    const [device, action] = target.split(' ');
    return DEVICE[device] ? `${DEVICE[device]} ${ACTION[action]}` : target;
  }
  const c = JSON.parse(target);
  return `รดน้ำ ${c.water_times.join(', ') || 'ปิด'} ครั้งละ ${c.water_minutes} นาที · พัดลม ${c.fan_on_temp}/${c.fan_off_temp} °C · `
    + `ปั๊ม ${c.pump_on_hum}/${c.pump_off_hum} %RH · สูงสุด ${c.max_run_minutes} นาที พัก ${c.rest_minutes} นาที`;
}

export function History({ role, notify }) {
  const [alerts, reloadAlerts] = usePoll('/alerts');
  const [commands] = usePoll('/commands', 2000);
  const [logs] = usePoll('/audit', 5000);
  const ack = (id) => api(`/alerts/${id}/ack`, { method: 'POST' }).then(reloadAlerts).catch((e) => notify(e.message));
  return (
    <>
      <h3>การแจ้งเตือน</h3>
      <Table head={['เวลา', 'รายละเอียด', 'การรับทราบ']}
        rows={(alerts || []).map((a) => [timeText(a.created_at), `⚠️ ${a.message}`,
          a.ack_by ? `✅ ${a.ack_by}` : role === 'keeper' ? <button onClick={() => ack(a.id)}>รับทราบ</button> : 'ยังไม่รับทราบ'])} />
      <h3>คำสั่งควบคุม</h3>
      <Table head={['เวลา', 'ผู้สั่ง', 'คำสั่ง', 'สถานะ', 'เหตุผล']}
        rows={(commands || []).map((c) => [timeText(c.created_at), c.user, `${DEVICE[c.actuator_id]} ${ACTION[c.action]}`, STATUS[c.status], c.reason])} />
      <h3>ประวัติการใช้งานและการแก้ค่า</h3>
      <Table head={['เวลา', 'ผู้ใช้', 'การกระทำ', 'รายละเอียด']}
        rows={(logs || []).map((l) => [timeText(l.created_at), l.user, l.action, detailText(l.target)])} />
    </>
  );
}

export function Users({ notify }) {
  const [users, reload] = usePoll('/users', 10000);
  const [form, setForm] = useState({ name: '', password: '', role: 'keeper' });
  const set = (key) => (e) => setForm({ ...form, [key]: e.target.value });
  const add = (event) => {
    event.preventDefault();
    api('/users', { method: 'POST', body: form })
      .then(() => { notify('เพิ่มผู้ใช้แล้ว'); setForm({ name: '', password: '', role: 'keeper' }); reload(); })
      .catch((e) => notify(e.message));
  };
  const roleName = { admin: 'ผู้ดูแลระบบ', keeper: 'ผู้ดูแลโรงเรือน' };
  return (
    <>
      <Table head={['ชื่อผู้ใช้', 'บทบาท']} rows={(users || []).map((u) => [u.name, roleName[u.role]])} />
      <form className="card form" onSubmit={add}>
        <h3>เพิ่มผู้ใช้</h3>
        <label>ชื่อผู้ใช้<input required minLength={3} value={form.name} onChange={set('name')} /></label>
        <label>รหัสผ่าน (อย่างน้อย 8 ตัว)<input type="password" required minLength={8} value={form.password} onChange={set('password')} /></label>
        <label>บทบาท
          <select value={form.role} onChange={set('role')}>
            <option value="keeper">ผู้ดูแลโรงเรือน</option>
            <option value="admin">ผู้ดูแลระบบ</option>
          </select>
        </label>
        <button className="primary">เพิ่ม</button>
      </form>
    </>
  );
}
