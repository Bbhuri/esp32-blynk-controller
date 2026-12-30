import { useEffect, useState } from 'react';
import {
  ActionIcon, Alert, Badge, Button, Card, Group, List, Loader, Modal, NumberInput, PasswordInput, Radio, SimpleGrid, Stack,
  Text, TextInput, Title,
} from '@mantine/core';
import { TimePicker } from '@mantine/dates';
import { useForm } from '@mantine/form';
import { notifications } from '@mantine/notifications';
import { IconInfoCircle, IconPlus, IconTrash } from '@tabler/icons-react';
import { api, session } from './api.js';
import { ROLE_NAME, showError, usePoll } from './pages.jsx';

const MAX_TIMES = 6;

/** ช่วงค่าที่กรอกได้ (ตรงกับที่เซิร์ฟเวอร์ตรวจ) */
const between = (low, high) => (value) => (
  typeof value !== 'number' ? 'กรุณากรอกตัวเลข' : value < low || value > high ? `กรอกได้ ${low} ถึง ${high}` : null
);

const RULES = {
  fan_on_temp: between(0, 60),
  fan_off_temp: (v, all) => between(0, 60)(v) || (v < all.fan_on_temp ? null : 'ต้องต่ำกว่าอุณหภูมิที่เปิดพัดลม'),
  pump_on_hum: between(0, 100),
  pump_off_hum: (v, all) => between(0, 100)(v) || (v > all.pump_on_hum ? null : 'ต้องสูงกว่าความชื้นที่เปิดปั๊ม'),
  water_times: {
    value: (v, all, path) => {
      if (!/^\d\d:\d\d$/.test(v)) return 'กรอกชั่วโมงและนาทีให้ครบ หรือลบแถวนี้';
      const index = Number(path.split('.')[1]);
      return all.water_times.findIndex((t) => t.value === v) < index ? 'เวลานี้ซ้ำกับแถวก่อนหน้า' : null;
    },
  },
  water_minutes: (v) => between(0, 120)(v) || (v > 0 ? null : 'ต้องมากกว่า 0'),
  max_run_minutes: (v) => between(0, 120)(v) || (v > 0 ? null : 'ต้องมากกว่า 0'),
  rest_minutes: between(0, 720),
  check_seconds: between(2, 60),
  record_seconds: (v, all) => between(5, 3600)(v) || (v >= all.check_seconds ? null : 'ต้องไม่ถี่กว่ารอบอ่านเซนเซอร์'),
  manual_minutes: between(1, 120),
  lost_rounds: between(1, 10),
  fan_rest_seconds: between(0, 600),
  fan_max_run_minutes: between(0, 1440),
  fan_cut_rest_minutes: (v) => between(0, 60)(v) || (v > 0 ? null : 'ต้องมากกว่า 0'),
};

// เก็บเวลาแต่ละแถวพร้อม key ของตัวเอง ลบแถวกลางแล้วช่องอื่นไม่สลับค่า
const toRow = (value) => ({ key: crypto.randomUUID(), value });
const toForm = (config) => ({ ...config, water_times: config.water_times.map(toRow) });
const toConfig = (values) => ({ ...values, water_times: values.water_times.map((t) => t.value).sort() });

function Section({ title, hint, children }) {
  return (
    <Card withBorder padding="md">
      <Title order={4}>{title}</Title>
      <Text size="sm" c="dimmed" mb="md">{hint}</Text>
      <Stack gap="md">{children}</Stack>
    </Card>
  );
}

