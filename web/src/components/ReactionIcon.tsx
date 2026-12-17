import { useId } from 'react'
import type { ReactionId } from '../lib/types'

// Drawn from simple shapes (circles, triangles, lines) so the screen can draw the same thing.
export function ReactionIcon({ id, size = 48 }: { id: ReactionId | string; size?: number }) {
  const maskId = useId()
  return (
    <svg viewBox="0 0 64 64" width={size} height={size} aria-hidden="true">
      {shape(id, maskId)}
    </svg>
  )
}

function heart(cx: number, cy: number, r: number, fill: string) {
  // two circles + a triangle, like on the screen
  return (
    <g fill={fill}>
      <circle cx={cx - r * 0.95} cy={cy - r * 0.3} r={r} />
      <circle cx={cx + r * 0.95} cy={cy - r * 0.3} r={r} />
      <polygon points={`${cx - r * 1.92},${cy} ${cx + r * 1.92},${cy} ${cx},${cy + r * 2.1}`} />
    </g>
  )
}

function shape(id: string, maskId: string) {
  switch (id) {
    case 'heart':
      return heart(32, 30, 12, '#ff4d6d')
    case 'hug':
      return (
        <>
          {heart(24, 28, 9, '#ff7ac8')}
          {heart(40, 36, 9, '#ff4d6d')}
        </>
      )
    case 'smile':
      return (
        <>
          <circle cx="32" cy="32" r="24" fill="#ffd23f" />
          <circle cx="24" cy="27" r="3.5" fill="#3a2a00" />
          <circle cx="40" cy="27" r="3.5" fill="#3a2a00" />
          <path d="M20 37 Q32 50 44 37" fill="none" stroke="#3a2a00" strokeWidth="4" strokeLinecap="round" />
        </>
      )
    case 'star':
      return <polygon fill="#ffd23f" points={starPoints(32, 33, 26, 11)} />
    case 'sun':
      return (
        <g stroke="#ffb703" strokeWidth="4" strokeLinecap="round">
          {Array.from({ length: 8 }, (_, i) => {
            const a = (i * Math.PI) / 4
            return (
              <line key={i} x1={32 + Math.cos(a) * 20} y1={32 + Math.sin(a) * 20} x2={32 + Math.cos(a) * 28} y2={32 + Math.sin(a) * 28} />
            )
          })}
          <circle cx="32" cy="32" r="14" fill="#ffb703" stroke="none" />
        </g>
      )
    case 'moon':
      return (
        <>
          <mask id={maskId}>
            <rect width="64" height="64" fill="#fff" />
            <circle cx="44" cy="24" r="19" fill="#000" />
          </mask>
          <circle cx="32" cy="32" r="22" fill="#cdd6ff" mask={`url(#${maskId})`} />
        </>
      )
    default:
      return <circle cx="32" cy="32" r="20" fill="#cccccc" />
  }
}

function starPoints(cx: number, cy: number, R: number, r: number) {
  const pts: string[] = []
  for (let i = 0; i < 10; i++) {
    const rad = i % 2 ? r : R
    const a = -Math.PI / 2 + (i * Math.PI) / 5
    pts.push(`${(cx + Math.cos(a) * rad).toFixed(1)},${(cy + Math.sin(a) * rad).toFixed(1)}`)
  }
  return pts.join(' ')
}
