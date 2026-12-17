import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react'
import { supabase } from '../lib/supabase'
import { MAX_TEXT, type Message, type Screen } from '../lib/types'
import { dayLabel, hourMin, isOnline, seenAgo } from '../lib/time'
import { DeviceArt } from './DeviceArt'
import { SettingsSheet } from './SettingsSheet'

type Props = { screen: Screen; onScreenChange: (s: Screen) => void }

const COLS = 'id, screen_id, direction, kind, body, created_at, delivered_at, read_at'

function merge(list: Message[], m: Message) {
  const i = list.findIndex((x) => x.id === m.id)
  if (i === -1) return [...list, m].sort((a, b) => a.created_at.localeCompare(b.created_at))
  const copy = list.slice()
  copy[i] = { ...copy[i], ...m, pending: false }
  return copy
}

export function Chat({ screen, onScreenChange }: Props) {
  const [messages, setMessages] = useState<Message[]>([])
  const [loaded, setLoaded] = useState(false)
  const [text, setText] = useState('')
  const [error, setError] = useState<string | null>(null)
  const [showSettings, setShowSettings] = useState(false)
  const [now, setNow] = useState(Date.now())
  const listRef = useRef<HTMLDivElement>(null)
  const inputRef = useRef<HTMLTextAreaElement>(null)
  const screenRef = useRef(screen)
  screenRef.current = screen

  const load = useCallback(async () => {
    const { data, error } = await supabase
      .from('screen_messages')
      .select(COLS)
      .eq('screen_id', screen.id)
      .order('created_at', { ascending: false })
      .limit(200)
    if (error) setError(error.message)
    else {
      setMessages((old) => {
        const pending = old.filter((m) => m.pending)
        return [...(data as Message[]).reverse(), ...pending]
      })
      setLoaded(true)
    }
  }, [screen.id])

  // incarcare + realtime + reimprospatare de rezerva la 15 s
  useEffect(() => {
    load()
    const ch = supabase
      .channel(`screen-${screen.id}`)
      .on(
        'postgres_changes',
        { event: '*', schema: 'public', table: 'screen_messages', filter: `screen_id=eq.${screen.id}` },
        (p) => {
          if (p.eventType === 'DELETE') setMessages((l) => l.filter((m) => m.id !== (p.old as Message).id))
          else setMessages((l) => merge(l, p.new as Message))
        },
      )
      .on(
        'postgres_changes',
        { event: 'UPDATE', schema: 'public', table: 'screens', filter: `id=eq.${screen.id}` },
        (p) => onScreenChange({ ...screenRef.current, ...(p.new as Partial<Screen>) }),
      )
      .subscribe()
    const refresh = setInterval(async () => {
      load()
      const { data } = await supabase.from('screens').select('id, name, device_key, last_seen').eq('id', screen.id).single()
      if (data) onScreenChange(data as Screen)
    }, 15_000)
    const tick = setInterval(() => setNow(Date.now()), 5_000)
    return () => {
      supabase.removeChannel(ch)
      clearInterval(refresh)
      clearInterval(tick)
    }
  }, [screen.id, load, onScreenChange])

  // derulare jos la mesaje noi
  useLayoutEffect(() => {
    const el = listRef.current
    if (el) el.scrollTop = el.scrollHeight
  }, [messages.length])

  const unread = useMemo(
    () => messages.filter((m) => m.direction === 'to_screen' && !m.read_at && !m.pending),
    [messages],
  )
  const online = isOnline(screen.last_seen, now)
  const lastMine = useMemo(() => [...messages].reverse().find((m) => m.direction === 'to_screen'), [messages])

  const send = async () => {
    const body = text.trim()
    if (!body) return
    if (body.length > MAX_TEXT) {
      setError(`Mesajul are ${body.length} caractere; încap cel mult ${MAX_TEXT}.`)
      return
    }
    setError(null)
    const tempId = -Date.now()
    const temp: Message = {
      id: tempId,
      screen_id: screen.id,
      direction: 'to_screen',
      kind: 'text',
      body,
      created_at: new Date().toISOString(),
      delivered_at: null,
      read_at: null,
      pending: true,
    }
    setMessages((l) => [...l, temp])
    setText('')
    inputRef.current?.focus()
    const { data, error } = await supabase
      .from('screen_messages')
      .insert({ screen_id: screen.id, direction: 'to_screen', kind: 'text', body })
      .select(COLS)
      .single()
    if (error) {
      setMessages((l) => l.filter((m) => m.id !== tempId))
      setText(body)
      setError(`Nu s-a trimis: ${error.message}`)
      return
    }
    setMessages((l) => {
      const without = l.filter((m) => m.id !== tempId)
      return merge(without, data as Message)
    })
  }

  const onKey = (e: React.KeyboardEvent<HTMLTextAreaElement>) => {
    const desktop = window.matchMedia('(pointer: fine)').matches
    if (desktop && e.key === 'Enter' && !e.shiftKey) {
      e.preventDefault()
      send()
    }
  }

  // inaltimea casutei creste cu textul
  useLayoutEffect(() => {
    const el = inputRef.current
    if (!el) return
    el.style.height = 'auto'
    el.style.height = Math.min(el.scrollHeight, 160) + 'px'
  }, [text])

  return (
    <div className="chat">
      <header className="chat-head">
        <DeviceArt
          className="head-art"
          unread={unread.length > 0}
          online={online}
          preview={unread[0]?.body ?? null}
        />
        <div className="head-info">
          <h1>{screen.name}</h1>
          <p className="muted small">
            <span className={`dot ${online ? 'on' : ''}`} />
            {online ? 'pornit acum' : `văzut ${seenAgo(screen.last_seen, now)}`}
            {unread.length > 0 && ` · ${unread.length} ${unread.length === 1 ? 'mesaj necitit' : 'mesaje necitite'}`}
          </p>
        </div>
        <button className="icon-btn" aria-label="Setări" onClick={() => setShowSettings(true)}>
          <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" strokeWidth="1.8">
            <circle cx="12" cy="12" r="3" />
            <path d="M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z" />
          </svg>
        </button>
      </header>

      <div className="messages" ref={listRef}>
        {loaded && messages.length === 0 && (
          <div className="empty">
            <p>Scrie primul mesaj.</p>
            <p className="muted small">Ecranul sună, iar LED-ul verde clipește până îl citește cineva.</p>
          </div>
        )}
        {messages.map((m, i) => {
          const prev = messages[i - 1]
          const newDay = !prev || dayLabel(prev.created_at) !== dayLabel(m.created_at)
          const mine = m.direction === 'to_screen'
          return (
            <div key={m.id}>
              {newDay && <div className="day">{dayLabel(m.created_at)}</div>}
              <div className={`bubble-row ${mine ? 'mine' : 'theirs'}`}>
                <div className={`bubble ${m.pending ? 'pending' : ''}`}>
                  <p>{m.body}</p>
                  <span className="meta">
                    {hourMin(m.created_at)}
                    {mine && <Ticks m={m} />}
                  </span>
                </div>
              </div>
              {mine && m.id === lastMine?.id && <p className="status">{statusText(m)}</p>}
            </div>
          )
        })}
      </div>

      <form
        className="composer"
        onSubmit={(e) => {
          e.preventDefault()
          send()
        }}
      >
        {error && <p className="error composer-error">{error}</p>}
        <div className="composer-row">
          <textarea
            id="message-text"
            ref={inputRef}
            className="composer-input"
            rows={1}
            placeholder="Scrie pe ecran…"
            value={text}
            maxLength={MAX_TEXT + 200}
            onChange={(e) => (setText(e.target.value), setError(null))}
            onKeyDown={onKey}
          />
          <button className="send" aria-label="Trimite" disabled={!text.trim()}>
            <svg viewBox="0 0 24 24" width="22" height="22" fill="currentColor">
              <path d="M3.4 20.4 21 12 3.4 3.6 3.4 10l12.6 2-12.6 2z" />
            </svg>
          </button>
        </div>
        {text.length > MAX_TEXT - 200 && (
          <p className={`counter ${text.length > MAX_TEXT ? 'over' : ''}`}>
            {text.length} / {MAX_TEXT}
          </p>
        )}
      </form>

      {showSettings && (
        <SettingsSheet screen={screen} onClose={() => setShowSettings(false)} onScreenChange={onScreenChange} now={now} />
      )}
    </div>
  )
}

function statusText(m: Message) {
  if (m.pending) return 'Se trimite…'
  if (m.read_at) return `Văzut la ${hourMin(m.read_at)}`
  if (m.delivered_at) return 'A ajuns pe ecran'
  return 'Trimis, așteaptă ecranul'
}

function Ticks({ m }: { m: Message }) {
  if (m.pending) return <span className="ticks">·</span>
  const two = !!m.delivered_at || !!m.read_at
  return (
    <span className={`ticks ${m.read_at ? 'seen' : ''}`} aria-label={statusText(m)}>
      <svg viewBox="0 0 18 12" width="16" height="11" fill="none" stroke="currentColor" strokeWidth="1.8">
        <path d="M1 6.5 4.5 10 11 2.5" />
        {two && <path d="M7 9.2 7.8 10 14.3 2.5" />}
      </svg>
    </span>
  )
}