function Summary({ v }) {
  const n = (value) => (typeof value === 'number' ? value : '…');
  const times = v.water_times.map((t) => t.value).filter(Boolean).sort();
  return (
    <Alert icon={<IconInfoCircle />} title="ระบบจะทำงานแบบนี้" variant="light">
      <List size="sm" spacing={4}>
        <List.Item>พัดลมเปิดเมื่อร้อนกว่า {n(v.fan_on_temp)} °C และปิดเมื่อเย็นลงต่ำกว่า {n(v.fan_off_temp)} °C</List.Item>
        <List.Item>ปั๊มเปิดเมื่อความชื้นต่ำกว่า {n(v.pump_on_hum)} %RH และปิดเมื่อสูงกว่า {n(v.pump_off_hum)} %RH</List.Item>
        <List.Item>
          {times.length ? `รดน้ำเวลา ${times.join(', ')} น. ครั้งละ ${n(v.water_minutes)} นาที` : 'ไม่รดน้ำตามเวลา'}
        </List.Item>
        <List.Item>พัดลมปิดแล้วต้องพัก {n(v.fan_rest_seconds)} วินาทีก่อนเปิดใหม่</List.Item>
        <List.Item>{v.fan_max_run_minutes === 0 ? 'พัดลมเปิดต่อเนื่องได้ไม่จำกัดเวลา' : `พัดลมเปิดต่อเนื่องครบ ${n(v.fan_max_run_minutes)} นาที จะปิดพัก ${n(v.fan_cut_rest_minutes)} นาที แล้วเปิดเองถ้ายังร้อน`}</List.Item>
        <List.Item>ปั๊มทำงานต่อเนื่องได้ไม่เกิน {n(v.max_run_minutes)} นาที เมื่อถูกตัดจะพัก {n(v.rest_minutes)} นาที</List.Item>
        <List.Item>
          อ่านเซนเซอร์ทุก {n(v.check_seconds)} วินาที บันทึกทุก {n(v.record_seconds)} วินาที
          อ่านไม่ได้ {n(v.lost_rounds)} รอบ (ราว {n(v.check_seconds * v.lost_rounds || undefined)} วินาที) ถือว่าเซนเซอร์เสีย
        </List.Item>
        <List.Item>กดเปิดเอง เปิดค้าง {n(v.manual_minutes)} นาที แล้วกลับเป็นอัตโนมัติ · กดปิดเอง ปิดค้างจนกว่าจะกด “อัตโนมัติ”</List.Item>
      </List>
    </Alert>
  );
}

