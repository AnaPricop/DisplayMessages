import { useCallback, useEffect, useRef, useState } from 'react'
import { CANVAS_H, CANVAS_W, DRAW_BG, MAX_POINTS, PEN_COLORS, PEN_WIDTHS, type Drawing, type Stroke } from '../lib/types'

type Props = { onClose: () => void; onSend: (d: Drawing) => Promise<boolean>; title?: string }

function countPoints(strokes: Stroke[]) {
  return strokes.reduce((n, s) => n + s.p.length / 2, 0)
}

export function DrawSheet({ onClose, onSend, title = 'Draw on the screen' }: Props) {
  const canvasRef = useRef<HTMLCanvasElement>(null)
  const strokes = useRef<Stroke[]>([])
  const current = useRef<Stroke | null>(null)
  const [color, setColor] = useState(PEN_COLORS[0])
  const [width, setWidth] = useState(PEN_WIDTHS[1])
  const [count, setCount] = useState(0)
  const [points, setPoints] = useState(0)
  const [busy, setBusy] = useState(false)
  const [full, setFull] = useState(false)

  const redraw = useCallback(() => {
    const c = canvasRef.current
    if (!c) return
    const ctx = c.getContext('2d')!
    const scale = c.width / CANVAS_W
    ctx.setTransform(scale, 0, 0, scale, 0, 0)
    ctx.fillStyle = DRAW_BG
    ctx.fillRect(0, 0, CANVAS_W, CANVAS_H)
    const all = current.current ? [...strokes.current, current.current] : strokes.current
    for (const s of all) drawStroke(ctx, s)
  }, [])

  // canvas resolution follows the phone's pixel density
  useEffect(() => {
    const c = canvasRef.current!
    const fit = () => {
      const w = c.clientWidth
      const dpr = Math.min(window.devicePixelRatio || 1, 3)
      c.width = Math.round(w * dpr)
      c.height = Math.round(((w * CANVAS_H) / CANVAS_W) * dpr)
      redraw()
    }
    fit()
    const ro = new ResizeObserver(fit)
    ro.observe(c)
    return () => ro.disconnect()
  }, [redraw])

  const toCanvas = (e: React.PointerEvent) => {
    const r = canvasRef.current!.getBoundingClientRect()
    const x = ((e.clientX - r.left) / r.width) * CANVAS_W
    const y = ((e.clientY - r.top) / r.height) * CANVAS_H
    return [Math.round(Math.max(0, Math.min(CANVAS_W - 1, x))), Math.round(Math.max(0, Math.min(CANVAS_H - 1, y)))]
  }

  const down = (e: React.PointerEvent) => {
    if (countPoints(strokes.current) >= MAX_POINTS) {
      setFull(true)
      return
    }
    e.currentTarget.setPointerCapture(e.pointerId)
    const [x, y] = toCanvas(e)
    current.current = { c: color, w: width, p: [x, y] }
    redraw()
  }

  const move = (e: React.PointerEvent) => {
    const s = current.current
    if (!s) return
    const [x, y] = toCanvas(e)
    const lx = s.p[s.p.length - 2]
    const ly = s.p[s.p.length - 1]
    if (Math.hypot(x - lx, y - ly) < 2) return
    if (countPoints(strokes.current) + s.p.length / 2 >= MAX_POINTS) {
      setFull(true)
      return
    }
    s.p.push(x, y)
    const ctx = canvasRef.current!.getContext('2d')!
    ctx.strokeStyle = s.c
    ctx.lineWidth = s.w
    ctx.lineCap = 'round'
    ctx.lineJoin = 'round'
    ctx.beginPath()
    ctx.moveTo(lx, ly)
    ctx.lineTo(x, y)
    ctx.stroke()
  }

  const up = () => {
    if (!current.current) return
    strokes.current = [...strokes.current, current.current]
    current.current = null
    setCount(strokes.current.length)
    setPoints(countPoints(strokes.current))
  }

  const undo = () => {
    strokes.current = strokes.current.slice(0, -1)
    setCount(strokes.current.length)
    setPoints(countPoints(strokes.current))
    setFull(false)
    redraw()
  }

  const clear = () => {
    strokes.current = []
    setCount(0)
    setPoints(0)
    setFull(false)
    redraw()
  }

  const send = async () => {
    if (!strokes.current.length) return
    setBusy(true)
    const ok = await onSend({ s: strokes.current })
    setBusy(false)
    if (ok) onClose()
  }

  return (
    <div className="draw-page" role="dialog" aria-label={title}>
      <header className="draw-head">
        <button className="btn-quiet" onClick={onClose}>
          Cancel
        </button>
        <h2>{title}</h2>
        <button className="btn small-btn" disabled={!count || busy} onClick={send}>
          {busy ? 'Sending…' : 'Send'}
        </button>
      </header>

      <div className="draw-canvas-wrap">
        <canvas
          ref={canvasRef}
          className="draw-canvas"
          onPointerDown={down}
          onPointerMove={move}
          onPointerUp={up}
          onPointerCancel={up}
        />
        {!count && <p className="draw-hint">Draw with your finger. The screen replays it stroke by stroke.</p>}
      </div>
      <div className="ink-meter" aria-label="Space left in the drawing">
        <span style={{ width: `${Math.min(100, (points / MAX_POINTS) * 100)}%` }} />
      </div>
      {full && <p className="error center">The drawing is full. Undo a stroke or send it as it is.</p>}

      <div className="draw-tools">
        <div className="swatches" role="radiogroup" aria-label="Colour">
          {PEN_COLORS.map((c) => (
            <button
              key={c}
              role="radio"
              aria-checked={c === color}
              aria-label={`Colour ${c}`}
              className={`swatch ${c === color ? 'on' : ''}`}
              style={{ background: c }}
              onClick={() => setColor(c)}
            />
          ))}
        </div>
        <div className="tool-row">
          <div className="widths" role="radiogroup" aria-label="Pen size">
            {PEN_WIDTHS.map((w) => (
              <button
                key={w}
                role="radio"
                aria-checked={w === width}
                aria-label={`Pen size ${w}`}
                className={`width ${w === width ? 'on' : ''}`}
                onClick={() => setWidth(w)}
              >
                <span style={{ width: w + 4, height: w + 4, background: color }} />
              </button>
            ))}
          </div>
          <button className="btn-quiet" disabled={!count} onClick={undo}>
            Undo
          </button>
          <button className="btn-quiet" disabled={!count} onClick={clear}>
            Clear
          </button>
        </div>
      </div>
    </div>
  )
}

function drawStroke(ctx: CanvasRenderingContext2D, s: Stroke) {
  ctx.strokeStyle = s.c
  ctx.fillStyle = s.c
  ctx.lineWidth = s.w
  ctx.lineCap = 'round'
  ctx.lineJoin = 'round'
  if (s.p.length <= 2) {
    ctx.beginPath()
    ctx.arc(s.p[0], s.p[1], s.w / 2, 0, Math.PI * 2)
    ctx.fill()
    return
  }
  ctx.beginPath()
  ctx.moveTo(s.p[0], s.p[1])
  for (let i = 2; i < s.p.length; i += 2) ctx.lineTo(s.p[i], s.p[i + 1])
  ctx.stroke()
}
