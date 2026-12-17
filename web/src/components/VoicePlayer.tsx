import { useEffect, useRef, useState } from 'react'
import { duration } from '../lib/time'
import type { VoicePayload } from '../lib/types'

export function VoicePlayer({ voice }: { voice: VoicePayload }) {
  const audio = useRef<HTMLAudioElement>(null)
  const [playing, setPlaying] = useState(false)
  const [pos, setPos] = useState(0)
  const [failed, setFailed] = useState(false)

  useEffect(() => {
    const a = audio.current
    if (!a) return
    const time = () => setPos(a.currentTime * 1000)
    const end = () => (setPlaying(false), setPos(0))
    a.addEventListener('timeupdate', time)
    a.addEventListener('ended', end)
    return () => {
      a.removeEventListener('timeupdate', time)
      a.removeEventListener('ended', end)
    }
  }, [])

  const toggle = async () => {
    const a = audio.current
    if (!a) return
    if (playing) {
      a.pause()
      setPlaying(false)
      return
    }
    try {
      await a.play()
      setPlaying(true)
    } catch {
      setFailed(true)
    }
  }

  const progress = voice.ms ? Math.min(1, pos / voice.ms) : 0
  return (
    <div className="voice">
      <audio ref={audio} src={voice.url} preload="none" onError={() => setFailed(true)} />
      <button className="voice-btn" onClick={toggle} aria-label={playing ? 'Pause' : 'Play'}>
        {playing ? (
          <svg viewBox="0 0 24 24" width="18" height="18" fill="currentColor">
            <rect x="6" y="5" width="4" height="14" rx="1" />
            <rect x="14" y="5" width="4" height="14" rx="1" />
          </svg>
        ) : (
          <svg viewBox="0 0 24 24" width="18" height="18" fill="currentColor">
            <path d="M7 4.5v15l13-7.5z" />
          </svg>
        )}
      </button>
      <div className="voice-track">
        <span style={{ width: `${progress * 100}%` }} />
      </div>
      <span className="voice-time">{failed ? 'unavailable' : duration(playing ? pos : voice.ms)}</span>
    </div>
  )
}
