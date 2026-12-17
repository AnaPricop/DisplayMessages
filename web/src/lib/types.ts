export type Kind = 'text' | 'drawing' | 'voice' | 'reaction'

export type Stroke = { c: string; w: number; p: number[] }
export type Drawing = { s: Stroke[] }
export type VoicePayload = { url: string; path: string; ms: number }

export type Settings = {
  theme?: ThemeId
  phrases?: string[]
  quiet?: boolean
  quietFrom?: number
  quietTo?: number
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

// Screen colours, same as PALETTES in firmware/screen/config.h
export type ThemeId = 'ink' | 'night' | 'plum' | 'forest' | 'sand' | 'blush'
export type ScreenTheme = { id: ThemeId; name: string; bg: string; card: string; ink: string; accent: string }
export const THEMES: ScreenTheme[] = [
  { id: 'ink', name: 'Ink', bg: '#15151a', card: '#24242c', ink: '#f4f4f6', accent: '#7bd88f' },
  { id: 'night', name: 'Night', bg: '#101b33', card: '#1c2a4a', ink: '#eef2ff', accent: '#8fd0ff' },
  { id: 'plum', name: 'Plum', bg: '#2a1830', card: '#3b2544', ink: '#fbf0ff', accent: '#ffb86b' },
  { id: 'forest', name: 'Forest', bg: '#14302a', card: '#1f443b', ink: '#effaf4', accent: '#f4d35e' },
  { id: 'sand', name: 'Sand', bg: '#f4eee3', card: '#e6dccb', ink: '#2b2620', accent: '#2f6fb0' },
  { id: 'blush', name: 'Blush', bg: '#f8e4e8', card: '#efcfd6', ink: '#45202c', accent: '#b8325b' },
]

export const DEFAULT_PHRASES = ['Miss you', 'Love you', 'Call me?', 'Good night', 'Good morning', "I'm home"]

export function withDefaults(s: Settings | null | undefined): Required<Settings> {
  return {
    theme: THEMES.some((t) => t.id === s?.theme) ? (s?.theme as ThemeId) : 'ink',
    phrases: s?.phrases?.length ? s.phrases : DEFAULT_PHRASES,
    quiet: s?.quiet ?? true,
    quietFrom: s?.quietFrom ?? 23,
    quietTo: s?.quietTo ?? 7,
  }
}

export function isDrawing(p: Message['payload']): p is Drawing {
  return !!p && Array.isArray((p as Drawing).s)
}
export function isVoice(p: Message['payload']): p is VoicePayload {
  return !!p && typeof (p as VoicePayload).url === 'string'
}
