import { StrictMode, useState } from 'react';
import { createRoot } from 'react-dom/client';
import {
  Alert, AppShell, Badge, Button, Card, Center, Group, Indicator, MantineProvider, Menu, NavLink, PasswordInput,
  Stack, Text, TextInput, ThemeIcon, Title, UnstyledButton, createTheme,
} from '@mantine/core';
import { useForm } from '@mantine/form';
import { useMediaQuery } from '@mantine/hooks';
import { Notifications } from '@mantine/notifications';
import {
  IconAlertTriangle, IconHistory, IconHome, IconKey, IconLogout, IconPlant2, IconSettings, IconUser, IconUsers,
} from '@tabler/icons-react';
import { api, session } from './api.js';
import { Dashboard, ROLE_NAME, usePoll } from './pages.jsx';
import { PasswordModal, Settings, Users } from './forms.jsx';
import History from './history.jsx';
import '@mantine/core/styles.css';
import '@mantine/dates/styles.css';
import '@mantine/notifications/styles.css';
import './style.css';

const FONT = 'system-ui, -apple-system, "Sukhumvit Set", "Thonburi", sans-serif';
const theme = createTheme({
  primaryColor: 'leaf',
  primaryShade: 7,
  colors: {
    leaf: ['#ecf8f1', '#dbeee3', '#b6dcc6', '#8dcaa6', '#6bba8b', '#55b07a', '#47aa71', '#1f6f4a', '#2c8057', '#1b6e46'],
  },
  defaultRadius: 'md',
  fontFamily: FONT,
  headings: { fontFamily: FONT },
  cursorType: 'pointer',
});

const PAGES = [
  { id: 'home', label: 'ภาพรวม', icon: IconHome, hint: 'ค่าปัจจุบันและการสั่งงาน' },
  { id: 'settings', label: 'ตั้งค่า', icon: IconSettings, hint: 'กำหนดว่าพัดลมและปั๊มทำงานเมื่อไร' },
  { id: 'history', label: 'ประวัติ', icon: IconHistory, hint: 'การแจ้งเตือน คำสั่ง และการใช้งาน' },
  { id: 'users', label: 'ผู้ใช้', icon: IconUsers, hint: 'บัญชีที่เข้าระบบได้', role: 'admin' },
];

function Login({ onLogin }) {
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const form = useForm({
    initialValues: { name: '', password: '' },
    validate: {
      name: (v) => (v.trim() ? null : 'กรุณากรอกชื่อผู้ใช้'),
      password: (v) => (v ? null : 'กรุณากรอกรหัสผ่าน'),
    },
  });
  const submit = ({ name, password }) => {
    setBusy(true);
    setError('');
    api('/login', { method: 'POST', body: { name: name.trim(), password } })
      .then((user) => { session.set(user); onLogin(user); })
      .catch((e) => { setError(e.message); setBusy(false); });
  };
  return (
    <Center mih="100dvh" p="md">
      <Card withBorder shadow="sm" padding="xl" w="100%" maw={400}>
        <form onSubmit={form.onSubmit(submit)} noValidate>
          <Stack>
            <Stack align="center" gap={4}>
              <ThemeIcon size={56} radius="xl" variant="light"><IconPlant2 size={32} /></ThemeIcon>
              <Title order={2}>โรงเรือนอัจฉริยะ</Title>
              <Text c="dimmed" size="sm">เข้าสู่ระบบเพื่อดูและควบคุมโรงเรือน</Text>
            </Stack>
            <TextInput size="md" label="ชื่อผู้ใช้" placeholder="เช่น keeper"
              description="keeper = ผู้ดูแลโรงเรือน · admin = ผู้ดูแลระบบ"
              autoComplete="username" autoCapitalize="none" autoFocus {...form.getInputProps('name')} />
            <PasswordInput size="md" label="รหัสผ่าน" placeholder="กรอกรหัสผ่านของบัญชีนี้"
              description="กดรูปตาเพื่อดูรหัสที่พิมพ์" autoComplete="current-password" {...form.getInputProps('password')} />
            {error && <Alert color="red" icon={<IconAlertTriangle />} role="alert">{error}</Alert>}
            <Button type="submit" size="md" loading={busy}>เข้าสู่ระบบ</Button>
          </Stack>
        </form>
      </Card>
    </Center>
  );
}

