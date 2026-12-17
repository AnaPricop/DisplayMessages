export type Screen = {
  id: string
  name: string
  device_key: string
  last_seen: string | null
}

export type Message = {
  id: number
  screen_id: string
  direction: 'to_screen' | 'from_screen'
  kind: 'text' | 'drawing' | 'voice' | 'reaction'
  body: string | null
  created_at: string
  delivered_at: string | null
  read_at: string | null
  /** doar local: mesaj in curs de trimitere */
  pending?: boolean
}

export const MAX_TEXT = 1000
