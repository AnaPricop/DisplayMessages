import { useEffect, useState } from 'react'
import { supabase } from '../lib/supabase'
import { MESSAGE_COLS, isDrawing, type Message } from '../lib/types'
import { shortDate } from '../lib/time'
import { DrawingView } from './DrawingView'

type Props = { screenId: string; refreshKey: number; onOpen: (m: Message) => void; onDraw: () => void }

export function Gallery({ screenId, refreshKey, onOpen, onDraw }: Props) {
  const [items, setItems] = useState<Message[] | null>(null)
  const [error, setError] = useState<string | null>(null)

  useEffect(() => {
    supabase
      .from('screen_messages')
      .select(MESSAGE_COLS)
      .eq('screen_id', screenId)
      .eq('kind', 'drawing')
      .order('created_at', { ascending: false })
      .limit(120)
      .then(({ data, error }) => {
        if (error) setError(error.message)
        else setItems(data as Message[])
      })
  }, [screenId, refreshKey])

  if (error) return <p className="error center pad">{error}</p>
  if (!items) return <div className="gallery" />
  if (!items.length) {
    return (
      <div className="empty">
        <p>No drawings yet.</p>
        <p className="muted small">Drawings you send and the ones made on the screen are kept here.</p>
        <button className="btn" onClick={onDraw}>
          Make the first one
        </button>
      </div>
    )
  }
  return (
    <div className="gallery">
      {items.map((m) =>
        isDrawing(m.payload) ? (
          <button key={m.id} className="tile" onClick={() => onOpen(m)}>
            <DrawingView drawing={m.payload} />
            <span className="tile-meta">
              {m.direction === 'from_screen' ? 'Screen' : 'You'} · {shortDate(m.created_at)}
            </span>
          </button>
        ) : null,
      )}
    </div>
  )
}