function Shell({ user, onLogout }) {
  const [page, setPage] = useState('home');
  const [password, setPassword] = useState(undefined);
  const mobile = useMediaQuery('(max-width: 47.99em)');
  const [data, , failed, patch] = usePoll('/state', 2000);
  const live = data && { ...data, online: !failed && data.online };
  const pages = PAGES.filter((p) => !p.role || p.role === user.role);
  const current = pages.find((p) => p.id === page);
  const alerts = live?.open_alerts || 0;

  const status = failed
    ? { color: 'red', text: 'ติดต่อเซิร์ฟเวอร์ไม่ได้' }
    : !live ? { color: 'gray', text: 'กำลังเชื่อมต่อ' }
      : live.online ? { color: 'green', text: 'ตู้ออนไลน์' } : { color: 'red', text: 'ตู้ออฟไลน์' };
  const go = (id) => { setPage(id); window.scrollTo(0, 0); };
  const withCount = (id, icon) => (
    <Indicator color="red" label={alerts} size={16} disabled={id !== 'history' || !alerts}>{icon}</Indicator>
  );

  return (
    <AppShell
      header={{ height: 60 }}
      navbar={{ width: 220, breakpoint: 'sm', collapsed: { mobile: true } }}
      footer={{ height: 64, collapsed: !mobile }}
      padding="md"
    >
      <AppShell.Header>
        <Group h="100%" px="md" justify="space-between" wrap="nowrap">
          <Group gap="xs" wrap="nowrap">
            <ThemeIcon variant="light" size="lg"><IconPlant2 size={22} /></ThemeIcon>
            <Text fw={700}>โรงเรือน 1</Text>
          </Group>
          <Group gap="xs" wrap="nowrap">
            <Badge color={status.color} variant="dot" size="lg" tt="none">{status.text}</Badge>
            <Menu position="bottom-end" width={220}>
              <Menu.Target>
                <Button variant="default" px="sm" aria-label="บัญชีผู้ใช้" leftSection={mobile ? null : <IconUser size={18} />}>
                  {mobile ? <IconUser size={18} /> : user.name}
                </Button>
              </Menu.Target>
              <Menu.Dropdown>
                <Menu.Label>{user.name} · {ROLE_NAME[user.role]}</Menu.Label>
                <Menu.Item leftSection={<IconKey size={16} />} onClick={() => setPassword(null)}>เปลี่ยนรหัสผ่าน</Menu.Item>
                <Menu.Item leftSection={<IconLogout size={16} />} onClick={onLogout}>ออกจากระบบ</Menu.Item>
              </Menu.Dropdown>
            </Menu>
          </Group>
        </Group>
      </AppShell.Header>

      <AppShell.Navbar p="xs">
        {pages.map((p) => (
          <NavLink key={p.id} component="button" label={p.label} active={p.id === page} onClick={() => go(p.id)}
            leftSection={<p.icon size={20} />}
            rightSection={p.id === 'history' && alerts > 0 ? <Badge color="red" circle>{alerts}</Badge> : null} />
        ))}
      </AppShell.Navbar>

      <AppShell.Main>
        <Stack maw={1100} mx="auto" gap="md">
          <div>
            <Title order={3}>{current.label}</Title>
            <Text c="dimmed" size="sm">{current.hint}</Text>
          </div>
          {live?.state?.estop && (
            <Alert color="red" variant="filled" icon={<IconAlertTriangle />} title="หยุดฉุกเฉินอยู่">
              พัดลมและปั๊มถูกปิดจนกว่าผู้ดูแลโรงเรือนจะยกเลิก
            </Alert>
          )}
          {(failed || (live && !live.online)) && (
            <Alert color="orange" icon={<IconAlertTriangle />} title={status.text}>
              ค่าที่เห็นเป็นค่าล่าสุดก่อนขาดการติดต่อ ระบบจะเชื่อมต่อใหม่ให้เอง
            </Alert>
          )}
          {page === 'home' && <Dashboard live={live} role={user.role} onState={(state) => patch((d) => d && { ...d, state })} />}
          {page === 'settings' && <Settings role={user.role} />}
          {page === 'history' && <History role={user.role} />}
          {page === 'users' && <Users me={user.name} />}
        </Stack>
        <PasswordModal target={password} onClose={() => setPassword(undefined)} />
      </AppShell.Main>

      <AppShell.Footer hidden={!mobile}>
        <nav className="bottom-nav">
          {pages.map((p) => (
            <UnstyledButton key={p.id} aria-current={p.id === page ? 'page' : undefined} onClick={() => go(p.id)}>
              {withCount(p.id, <p.icon size={22} />)}
              {p.label}
            </UnstyledButton>
          ))}
        </nav>
      </AppShell.Footer>
    </AppShell>
  );
}

function App() {
  const [user, setUser] = useState(session.get());
  const logout = () => { session.clear(); setUser(null); };
  return user ? <Shell user={user} onLogout={logout} /> : <Login onLogin={setUser} />;
}

createRoot(document.getElementById('root')).render(
  <StrictMode>
    <MantineProvider theme={theme} forceColorScheme="light">
      <Notifications position="top-center" autoClose={4000} />
      <App />
    </MantineProvider>
  </StrictMode>,
);
