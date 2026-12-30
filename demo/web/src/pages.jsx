import { useEffect, useRef, useState } from 'react';
import {
  Badge, Button, Card, Group, Loader, Modal, ScrollArea, SegmentedControl, SimpleGrid, Slider, Stack, Switch, Table,
  Text, ThemeIcon, Title,
} from '@mantine/core';
import { notifications } from '@mantine/notifications';
import {
  IconClock, IconDownload, IconDroplet, IconHandStop, IconPropeller, IconSpray, IconTemperature,
} from '@tabler/icons-react';
import { api, session, timeText } from './api.js';
import Chart from './Chart.jsx';

/** ดึงข้อมูลซ้ำทุก ms */
export function usePoll(path, ms = 3000) {
  const [data, setData] = useState(null);
  const [tick, setTick] = useState(0);
  const [failed, setFailed] = useState(false);
  const version = useRef(0);
  useEffect(() => {
    let alive = true;
    const load = () => {
      const asked = version.current;
      return api(path)
        // ทิ้งคำตอบที่ถามไว้ก่อน patch ไม่ให้ค่าเก่ามาทับ
        .then((d) => { if (alive && asked === version.current) { setData(d); setFailed(false); } })
        .catch(() => alive && setFailed(true));
    };
    load();
    const timer = setInterval(load, ms);
    return () => { alive = false; clearInterval(timer); };
  }, [path, ms, tick]);
  const patch = (change) => { version.current += 1; setData(change); };
  return [data, () => setTick((n) => n + 1), failed, patch];
}

export const ACTION = { on: 'เปิด', off: 'ปิด', auto: 'อัตโนมัติ' };
export const DEVICE = { fan: 'พัดลม', pump: 'ปั๊มน้ำ', estop: 'หยุดฉุกเฉิน' };
export const ROLE_NAME = { admin: 'ผู้ดูแลระบบ', keeper: 'ผู้ดูแลโรงเรือน' };
export const showError = (error) => notifications.show({ color: 'red', title: 'ทำรายการไม่สำเร็จ', message: error.message });

function Tile({ icon: Icon, color, label, value, note }) {
  return (
    <Card withBorder padding="md">
      <Group gap="xs" wrap="nowrap">
        <ThemeIcon variant="light" color={color} size="lg"><Icon size={20} /></ThemeIcon>
        <Text size="sm" c="dimmed">{label}</Text>
      </Group>
      <Text fz={{ base: 24, sm: 30 }} fw={700} mt={6} className="tabular">{value}</Text>
      <Text size="xs" c="dimmed">{note}</Text>
    </Card>
  );
}

/** เวลาตามนาฬิกาที่ ISO บอก (ใช้เขตเวลาในสตริงนั้น ไม่ใช่ของเบราว์เซอร์) เดินต่อเองระหว่างรอข้อมูลรอบใหม่ */
function wallClock(iso, elapsedMs) {
  const offset = /([+-])(\d\d):(\d\d)$/.exec(iso);
  const minutes = offset ? (offset[1] === '-' ? -1 : 1) * (Number(offset[2]) * 60 + Number(offset[3])) : 0;
  return new Date(Date.parse(iso) + elapsedMs + minutes * 60000)
    .toLocaleString('th-TH', { timeZone: 'UTC', dateStyle: 'short', timeStyle: 'medium' });
}

