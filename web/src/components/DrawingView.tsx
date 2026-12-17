import { useMemo } from 'react'
import { CANVAS_H, CANVAS_W, DRAW_BG, type Drawing } from '../lib/types'

type Props = { drawing: Drawing; replay?: boolean; replayKey?: number; className?: string }

function strokeLength(p: number[]) {
  let len = 0
  for (let i = 2; i < p.length; i += 2) len += Math.hypot(p[i] - p[i - 2], p[i + 1] - p[i - 1])
  return len
}

// Shows a drawing; with replay it draws itself stroke by stroke, the way it was made.
export function DrawingView({ drawing, replay, replayKey, className }: Props) {
  const timing = useMemo(() => {
    let t = 0
    return drawing.s.map((s) => {
      const d = Math.min(1.2, 0.12 + strokeLength(s.p) / 700)
      const item = { delay: t, dur: d }
      t += d + 0.05
      return item
    })
  }, [drawing])

  return (
    <svg
      key={replayKey}
      className={`drawing ${className ?? ''}`}
      viewBox={`0 0 ${CANVAS_W} ${CANVAS_H}`}
      role="img"
      aria-label="Drawing"
    >
      <rect width={CANVAS_W} height={CANVAS_H} fill={DRAW_BG} />
      {drawing.s.map((s, i) => {
        const style = replay
          ? { animationDelay: `${timing[i].delay}s`, animationDuration: `${timing[i].dur}s` }
          : undefined
        if (s.p.length <= 2) {
          return (
            <circle
              key={i}
              className={replay ? 'dot-in' : undefined}
              style={style}
              cx={s.p[0]}
              cy={s.p[1]}
              r={s.w / 2}
              fill={s.c}
            />
          )
        }
        const pts = []
        for (let k = 0; k < s.p.length; k += 2) pts.push(`${s.p[k]},${s.p[k + 1]}`)
        return (
          <polyline
            key={i}
            className={replay ? 'stroke-in' : undefined}
            style={style}
            points={pts.join(' ')}
            pathLength={1}
            fill="none"
            stroke={s.c}
            strokeWidth={s.w}
            strokeLinecap="round"
            strokeLinejoin="round"
          />
        )
      })}
    </svg>
  )
}
