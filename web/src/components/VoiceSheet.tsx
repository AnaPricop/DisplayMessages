import { useEffect, useRef, useState } from 'react'
import { duration } from '../lib/time'
import { MAX_VOICE_SECONDS, pickRecorderType, toScreenWav } from '../lib/wav'

// onSend returns null when sent, or the reason it failed
type Props = { onClose: () => void; onSend: (wav: Blob, ms: number) => Promise<string | null> }
type Stage = 'idle' | 'recording' | 'review' | 'sending'

export function VoiceSheet({ onClose, onSend }: Props) {
  const [stage, setStage] = useState<Stage>('idle')
  const [elapsed, setElapsed] = useState(0)
  const [error, setError] = useState<string | null>(null)
  const [preview, setPreview] = useState<{ url: string; blob: Blob } | null>(null)
  const recorder = useRef<MediaRecorder | null>(null)
  const stream = useRef<MediaStream | null>(null)
  const started = useRef(0)

  const stopTracks = () => {
    stream.current?.getTracks().forEach((t) => t.stop())
    stream.current = null
  }

  useEffect(() => () => stopTracks(), [])
  useEffect(() => () => (preview ? URL.revokeObjectURL(preview.url) : undefined), [preview])

  useEffect(() => {
    if (stage !== 'recording') return
    const t = setInterval(() => {
      const ms = Date.now() - started.current
      setElapsed(ms)
      if (ms >= MAX_VOICE_SECONDS * 1000) recorder.current?.stop()
    }, 200)
    return () => clearInterval(t)
  }, [stage])

  const start = async () => {
    setError(null)
    const type = pickRecorderType()
    if (type === null || !navigator.mediaDevices?.getUserMedia) {
      setError('This browser cannot record audio. Try Safari or Chrome.')
      return
    }
    try {
      stream.current = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: true, noiseSuppression: true } })
    } catch {
      setError('Allow the microphone for this site, then try again.')
      return
    }
    const chunks: Blob[] = []
    const rec = new MediaRecorder(stream.current, type ? { mimeType: type } : undefined)
    rec.ondataavailable = (e) => e.data.size && chunks.push(e.data)
    rec.onstop = () => {
      stopTracks()
      const blob = new Blob(chunks, { type: rec.mimeType || type || 'audio/webm' })
      setPreview({ url: URL.createObjectURL(blob), blob })
      setStage('review')
    }
    recorder.current = rec
    started.current = Date.now()
    setElapsed(0)
    rec.start(250)
    setStage('recording')
  }

  const stop = () => recorder.current?.state === 'recording' && recorder.current.stop()

  const discard = () => {
    setPreview(null)
    setElapsed(0)
    setStage('idle')
  }

  const send = async () => {
    if (!preview) return
    setStage('sending')
    setError(null)
    try {
      const { wav, ms } = await toScreenWav(preview.blob)
      const failed = await onSend(wav, ms)
      if (!failed) onClose()
      else {
        setError(failed)
        setStage('review')
      }
    } catch (e) {
      setError(e instanceof Error ? e.message : 'Could not prepare the recording.')
      setStage('review')
    }
  }

  return (
    <div className="sheet-backdrop" onClick={stage === 'recording' ? undefined : onClose}>
      <div className="sheet voice-sheet" role="dialog" aria-label="Voice note" onClick={(e) => e.stopPropagation()}>
        <div className="sheet-grip" />
        <h2>Voice note</h2>
        <p className="muted small">The screen plays it out loud. Up to {MAX_VOICE_SECONDS} seconds.</p>

        <div className="rec-face">
          <span className={`rec-time ${stage === 'recording' ? 'live' : ''}`}>{duration(elapsed)}</span>
          {stage === 'recording' && (
            <div className="rec-bar">
              <span style={{ width: `${(elapsed / (MAX_VOICE_SECONDS * 1000)) * 100}%` }} />
            </div>
          )}
        </div>

        {stage === 'idle' && (
          <button className="rec-btn" onClick={start} aria-label="Start recording">
            <span className="rec-dot" />
          </button>
        )}
        {stage === 'recording' && (
          <button className="rec-btn on" onClick={stop} aria-label="Stop recording">
            <span className="rec-square" />
          </button>
        )}
        {(stage === 'review' || stage === 'sending') && preview && (
          <>
            <audio className="rec-preview" src={preview.url} controls />
            <div className="sheet-actions">
              <button className="btn-quiet" onClick={discard} disabled={stage === 'sending'}>
                Record again
              </button>
              <button className="btn" onClick={send} disabled={stage === 'sending'}>
                {stage === 'sending' ? 'Sending…' : 'Send to the screen'}
              </button>
            </div>
          </>
        )}
        {error && <p className="error">{error}</p>}
      </div>
    </div>
  )
}