/** เวลาของตู้เทียบกับเซิร์ฟเวอร์ ใช้ดูว่านาฬิกาตู้ตรงไหม (เวลารดน้ำอ้างอิงนาฬิกาตู้) */
function Clocks({ live }) {
  const [, redraw] = useState(0);
  const fetched = useRef(Date.now());
  useEffect(() => { fetched.current = Date.now(); }, [live]);
  useEffect(() => { const t = setInterval(() => redraw((n) => n + 1), 1000); return () => clearInterval(t); }, []);
  const elapsed = Date.now() - fetched.current;
  const board = live.state?.time;
  const server = live.server_time;
  const drift = board && server && live.online
    ? Math.round((Date.parse(board) + elapsed - (Date.parse(server) + elapsed)) / 1000) : null;
  const rows = [
    ['เวลาของตู้ควบคุม', board ? wallClock(board, live.online ? elapsed : 0) : 'ยังไม่ได้ตั้งเวลา', !live.online && board ? 'ตู้ออฟไลน์ แสดงเวลาล่าสุดที่ได้รับ' : null],
    ['เวลาของเซิร์ฟเวอร์', server ? wallClock(server, elapsed) : '—', null],
  ];
  return (
    <Card withBorder padding="md">
      <Group gap="xs" mb={6}>
        <ThemeIcon variant="light" color="grape" size="lg"><IconClock size={20} /></ThemeIcon>
        <Text size="sm" c="dimmed">เวลา</Text>
        {drift != null && Math.abs(drift) > 60 && (
          <Badge color="orange" variant="light" tt="none">ตู้ต่างจากเซิร์ฟเวอร์ {Math.abs(drift)} วินาที</Badge>
        )}
      </Group>
      <SimpleGrid cols={{ base: 1, sm: 2 }} spacing="xs">
        {rows.map(([label, value, note]) => (
          <div key={label}>
            <Text size="xs" c="dimmed">{label}</Text>
            <Text fw={600} className="tabular">{value}</Text>
            {note && <Text size="xs" c="dimmed">{note}</Text>}
          </div>
        ))}
      </SimpleGrid>
    </Card>
  );
}

/** สั่งพัดลมและปั๊ม ปุ่มที่ทึบคือโหมดที่ใช้อยู่ตอนนี้ */
function Controls({ s, online, onState }) {
  const [config] = usePoll('/config', 10000);
  const manualMinutes = config?.manual_minutes ?? '…';
  const [busy, setBusy] = useState(null);
  const [confirm, setConfirm] = useState(false);

  const send = async (actuator, action) => {
    const name = `${DEVICE[actuator]} ${ACTION[action]}`;
    const id = `command-${actuator}`;
    const finish = (ok, message) => notifications.update({
      id, loading: false, autoClose: 5000, color: ok ? 'green' : 'red', title: ok ? 'สำเร็จ' : 'ไม่สำเร็จ', message,
    });
    setBusy(`${actuator} ${action}`);
    notifications.hide(id);
    notifications.show({ id, loading: true, autoClose: false, title: 'กำลังส่งคำสั่ง', message: name });
    try {
      // เซิร์ฟเวอร์รอตู้ตอบก่อน แล้วส่งผลกับสถานะใหม่กลับมาในคำขอเดียว
      const result = await api('/commands', { method: 'POST', body: { actuator, action } });
      if (result.state) onState(result.state);
      return finish(result.status === 'done', result.status === 'done' ? name : `${name}: ${result.reason}`);
    } catch (error) {
      return finish(false, error.message);
    } finally {
      setBusy(null);
    }
  };

  const blocked = !online ? 'ตู้ออฟไลน์ จึงยังสั่งงานไม่ได้' : s.estop ? 'กำลังหยุดฉุกเฉิน ยกเลิกก่อนจึงจะสั่งได้' : '';

  return (
    <Card withBorder padding="md">
      <Title order={4}>สั่งงาน</Title>
      <Text size="sm" c="dimmed" mb="md">กดเปิดเอง: เปิดค้าง {manualMinutes} นาที แล้วกลับเป็นอัตโนมัติ (แก้ได้ที่หน้าตั้งค่า) · กดปิดเอง: ปิดค้างจนกว่าจะกด “อัตโนมัติ”</Text>
      <SimpleGrid cols={{ base: 1, md: 2 }} spacing="md">
        {['fan', 'pump'].map((device) => {
          const mode = s.manual?.includes(device) ? (s[device] ? 'on' : 'off') : 'auto';
          return (
            <div key={device}>
              <Group justify="space-between" mb={6}>
                <Text fw={600}>{DEVICE[device]}</Text>
                <Badge variant="light" color={s[device] ? 'green' : 'gray'} tt="none">{s[device] ? 'กำลังทำงาน' : mode === 'off' ? 'ปิดค้างไว้' : device === 'fan' && s.fan_wait_seconds > 0 ? s.fan_wait_seconds > 60 ? `พักอีก ${Math.ceil(s.fan_wait_seconds / 60)} นาที` : `พักอีก ${s.fan_wait_seconds} วิ` : 'หยุดอยู่'}</Badge>
              </Group>
              <Button.Group>
                {['on', 'off', 'auto'].map((action) => (
                  <Button key={action} fullWidth h={44} aria-pressed={mode === action}
                    variant={mode === action ? 'filled' : 'default'}
                    loading={busy === `${device} ${action}`} disabled={!!blocked || (busy && busy !== `${device} ${action}`)}
                    onClick={() => send(device, action)}>
                    {ACTION[action]}
                  </Button>
                ))}
              </Button.Group>
            </div>
          );
        })}
      </SimpleGrid>
      {blocked && <Text size="sm" c="orange.8" mt="sm">{blocked}</Text>}
      <Button fullWidth h={52} mt="md" color="red" variant={s.estop ? 'outline' : 'filled'} disabled={!online}
        leftSection={<IconHandStop size={22} />}
        onClick={() => (s.estop ? setConfirm(true) : send('estop', 'on'))}>
        {s.estop ? 'ยกเลิกหยุดฉุกเฉิน' : 'หยุดฉุกเฉิน (ปิดทุกอย่างทันที)'}
      </Button>
      <Modal opened={confirm} onClose={() => setConfirm(false)} title="ยกเลิกหยุดฉุกเฉิน?" centered>
        <Text size="sm">พัดลมและปั๊มจะกลับมาทำงานตามกฎอัตโนมัติ ตรวจให้แน่ใจว่าหน้างานปลอดภัยแล้ว</Text>
        <Group justify="flex-end" mt="md">
          <Button variant="default" onClick={() => setConfirm(false)}>ยังไม่ยกเลิก</Button>
          <Button color="red" onClick={() => { setConfirm(false); send('estop', 'off'); }}>ยืนยันยกเลิก</Button>
        </Group>
      </Modal>
    </Card>
  );
}

