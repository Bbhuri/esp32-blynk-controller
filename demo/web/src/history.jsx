import { Badge, Button, Card, Group, ScrollArea, Stack, Table, Tabs, Text } from '@mantine/core';
import { api, timeText } from './api.js';
import { ACTION, DEVICE, showError, usePoll } from './pages.jsx';

const STATUS = {
  pending: ['yellow', 'กำลังดำเนินการ'],
  done: ['green', 'เสร็จสิ้น'],
  failed: ['red', 'ผิดพลาด'],
};

/** แปลงค่าตั้งที่บันทึกไว้ (JSON) เป็นข้อความอ่านง่าย */
function detailText(target) {
  if (!target.startsWith('{')) {
    const [device, action] = target.split(' ');
    return DEVICE[device] ? `${DEVICE[device]} ${ACTION[action]}` : target;
  }
  const c = JSON.parse(target);
  return `รดน้ำ ${c.water_times.join(', ') || 'ปิด'} ครั้งละ ${c.water_minutes} นาที · พัดลม ${c.fan_on_temp}/${c.fan_off_temp} °C · `
    + `ปั๊ม ${c.pump_on_hum}/${c.pump_off_hum} %RH · สูงสุด ${c.max_run_minutes} นาที พัก ${c.rest_minutes} นาที`
    + (c.check_seconds ? ` · อ่านทุก ${c.check_seconds} วิ บันทึกทุก ${c.record_seconds} วิ · สั่งเปิดมีผล ${c.manual_minutes} นาที` : '')
    + (c.fan_rest_seconds != null ? ` · พัดลมพัก ${c.fan_rest_seconds} วิ` : '')
    + (c.fan_max_run_minutes != null ? ` · พัดลมเปิดสูงสุด ${c.fan_max_run_minutes} นาที พัก ${c.fan_cut_rest_minutes} นาที` : '');
}

/** รหัสเหตุผลจากตู้ -> ข้อความ (ตู้ส่งเป็นรหัส ภาษาไทยอยู่ที่หน้าเว็บ) */
const REASON = {
  temp_high: (d) => `อุณหภูมิสูงกว่าที่ตั้ง (${d} °C)`,
  temp_ok: (d) => `อุณหภูมิลดลงถึงเกณฑ์ปิด (${d} °C)`,
  humidity_low: (d) => `ความชื้นต่ำกว่าที่ตั้ง (${d} %RH)`,
  humidity_ok: (d) => `ความชื้นถึงเกณฑ์ปิด (${d} %RH)`,
  schedule: (d) => `ถึงเวลารดน้ำ ${d} น.`,
  schedule_end: () => 'ครบเวลารดน้ำ',
  manual: () => 'ผู้ใช้สั่ง (เว็บหรือหน้าตู้)',
  manual_end: () => 'คำสั่งมือหมดเวลา กลับเป็นอัตโนมัติ',
  cutoff: (d) => `ปั๊มทำงานครบ ${d} นาที จึงตัดและพัก`,
  fan_cutoff: (d) => `พัดลมเปิดครบ ${d} นาที จึงปิดพัก`,
  estop: () => 'หยุดฉุกเฉิน',
  sensors_lost: () => 'เซนเซอร์เสีย ปิดพัดลม',
};
const reasonText = (e) => (REASON[e.reason] ? REASON[e.reason](e.detail) : e.reason);