export function Settings({ role }) {
  const [loaded, setLoaded] = useState(false);
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const form = useForm({ initialValues: { water_times: [] }, validate: RULES, validateInputOnChange: true });
  const readOnly = role !== 'keeper';

  const fill = (config) => {
    const values = toForm(config);
    form.setInitialValues(values);
    form.setValues(values);
    form.resetDirty(values);
    form.clearErrors();
  };
  const load = () => {
    setError('');
    api('/config').then((config) => { fill(config); setLoaded(true); }).catch((e) => setError(e.message));
  };
  useEffect(load, []);

  if (error) {
    return (
      <Alert color="red" title="โหลดค่าตั้งไม่ได้">
        {error}
        <Button mt="sm" display="block" variant="default" onClick={load}>ลองใหม่</Button>
      </Alert>
    );
  }
  if (!loaded) return <Loader mx="auto" />;

  const v = form.values;
  const save = (values) => {
    setBusy(true);
    api('/config', { method: 'PUT', body: toConfig(values) })
      .then((saved) => { fill(saved); notifications.show({ color: 'green', title: 'บันทึกแล้ว', message: 'ตู้ควบคุมจะใช้ค่าใหม่ทันที' }); })
      .catch(showError)
      .finally(() => setBusy(false));
  };
  const number = (key, props) => (
    <NumberInput size="md" inputMode="decimal" allowNegative={false} readOnly={readOnly} {...props} {...form.getInputProps(key)} />
  );
  const cut = v.water_times.length > 0 && v.water_minutes > v.max_run_minutes;
  const invalid = (errors) => {
    notifications.show({ color: 'red', title: 'ยังบันทึกไม่ได้', message: 'แก้ช่องที่มีข้อความสีแดงก่อน' });
    // พาไปที่ช่องแรกที่ผิด ไม่ให้ซ่อนอยู่นอกจอหรือหลังแถบบันทึก
    const node = form.getInputNode(Object.keys(errors)[0]);
    node?.scrollIntoView({ block: 'center' });
    node?.focus({ preventScroll: true });
  };

  return (
    <form onSubmit={form.onSubmit(save, invalid)} noValidate>
      <Stack>
        {readOnly && <Alert color="gray">บัญชีนี้ดูได้อย่างเดียว ผู้ดูแลโรงเรือนเป็นคนแก้ค่า</Alert>}
        <Summary v={v} />
        <SimpleGrid cols={{ base: 1, md: 2 }}>
          <Section title="พัดลม" hint="ระบายความร้อน ตั้งค่าเปิดและปิดให้ห่างกัน พัดลมจะไม่ติด ๆ ดับ ๆ">
            {number('fan_on_temp', { label: 'เปิดเมื่อร้อนกว่า', suffix: ' °C', placeholder: 'เช่น 36', description: 'ตัวอย่าง: 36 (กรอกได้ 0–60)' })}
            {number('fan_off_temp', { label: 'ปิดเมื่อเย็นลงต่ำกว่า', suffix: ' °C', placeholder: 'เช่น 33', description: 'ตัวอย่าง: 33 ต้องต่ำกว่าช่องบน' })}
          </Section>
          <Section title="ปั๊มตามความชื้น" hint="รดและพ่นหมอกเมื่ออากาศแห้ง">
            {number('pump_on_hum', { label: 'เปิดเมื่อความชื้นต่ำกว่า', suffix: ' %RH', placeholder: 'เช่น 35', description: 'ตัวอย่าง: 35 (กรอกได้ 0–100)' })}
            {number('pump_off_hum', { label: 'ปิดเมื่อความชื้นสูงกว่า', suffix: ' %RH', placeholder: 'เช่น 40', description: 'ตัวอย่าง: 40 ต้องสูงกว่าช่องบน' })}
          </Section>
          <Section title="รดน้ำตามเวลา" hint="ทำงานทุกวันตามเวลาที่ตั้ง แม้เซนเซอร์เสีย">
            <div>
              <Text size="sm" fw={500}>เวลารดน้ำ</Text>
              <Text size="xs" c="dimmed" mb={6}>แบบ 24 ชั่วโมง เช่น 07:00 (เช้า) และ 16:00 (เย็น) สูงสุด {MAX_TIMES} เวลา</Text>
              <Stack gap="xs">
                {v.water_times.map((row, i) => (
                  <Group key={row.key} gap="xs" align="flex-start" wrap="nowrap">
                    <TimePicker size="md" format="24h" style={{ flex: 1 }} readOnly={readOnly}
                      hoursInputLabel={`ชั่วโมง ครั้งที่ ${i + 1}`} minutesInputLabel={`นาที ครั้งที่ ${i + 1}`}
                      {...form.getInputProps(`water_times.${i}.value`)} />
                    {!readOnly && (
                      <ActionIcon size={42} variant="default" aria-label={`ลบเวลาครั้งที่ ${i + 1}`}
                        onClick={() => form.removeListItem('water_times', i)}>
                        <IconTrash size={18} />
                      </ActionIcon>
                    )}
                  </Group>
                ))}
                {v.water_times.length === 0 && <Text size="sm" c="orange.8">ยังไม่มีเวลา = ปิดการรดน้ำตามเวลา</Text>}
                {!readOnly && v.water_times.length < MAX_TIMES && (
                  <Button variant="light" leftSection={<IconPlus size={16} />}
                    onClick={() => form.insertListItem('water_times', toRow(''))}>
                    เพิ่มเวลา
                  </Button>
                )}
              </Stack>
            </div>
            {number('water_minutes', { label: 'รดครั้งละ', suffix: ' นาที', placeholder: 'เช่น 5', description: 'ตัวอย่าง: 5 (ไม่เกิน 120)' })}
            {cut && <Text size="sm" c="orange.8">รดนานกว่าเวลาตัดปั๊ม ปั๊มจะหยุดก่อนครบที่ {v.max_run_minutes} นาที</Text>}
          </Section>
          <Section title="รอบเวลาของตู้" hint="ตู้ตัดสินตามกฎทุก 1 วินาทีเสมอ ค่าเหล่านี้กำหนดว่าอ่านและบันทึกบ่อยแค่ไหน">
            {number('check_seconds', { label: 'อ่านเซนเซอร์ทุก', suffix: ' วินาที', allowDecimal: false, description: 'กรอกได้ 2–60' })}
            {number('record_seconds', { label: 'บันทึกค่าลงฐานข้อมูลทุก', suffix: ' วินาที', allowDecimal: false, description: 'กรอกได้ 5–3600 ถี่มากจะเปลืองพื้นที่' })}
            {number('lost_rounds', { label: 'ถือว่าเซนเซอร์เสียเมื่ออ่านไม่ได้ติดกัน', suffix: ' รอบ', allowDecimal: false, description: 'ตัวอย่าง: 3 (กรอกได้ 1–10)' })}
            {number('manual_minutes', { label: 'กดเปิดเองแล้ว เปิดค้างไว้นาน', suffix: ' นาที', allowDecimal: false, description: 'ครบเวลาแล้วกลับไปทำงานอัตโนมัติ ส่วนการกดปิดจะปิดค้างไว้ (กรอกได้ 1–120)' })}
          </Section>
          <Section title="ความปลอดภัยของพัดลม" hint="กันพัดลมเปิดปิดถี่ และพักมอเตอร์เมื่อเปิดนาน ระหว่างพักโรงเรือนจะร้อนขึ้น จึงควรตั้งพักสั้น ๆ">
            {number('fan_rest_seconds', { label: 'ปิดแล้วพักก่อนเปิดใหม่', suffix: ' วินาที', allowDecimal: false, description: 'ตัวอย่าง: 60 · ใส่ 0 = ไม่พัก (ไม่เกิน 600)' })}
            {number('fan_max_run_minutes', { label: 'เปิดต่อเนื่องได้สูงสุด', suffix: ' นาที', description: 'ตัวอย่าง: 60 ครบแล้วปิดพัก · ใส่ 0 = ไม่จำกัด (ไม่เกิน 1440)' })}
            {number('fan_cut_rest_minutes', { label: 'พักหลังเปิดครบเวลา', suffix: ' นาที', description: 'ตัวอย่าง: 5 (มากกว่า 0 ไม่เกิน 60)' })}
          </Section>
          <Section title="ความปลอดภัยของปั๊ม" hint="กันปั๊มทำงานนานเกินไป">
            {number('max_run_minutes', { label: 'ทำงานต่อเนื่องได้สูงสุด', suffix: ' นาที', placeholder: 'เช่น 10', description: 'ตัวอย่าง: 10 ครบแล้วตัดทันที (ไม่เกิน 120)' })}
            {number('rest_minutes', { label: 'พักหลังถูกตัด', suffix: ' นาที', placeholder: 'เช่น 60', description: 'ตัวอย่าง: 60 · ใส่ 0 = ไม่พัก (ไม่เกิน 720)' })}
          </Section>
        </SimpleGrid>
        {!readOnly && (
          <Card withBorder shadow="md" padding="sm" className="save-bar">
            <Group justify="space-between">
              <Badge variant="light" size="lg" tt="none" color={form.isDirty() ? 'orange' : 'gray'}>
                {form.isDirty() ? 'ยังไม่ได้บันทึก' : 'ไม่มีการแก้ไข'}
              </Badge>
              <Group gap="xs">
                <Button variant="default" disabled={!form.isDirty()} onClick={() => { form.reset(); form.clearErrors(); }}>ยกเลิก</Button>
                <Button type="submit" loading={busy} disabled={!form.isDirty()}>บันทึก</Button>
              </Group>
            </Group>
          </Card>
        )}
      </Stack>
    </form>
  );
}