/** แถบเลื่อน: ใช้ค่าที่ผู้ใช้ลากไว้ก่อน จนกว่าค่าจากตู้จะตามมา */
function WeatherSlider({ label, unit, value, onSend, ...range }) {
  const [draft, setDraft] = useState(null);
  const timer = useRef();
  const commit = (next) => {
    onSend(next);
    clearTimeout(timer.current);
    timer.current = setTimeout(() => setDraft(null), 5000);
  };
  const shown = draft ?? value;
  return (
    <div>
      <Group justify="space-between" mb={4}>
        <Text size="sm" fw={600}>{label}</Text>
        <Text size="sm" className="tabular">{shown} {unit}</Text>
      </Group>
      <Slider size="lg" value={shown} onChange={setDraft} onChangeEnd={commit} label={null}
        thumbProps={{ 'aria-label': `จำลอง${label}` }} {...range} />
    </div>
  );
}

function Simulator({ sim }) {
  const send = (body) => api('/sim', { method: 'POST', body }).catch(showError);
  return (
    <Card withBorder padding="md" bg="yellow.0" style={{ borderStyle: 'dashed' }}>
      <Title order={4}>จำลองสภาพโรงเรือน</Title>
      <Text size="sm" c="dimmed" mb="md">ใช้เฉพาะ demo แทนเซนเซอร์จริง ลองเลื่อนให้ร้อนหรือแห้งเพื่อดูระบบตอบสนอง</Text>
      <SimpleGrid cols={{ base: 1, sm: 2 }} spacing="xl">
        <WeatherSlider label="อุณหภูมิ" unit="°C" min={20} max={45} step={0.5} value={sim.temp} onSend={(temp) => send({ temp })} />
        <WeatherSlider label="ความชื้น" unit="%RH" min={10} max={95} value={sim.hum} onSend={(hum) => send({ hum })} />
      </SimpleGrid>
      <Switch mt="md" size="md" label="จำลองเซนเซอร์เสีย" checked={sim.sensor_fail}
        onChange={(e) => send({ sensor_fail: e.currentTarget.checked })} />
    </Card>
  );
}

