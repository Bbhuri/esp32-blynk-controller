import { StrictMode, useRef, useState } from 'react';
import { createRoot } from 'react-dom/client';
import { api, session } from './api.js';
import { Dashboard, History, Settings, Users, usePoll } from './pages.jsx';
import './style.css';

function Login({ onLogin }) {
  const [name, setName] = useState('keeper');
  const [password, setPassword] = useState('');
  const [error, setError] = useState('');
  const submit = (event) => {
    event.preventDefault();
    api('/login', { method: 'POST', body: { name, password } })
      .then((user) => { session.set(user); onLogin(user); })
      .catch((e) => setError(e.message));
  };
  return (
    <form className="card form login" onSubmit={submit}>
      <h2>🌱 โรงเรือนอัจฉริยะ</h2>
      <label>ชื่อผู้ใช้<input value={name} onChange={(e) => setName(e.target.value)} autoComplete="username" /></label>
      <label>รหัสผ่าน<input type="password" value={password} onChange={(e) => setPassword(e.target.value)} autoComplete="current-password" /></label>
      {error && <p role="alert">❌ {error}</p>}
      <button className="primary">เข้าสู่ระบบ</button>
    </form>
  );
}

function Shell({ user, onLogout }) {
  const [tab, setTab] = useState('ภาพรวม');
  const [message, setMessage] = useState('');
  const [data, , failed] = usePoll('/state', 2000);
  const live = data && { ...data, online: !failed && data.online };
  const timer = useRef();
  const notify = (text) => {
    setMessage(text);
    clearTimeout(timer.current);
    timer.current = setTimeout(() => setMessage(''), 4000);
  };
  const tabs = ['ภาพรวม', 'ตั้งค่า', 'ประวัติและแจ้งเตือน', ...(user.role === 'admin' ? ['ผู้ใช้'] : [])];
  return (
    <main>
      <header>
        <h2>🌱 โรงเรือน 1</h2>
        <span className="badge">{failed ? '🔴 ติดต่อเซิร์ฟเวอร์ไม่ได้' : live?.online ? '🟢 ตู้ออนไลน์' : '🔴 ตู้ออฟไลน์'}</span>
        {live?.state?.estop && <span className="badge alarm">⛔ หยุดฉุกเฉิน</span>}
        <span className="spacer" />
        <span>{user.name} · {user.role === 'admin' ? 'ผู้ดูแลระบบ' : 'ผู้ดูแลโรงเรือน'}</span>
        <button onClick={onLogout}>ออกจากระบบ</button>
      </header>
      <nav>
        {tabs.map((t) => (
          <button key={t} className={t === tab ? 'active' : ''} onClick={() => setTab(t)}>
            {t}{t === 'ประวัติและแจ้งเตือน' && live?.open_alerts > 0 && ` (${live.open_alerts})`}
          </button>
        ))}
      </nav>
      {message && <div className="toast" role="status">{message}</div>}
      {tab === 'ภาพรวม' && <Dashboard live={live} role={user.role} notify={notify} />}
      {tab === 'ตั้งค่า' && <Settings role={user.role} notify={notify} />}
      {tab === 'ประวัติและแจ้งเตือน' && <History role={user.role} notify={notify} />}
      {tab === 'ผู้ใช้' && <Users notify={notify} />}
    </main>
  );
}

function App() {
  const [user, setUser] = useState(session.get());
  const logout = () => { session.clear(); setUser(null); };
  return user ? <Shell user={user} onLogout={logout} /> : <Login onLogin={setUser} />;
}

createRoot(document.getElementById('root')).render(<StrictMode><App /></StrictMode>);