const bytes = (text) => new TextEncoder().encode(text).length;

const checkPassword = (v) => (
  v.length < 8 ? 'อย่างน้อย 8 ตัว' : bytes(v) > 72 ? 'ยาวเกินไป (ภาษาไทยได้ไม่เกิน 24 ตัว)' : null
);

/** ฟอร์มตั้งรหัสใหม่: target = ผู้ใช้ที่ admin ตั้งรหัสให้ ไม่ส่งมา = เปลี่ยนรหัสของตัวเอง (ต้องใส่รหัสเดิม) */
function PasswordForm({ target, onDone }) {
  const [busy, setBusy] = useState(false);
  const form = useForm({
    initialValues: { current: '', password: '', confirm: '' },
    validate: {
      current: (v) => (target || v ? null : 'กรุณากรอกรหัสผ่านเดิม'),
      password: checkPassword,
      confirm: (v, all) => (v === all.password ? null : 'รหัสผ่านสองช่องไม่ตรงกัน'),
    },
    validateInputOnBlur: true,
  });
  const save = ({ current, password }) => {
    setBusy(true);
    const request = target
      ? api(`/users/${target.id}/password`, { method: 'PUT', body: { password } })
      : api('/me/password', { method: 'PUT', body: { current, password } })
        .then(({ token }) => session.set({ ...session.get(), token }));
    request
      .then(() => {
        notifications.show({
          color: 'green',
          title: target ? `ตั้งรหัสใหม่ให้ ${target.name} แล้ว` : 'เปลี่ยนรหัสผ่านแล้ว',
          message: target ? 'แจ้งรหัสใหม่ให้เจ้าของบัญชี' : 'เครื่องอื่นที่เข้าสู่ระบบค้างไว้ต้องเข้าใหม่',
        });
        onDone();
      })
      .catch((e) => { showError(e); setBusy(false); });
  };
  return (
    <form onSubmit={form.onSubmit(save)} noValidate>
      <Stack>
        {target
          ? <Text size="sm" c="dimmed">{target.name} จะถูกออกจากระบบทุกเครื่อง และต้องเข้าด้วยรหัสใหม่</Text>
          : <PasswordInput size="md" label="รหัสผ่านเดิม" autoComplete="current-password" data-autofocus
              {...form.getInputProps('current')} />}
        <PasswordInput size="md" label="รหัสผ่านใหม่" placeholder="อย่างน้อย 8 ตัว" autoComplete="new-password"
          {...form.getInputProps('password')} />
        <PasswordInput size="md" label="ยืนยันรหัสผ่านใหม่" placeholder="พิมพ์รหัสผ่านใหม่อีกครั้ง"
          autoComplete="new-password" {...form.getInputProps('confirm')} />
        <Button type="submit" size="md" loading={busy}>บันทึกรหัสผ่าน</Button>
      </Stack>
    </form>
  );
}

