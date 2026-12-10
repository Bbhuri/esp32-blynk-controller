import { useState } from 'react';
import { Card, Group, Text, Title } from '@mantine/core';
import { useElementSize } from '@mantine/hooks';

const H = 200, L = 36, R = 12, T = 12, B = 26;
const clock = (iso) => new Date(iso).toLocaleTimeString('th-TH', { hour: '2-digit', minute: '2-digit' });

/** กราฟเส้นหนึ่งชุดข้อมูล วาดตามความกว้างจริงของการ์ด ตัวหนังสือจึงไม่เล็กลงบนมือถือ */
export default function Chart({ title, unit, color, rows, field }) {
  const [hover, setHover] = useState(null);
  const { ref, width } = useElementSize();
  const W = Math.max(width, 240);
  const points = rows.filter((r) => r[field] != null);

  let plot = <Text c="dimmed" size="sm" py="xl" ta="center">รอข้อมูลสักครู่</Text>;
  let shown = null;
  let label = clock;
  if (points.length >= 2) {
    const values = points.map((p) => p[field]);
    const low = Math.floor(Math.min(...values) - 1);
    const high = Math.ceil(Math.max(...values) + 1);
    const t0 = new Date(points[0].t).getTime();
    const span = new Date(points.at(-1).t).getTime() - t0 || 1;
    if (span > 86400000) {
      label = (iso) => new Date(iso).toLocaleString('th-TH', { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' });
    }
    const x = (p) => L + ((new Date(p.t).getTime() - t0) / span) * (W - L - R);
    const y = (v) => T + (1 - (v - low) / (high - low)) * (H - T - B);
    const move = (event) => {
      const px = event.clientX - event.currentTarget.getBoundingClientRect().left;
      setHover(points.reduce((best, p) => (Math.abs(x(p) - px) < Math.abs(x(best) - px) ? p : best)));
    };
    shown = (hover && points.find((p) => p.t === hover.t)) || points.at(-1);
    plot = (
      <svg viewBox={`0 0 ${W} ${H}`} height={H} role="img" aria-label={`${title} ตามเวลา`}
        onPointerMove={move} onPointerDown={move} onPointerLeave={() => setHover(null)}>
        {[0, 0.5, 1].map((f) => {
          const v = low + f * (high - low);
          return (
            <g key={f}>
              <line x1={L} x2={W - R} y1={y(v)} y2={y(v)} stroke="#e9ecef" />
              <text x={L - 6} y={y(v) + 4} textAnchor="end">{Math.round(v)}</text>
            </g>
          );
        })}
        <text x={L} y={H - 6}>{label(points[0].t)}</text>
        <text x={W - R} y={H - 6} textAnchor="end">{label(points.at(-1).t)}</text>
        <polyline fill="none" stroke={color} strokeWidth="2" strokeLinejoin="round"
          points={points.map((p) => `${x(p)},${y(p[field])}`).join(' ')} />
        {hover && <line x1={x(shown)} x2={x(shown)} y1={T} y2={H - B} stroke="#adb5bd" />}
        <circle cx={x(shown)} cy={y(shown[field])} r="4.5" fill={color} stroke="#fff" strokeWidth="2" />
      </svg>
    );
  }

  return (
    <Card withBorder padding="md" className="chart">
      <Group justify="space-between" mb="xs">
        <Title order={5}>{title} ({unit})</Title>
        {shown && <Text size="sm" c="dimmed" className="tabular">{label(shown.t)} · <b>{shown[field].toFixed(1)} {unit}</b></Text>}
      </Group>
      <div ref={ref}>{plot}</div>
    </Card>
  );
}