function Readings() {
  const [minutes, setMinutes] = useState('30');
  const [view, setView] = useState('chart');
  const [rows] = usePoll(`/readings?minutes=${minutes}`, 5000);

  const download = async () => {
    const response = await fetch('/api/export.csv', { headers: { Authorization: `Bearer ${session.get().token}` } }).catch(() => null);
    if (!response?.ok) return showError(new Error('ดาวน์โหลดไฟล์ไม่ได้'));
    const link = document.createElement('a');
    link.href = URL.createObjectURL(await response.blob());
    link.download = 'readings.csv';
    link.click();
    return URL.revokeObjectURL(link.href);
  };

  return (
    <Stack gap="sm">
      <Group justify="space-between">
        <Title order={4}>ข้อมูลย้อนหลัง</Title>
        <Group gap="xs">
          <SegmentedControl value={view} onChange={setView} aria-label="รูปแบบการแสดง"
            data={[{ value: 'chart', label: 'กราฟ' }, { value: 'table', label: 'ตาราง' }]} />
          <Button variant="default" leftSection={<IconDownload size={16} />} onClick={download}>CSV</Button>
        </Group>
      </Group>
      <SegmentedControl fullWidth value={minutes} onChange={setMinutes} aria-label="ช่วงเวลา"
        data={[
          { value: '30', label: '30 นาที' }, { value: '180', label: '3 ชม.' },
          { value: '1440', label: '24 ชม.' }, { value: '20160', label: '14 วัน' },
        ]} />
      {view === 'table' ? (
        <Card withBorder padding={0}>
          <ScrollArea h={340}>
            <Table stickyHeader striped className="tabular">
              <Table.Thead>
                <Table.Tr><Table.Th>เวลา</Table.Th><Table.Th>°C</Table.Th><Table.Th>%RH</Table.Th></Table.Tr>
              </Table.Thead>
              <Table.Tbody>
                {[...(rows || [])].reverse().map((r) => (
                  <Table.Tr key={r.t}>
                    <Table.Td>{timeText(r.t)}</Table.Td>
                    <Table.Td>{r.temp?.toFixed(1)}</Table.Td>
                    <Table.Td>{r.hum?.toFixed(1)}</Table.Td>
                  </Table.Tr>
                ))}
              </Table.Tbody>
            </Table>
          </ScrollArea>
        </Card>
      ) : (
        <SimpleGrid cols={{ base: 1, lg: 2 }}>
          <Chart title="อุณหภูมิ" unit="°C" color="#eb6834" rows={rows || []} field="temp" />
          <Chart title="ความชื้นอากาศ" unit="%RH" color="#2a78d6" rows={rows || []} field="hum" />
        </SimpleGrid>
      )}
    </Stack>
  );
}

export function Dashboard({ live, role, onState }) {
  const s = live?.state;
  if (!s) {
    return (
      <Card withBorder padding="xl">
        <Stack align="center" gap="xs">
          <Loader />
          <Text c="dimmed">กำลังรอข้อมูลจากตู้ควบคุม</Text>
        </Stack>
      </Card>
    );
  }
  const modeOf = (device) => (s.estop ? 'หยุดฉุกเฉิน' : s.manual?.includes(device) ? 'สั่งด้วยผู้ใช้' : 'ทำงานอัตโนมัติ');
  const sensor = (value) => (value == null ? 'เซนเซอร์ไม่ตอบสนอง' : 'ค่ากลางจาก 3 เซนเซอร์');

  return (
    <>
      <SimpleGrid cols={{ base: 2, md: 4 }} spacing={{ base: 'xs', sm: 'md' }}>
        <Tile icon={IconTemperature} color="orange" label="อุณหภูมิ"
          value={s.temp == null ? '—' : `${s.temp.toFixed(1)} °C`} note={sensor(s.temp)} />
        <Tile icon={IconDroplet} color="blue" label="ความชื้น"
          value={s.hum == null ? '—' : `${s.hum.toFixed(1)} %`} note={sensor(s.hum)} />
        <Tile icon={IconPropeller} color={s.fan ? 'green' : 'gray'} label="พัดลม"
          value={s.fan ? 'เปิด' : 'ปิด'} note={modeOf('fan')} />
        <Tile icon={IconSpray} color={s.pump ? 'green' : 'gray'} label="ปั๊มน้ำ"
          value={s.pump ? 'เปิด' : 'ปิด'}
          note={s.locked_seconds > 0 ? `พักอีก ${Math.ceil(s.locked_seconds / 60)} นาที` : modeOf('pump')} />
      </SimpleGrid>
      <Clocks live={live} />
      {role === 'keeper' && <Controls s={s} online={live.online} onState={onState} />}
      {role === 'keeper' && s.sim && <Simulator sim={s.sim} />}
      <Readings />
    </>
  );
}