/** target: undefined = ปิด, null = รหัสของตัวเอง, ผู้ใช้ = admin ตั้งให้ */
export function PasswordModal({ target, onClose }) {
  return (
    <Modal opened={target !== undefined} onClose={onClose} centered transitionProps={{ duration: 0 }}
      title={target ? 'ตั้งรหัสผ่านใหม่' : 'เปลี่ยนรหัสผ่าน'} closeButtonProps={{ 'aria-label': 'ปิด' }}>
      <PasswordForm target={target} onDone={onClose} />
    </Modal>
  );
}

export function Users({ me }) {
  const [resetting, setResetting] = useState(undefined);
  const [users, reload] = usePoll('/users', 10000);
  const [busy, setBusy] = useState(false);
  const form = useForm({
    initialValues: { name: '', password: '', confirm: '', role: 'keeper' },
    validate: {
      name: (v) => (v.trim().length < 3 ? 'อย่างน้อย 3 ตัวอักษร' : v.trim().length > 40 ? 'ไม่เกิน 40 ตัวอักษร' : null),
      password: checkPassword,
      confirm: (v, all) => (v === all.password ? null : 'รหัสผ่านสองช่องไม่ตรงกัน'),
    },
    validateInputOnBlur: true,
  });
  const add = ({ name, password, role }) => {
    setBusy(true);
    api('/users', { method: 'POST', body: { name: name.trim(), password, role } })
      .then(() => {
        notifications.show({ color: 'green', title: 'เพิ่มผู้ใช้แล้ว', message: name.trim() });
        form.reset();
        reload();
      })
      .catch(showError)
      .finally(() => setBusy(false));
  };

  return (
    <SimpleGrid cols={{ base: 1, md: 2 }} style={{ alignItems: 'start' }}>
      <Section title="เพิ่มผู้ใช้" hint="กรอกครบทุกช่องแล้วกดเพิ่มผู้ใช้">
        <form onSubmit={form.onSubmit(add)} noValidate>
          <Stack>
            <TextInput size="md" label="ชื่อผู้ใช้" placeholder="เช่น somchai" description="ใช้ตอนเข้าสู่ระบบ ยาว 3–40 ตัวอักษร"
              autoComplete="off" autoCapitalize="none" {...form.getInputProps('name')} />
            <PasswordInput size="md" label="รหัสผ่าน" placeholder="อย่างน้อย 8 ตัว"
              description="แนะนำ: ผสมคำและตัวเลขที่เจ้าของบัญชีจำได้ ห้ามใช้ชื่อผู้ใช้ซ้ำ" autoComplete="new-password"
              {...form.getInputProps('password')} />
            <PasswordInput size="md" label="ยืนยันรหัสผ่าน" placeholder="พิมพ์รหัสผ่านเดิมอีกครั้ง"
              autoComplete="new-password" {...form.getInputProps('confirm')} />
            <Radio.Group label="บทบาท" {...form.getInputProps('role')}>
              <Stack gap="xs" mt="xs">
                <Radio value="keeper" label={ROLE_NAME.keeper} description="สั่งงาน ตั้งค่า และรับทราบแจ้งเตือน" />
                <Radio value="admin" label={ROLE_NAME.admin} description="จัดการผู้ใช้ และดูข้อมูลอย่างเดียว" />
              </Stack>
            </Radio.Group>
            <Button type="submit" size="md" loading={busy}>เพิ่มผู้ใช้</Button>
          </Stack>
        </form>
      </Section>
      <Section title="ผู้ใช้ทั้งหมด" hint={`${users?.length ?? '…'} บัญชี`}>
        {(users || []).map((u) => (
          <Group key={u.id} justify="space-between" wrap="nowrap">
            <Stack gap={2} align="flex-start" miw={0}>
              <Text fw={500} truncate maw="100%">{u.name}</Text>
              <Badge variant="light" tt="none" color={u.role === 'admin' ? 'grape' : 'leaf'}>{ROLE_NAME[u.role]}</Badge>
            </Stack>
            {u.name !== me && (
              <Button variant="default" style={{ flexShrink: 0 }} onClick={() => setResetting(u)}
                aria-label={`ตั้งรหัสใหม่ให้ ${u.name}`}>ตั้งรหัสใหม่</Button>
            )}
          </Group>
        ))}
        <PasswordModal target={resetting} onClose={() => setResetting(undefined)} />
      </Section>
    </SimpleGrid>
  );
}
