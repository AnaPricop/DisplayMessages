export type Kind = 'text' | 'drawing' | 'voice' | 'reaction'

export type Stroke = { c: string; w: number; p: number[] }
export type Drawing = { s: Stroke[] }
export type VoicePayload = { url: string; path: string; ms: number }

export type Settings = {
  wallpaper?: WallpaperId
  phrases?: string[]
  quiet?: boolean
  quietFrom?: number
  quietTo?: number
  volume?: number
}

export type Screen = {
  id: string
  name: string
  device_key: string
  last_seen: string | null
  settings: Settings | null
}

export type Message = {
  id: number
  screen_id: string
  direction: 'to_screen' | 'from_screen'
  kind: Kind
  body: string | null
  payload: Drawing | VoicePayload | null
  created_at: string
  delivered_at: string | null
  read_at: string | null
  /** local only: still being sent */
  pending?: boolean
}

export const MAX_TEXT = 1000
export const SCREEN_COLS = 'id, name, device_key, last_seen, settings'
export const MESSAGE_COLS = 'id, screen_id, direction, kind, body, payload, created_at, delivered_at, read_at'

/* ---------- shared with the firmware (firmware/screen/screen.ino) ---------- */

// Drawing space is the screen itself: 320 x 240
export const CANVAS_W = 320
export const CANVAS_H = 240
export const DRAW_BG = '#16161a'
export const PEN_COLORS = ['#ffffff', '#ff4d4d', '#ffa62b', '#ffe14d', '#3ddc84', '#4da3ff', '#9b7bff', '#ff7ac8']
export const PEN_WIDTHS = [2, 4, 7, 12]
export const MAX_POINTS = 4000

export const REACTIONS = ['heart', 'hug', 'smile', 'star', 'sun', 'moon'] as const
export type ReactionId = (typeof REACTIONS)[number]
export const REACTION_LABEL: Record<ReactionId, string> = {
  heart: 'Heart',
  hug: 'Hug',
  smile: 'Smile',
  star: 'Star',
  sun: 'Good morning',
  moon: 'Good night',
}

export type WallpaperId = 'dusk' | 'night' | 'sea' | 'mint' | 'paper' | 'rose'
export type Wallpaper = { id: WallpaperId; name: string; top: string; bottom: string; ink: string; accent: string }
export const WALLPAPERS: Wallpaper[] = [
  { id: 'dusk', name: 'Dusk', top: '#2b1d4a', bottom: '#e0795a', ink: '#ffffff', accent: '#ffd28a' },
  { id: 'night', name: 'Night', top: '#0b1026', bottom: '#24346b', ink: '#eef1ff', accent: '#8fd0ff' },
  { id: 'sea', name: 'Sea', top: '#0d3b4f', bottom: '#2a9d8f', ink: '#f1faee', accent: '#e9f5db' },
  { id: 'mint', name: 'Mint', top: '#e3f6e8', bottom: '#95d5b2', ink: '#1b4332', accent: '#2d6a4f' },
  { id: 'paper', name: 'Paper', top: '#fbf7ef', bottom: '#eadfcb', ink: '#2b2620', accent: '#3a6ea5' },
  { id: 'rose', name: 'Rose', top: '#ffe3ea', bottom: '#f4a3b8', ink: '#4a1d2c', accent: '#b8325b' },
]

export const DEFAULT_PHRASES = ['Miss you', 'Love you', 'Call me?', 'Good night', 'Good morning', "I'm home"]

export function withDefaults(s: Settings | null | undefined): Required<Settings> {
  return {
    wallpaper: s?.wallpaper ?? 'dusk',
    phrases: s?.phrases?.length ? s.phrases : DEFAULT_PHRASES,
    quiet: s?.quiet ?? true,
    quietFrom: s?.quietFrom ?? 23,
    quietTo: s?.quietTo ?? 7,
    volume: s?.volume ?? 40,
  }
}

export function isDrawing(p: Message['payload']): p is Drawing {
  return !!p && Array.isArray((p as Drawing).s)
}
export function isVoice(p: Message['payload']): p is VoicePayload {
  return !!p && typeof (p as VoicePayload).url === 'string'
}
