// Turns a phone recording (webm / mp4) into the WAV the screen can play:
// 16 kHz, mono, 16-bit. About 32 KB per second.
export const VOICE_RATE = 16000
export const MAX_VOICE_SECONDS = 60

type WindowWithWebkit = Window & { webkitAudioContext?: typeof AudioContext }

export async function toScreenWav(recording: Blob): Promise<{ wav: Blob; ms: number }> {
  const Ctx = window.AudioContext ?? (window as WindowWithWebkit).webkitAudioContext
  if (!Ctx) throw new Error('This browser cannot process audio.')
  const ctx = new Ctx()
  let decoded: AudioBuffer
  try {
    const bytes = await recording.arrayBuffer()
    decoded = await new Promise<AudioBuffer>((resolve, reject) => {
      // callback form works on older Safari too
      ctx.decodeAudioData(bytes, resolve, reject)
    })
  } finally {
    ctx.close?.()
  }

  const seconds = Math.min(decoded.duration, MAX_VOICE_SECONDS)
  const length = Math.max(1, Math.ceil(seconds * VOICE_RATE))
  const offline = new OfflineAudioContext(1, length, VOICE_RATE)
  const src = offline.createBufferSource()
  src.buffer = decoded
  src.connect(offline.destination)
  src.start()
  const rendered = await offline.startRendering()
  const samples = rendered.getChannelData(0)

  // the speaker is small: bring the loudest moment close to full volume
  let peak = 0
  for (let i = 0; i < samples.length; i++) peak = Math.max(peak, Math.abs(samples[i]))
  const gain = peak > 0.01 ? Math.min(0.92 / peak, 8) : 1

  const buf = new ArrayBuffer(44 + samples.length * 2)
  const v = new DataView(buf)
  const text = (off: number, s: string) => [...s].forEach((ch, i) => v.setUint8(off + i, ch.charCodeAt(0)))
  text(0, 'RIFF')
  v.setUint32(4, 36 + samples.length * 2, true)
  text(8, 'WAVE')
  text(12, 'fmt ')
  v.setUint32(16, 16, true)
  v.setUint16(20, 1, true) // PCM
  v.setUint16(22, 1, true) // mono
  v.setUint32(24, VOICE_RATE, true)
  v.setUint32(28, VOICE_RATE * 2, true)
  v.setUint16(32, 2, true)
  v.setUint16(34, 16, true)
  text(36, 'data')
  v.setUint32(40, samples.length * 2, true)
  for (let i = 0; i < samples.length; i++) {
    const s = Math.max(-1, Math.min(1, samples[i] * gain))
    v.setInt16(44 + i * 2, s < 0 ? s * 0x8000 : s * 0x7fff, true)
  }
  return { wav: new Blob([buf], { type: 'audio/wav' }), ms: Math.round(seconds * 1000) }
}

export function pickRecorderType() {
  if (typeof MediaRecorder === 'undefined') return null
  for (const t of ['audio/webm;codecs=opus', 'audio/mp4', 'audio/webm', 'audio/ogg']) {
    if (MediaRecorder.isTypeSupported?.(t)) return t
  }
  return ''
}
