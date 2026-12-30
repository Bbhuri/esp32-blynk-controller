export const session = {
  get: () => JSON.parse(sessionStorage.getItem('user') || 'null'),
  set: (user) => sessionStorage.setItem('user', JSON.stringify(user)),
  clear: () => sessionStorage.removeItem('user'),
};

export async function api(path, { method = 'GET', body } = {}) {
  const token = session.get()?.token;
  const response = await fetch(`/api${path}`, {
    method,
    headers: {
      'Content-Type': 'application/json',
      ...(token && { Authorization: `Bearer ${token}` }),
    },
    body: body && JSON.stringify(body),
  }).catch(() => { throw new Error('ติดต่อเซิร์ฟเวอร์ไม่ได้'); });
  // คำขอที่ส่งไปก่อนเปลี่ยนรหัสผ่านใช้ token เก่า ไม่นับว่าหมดเวลาเข้าสู่ระบบ
  if (response.status === 401 && path !== '/login' && token === session.get()?.token) {
    session.clear();
    location.reload();
  }
  const data = await response.json().catch(() => ({}));
  if (!response.ok) throw new Error(typeof data.detail === 'string' ? data.detail : 'ข้อมูลไม่ถูกต้อง');
  return data;
}

export const timeText = (iso) =>
  new Date(iso).toLocaleString('th-TH', { dateStyle: 'short', timeStyle: 'medium' });
