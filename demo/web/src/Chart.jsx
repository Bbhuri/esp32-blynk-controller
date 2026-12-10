import { useState } from 'react';

const W = 560, H = 200, L = 40, R = 12, T = 12, B = 26;
const clock = (iso) => new Date(iso).toLocaleTimeString('th-TH', { hour: '2-digit', minute: '2-digit', second: '2-digit' });

/** กราฟเส้นหนึ่งชุดข้อมูล พร้อมเส้นชี้และค่าเมื่อเอาเมาส์วาง */
export default function Chart({ title, unit, color, rows, field }) {
  const [hover, setHover] = useState(null);
  const points = rows.filter((r) => r[field] != null);
  if (points.length < 2) {
    return (
      <section className="card">
        <h3>{title} ({unit})</h3>
        <p className="muted">รอข้อมูลสักครู่</p>
      </section>
    );
  }
  const values = points.map((p) => p[field]);
  const low = Math.floor(Math.min(...values) - 1);
  const high = Math.ceil(Math.max(...values) + 1);
  const t0 = new Date(points[0].t).getTime();
  const span = new Date(points.at(-1).t).getTime() - t0 || 1;
  const label = (iso) => (span > 86400000
    ? new Date(iso).toLocaleString('th-TH', { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' })
    : clock(iso));
  const x = (p) => L + ((new Date(p.t).getTime() - t0) / span) * (W - L - R);
  const y = (v) => T + (1 - (v - low) / (high - low)) * (H - T - B);

  const move = (event) => {
    const box = event.currentTarget.getBoundingClientRect();
    const px = ((event.clientX - box.left) / box.width) * W;
    setHover(points.reduce((best, p) => (Math.abs(x(p) - px) < Math.abs(x(best) - px) ? p : best)));
  };
  const shown = hover && points.includes(hover) ? hover : points.at(-1);

  return (
    <section className="card">
      <h3>{title} ({unit})</h3>
      <p className="muted">{label(shown.t)} · <b>{shown[field].toFixed(1)} {unit}</b></p>
      <svg viewBox={`0 0 ${W} ${H}`} role="img" aria-label={`${title} ตามเวลา`} onPointerMove={move} onPointerLeave={() => setHover(null)}>
        {[0, 0.5, 1].map((f) => {
          const v = low + f * (high - low);
          return (
            <g key={f}>
              <line x1={L} x2={W - R} y1={y(v)} y2={y(v)} stroke="#e4e3df" />
              <text x={L - 6} y={y(v) + 4} textAnchor="end">{Math.round(v)}</text>
            </g>
          );
        })}
        <text x={L} y={H - 6}>{label(points[0].t)}</text>
        <text x={W - R} y={H - 6} textAnchor="end">{label(points.at(-1).t)}</text>
        <polyline fill="none" stroke={color} strokeWidth="2" strokeLinejoin="round"
          points={points.map((p) => `${x(p)},${y(p[field])}`).join(' ')} />
        {hover && <line x1={x(shown)} x2={x(shown)} y1={T} y2={H - B} stroke="#8a897f" />}
        <circle cx={x(shown)} cy={y(shown[field])} r="4.5" fill={color} stroke="#fff" strokeWidth="2" />
      </svg>
    </section>
  );
}
