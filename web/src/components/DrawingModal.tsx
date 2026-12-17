import { useState } from 'react'
import type { Message } from '../lib/types'
import { isDrawing } from '../lib/types'
import { dayLabel, hourMin } from '../lib/time'
import { DrawingView } from './DrawingView'

type Props = { message: Message; onClose: () => void; onDrawBack: () => void }

export function DrawingModal({ message, onClose, onDrawBack }: Props) {
  const [key, setKey] = useState(1)
  if (!isDrawing(message.payload)) return null
  const fromScreen = message.direction === 'from_screen'
  return (
    <div className="sheet-backdrop center" onClick={onClose}>
      <div className="viewer" role="dialog" aria-label="Drawing" onClick={(e) => e.stopPropagation()}>
        <DrawingView drawing={message.payload} replay replayKey={key} className="viewer-drawing" />
        <p className="muted small">
          {fromScreen ? 'From the screen' : 'You drew this'} · {dayLabel(message.created_at)}, {hourMin(message.created_at)}
        </p>
        <div className="sheet-actions">
          <button className="btn-quiet" onClick={() => setKey((k) => k + 1)}>
            Replay
          </button>
          <div className="row-gap">
            {fromScreen && (
              <button className="btn-quiet" onClick={onDrawBack}>
                Draw back
              </button>
            )}
            <button className="btn" onClick={onClose}>
              Close
            </button>
          </div>
        </div>
      </div>
    </div>
  )
}