/** จอกว้างแสดงเป็นตาราง จอมือถือแสดงเป็นการ์ดทีละรายการ */
function Records({ head, rows, empty }) {
  if (rows.length === 0) return <Card withBorder><Text c="dimmed" ta="center" py="md">{empty}</Text></Card>;
  return (
    <>
      <Card withBorder padding={0} visibleFrom="sm">
        <ScrollArea.Autosize mah={520}>
          <Table stickyHeader striped verticalSpacing="sm" className="tabular">
            <Table.Thead><Table.Tr>{head.map((h) => <Table.Th key={h}>{h}</Table.Th>)}</Table.Tr></Table.Thead>
            <Table.Tbody>
              {rows.map(([key, cells]) => (
                <Table.Tr key={key}>{cells.map((cell, i) => <Table.Td key={head[i]}>{cell}</Table.Td>)}</Table.Tr>
              ))}
            </Table.Tbody>
          </Table>
        </ScrollArea.Autosize>
      </Card>
      <Stack gap="xs" hiddenFrom="sm">
        {rows.map(([key, cells]) => (
          <Card key={key} withBorder padding="sm">
            {cells.map((cell, i) => cell !== '' && (
              <Group key={head[i]} justify="space-between" align="flex-start" wrap="nowrap" gap="md" py={2}>
                <Text size="sm" c="dimmed" style={{ flexShrink: 0 }}>{head[i]}</Text>
                <Text size="sm" component="div" ta="right">{cell}</Text>
              </Group>
            ))}
          </Card>
        ))}
      </Stack>
    </>
  );
}

export default function History({ role }) {
  const [alerts, reloadAlerts] = usePoll('/alerts');
  const [commands] = usePoll('/commands', 2000);
  const [logs] = usePoll('/audit', 5000);
  const [events] = usePoll('/events', 3000);
  const ack = (id) => api(`/alerts/${id}/ack`, { method: 'POST' }).then(reloadAlerts).catch(showError);
  const open = (alerts || []).filter((a) => !a.ack_by).length;

  const ackCell = (a) => {
    if (a.ack_by) return <Badge variant="light" color="green" tt="none">รับทราบโดย {a.ack_by}</Badge>;
    if (role === 'keeper') return <Button size="sm" variant="light" onClick={() => ack(a.id)}>รับทราบ</Button>;
    return <Badge variant="light" color="orange" tt="none">ยังไม่รับทราบ</Badge>;
  };

  return (
    <Tabs defaultValue="alerts">
      <Tabs.List grow mb="md">
        <Tabs.Tab value="alerts" rightSection={open > 0 ? <Badge color="red" size="sm" circle>{open}</Badge> : null}>แจ้งเตือน</Tabs.Tab>
        <Tabs.Tab value="events">อุปกรณ์</Tabs.Tab>
        <Tabs.Tab value="commands">คำสั่ง</Tabs.Tab>
        <Tabs.Tab value="logs">การใช้งาน</Tabs.Tab>
      </Tabs.List>
      <Tabs.Panel value="alerts">
        <Records empty="ยังไม่มีการแจ้งเตือน" head={['เวลา', 'รายละเอียด', 'การรับทราบ']}
          rows={(alerts || []).map((a) => [a.id, [timeText(a.created_at), a.message, ackCell(a)]])} />
      </Tabs.Panel>
      <Tabs.Panel value="events">
        <Records empty="ยังไม่มีการเปิดปิดอุปกรณ์" head={['เวลา', 'อุปกรณ์', 'สถานะ', 'เหตุผล']}
          rows={(events || []).map((e) => [e.id, [
            timeText(e.happened_at), DEVICE[e.actuator],
            <Badge variant="light" color={e.is_on ? 'green' : 'gray'} tt="none">{e.is_on ? 'เปิด' : 'ปิด'}</Badge>,
            reasonText(e),
          ]])} />
      </Tabs.Panel>
      <Tabs.Panel value="commands">
        <Records empty="ยังไม่มีคำสั่ง" head={['เวลา', 'ผู้สั่ง', 'คำสั่ง', 'สถานะ', 'เหตุผล']}
          rows={(commands || []).map((c) => [c.id, [
            timeText(c.created_at), c.user, `${DEVICE[c.actuator_id]} ${ACTION[c.action]}`,
            <Badge variant="light" color={STATUS[c.status][0]} tt="none">{STATUS[c.status][1]}</Badge>,
            c.reason || '',
          ]])} />
      </Tabs.Panel>
      <Tabs.Panel value="logs">
        <Records empty="ยังไม่มีประวัติ" head={['เวลา', 'ผู้ใช้', 'การกระทำ', 'รายละเอียด']}
          rows={(logs || []).map((l) => [`${l.created_at} ${l.user} ${l.action}`,
            [timeText(l.created_at), l.user, l.action, detailText(l.target)]])} />
      </Tabs.Panel>
    </Tabs>
  );
}
