import { useCallback, useEffect, useLayoutEffect, useMemo, useRef, useState } from 'react'
import { supabase } from '../lib/supabase'
import {
  MAX_TEXT,
  MESSAGE_COLS,
  REACTIONS,
  REACTION_LABEL,
  SCREEN_COLS,
  isDrawing,
  isVoice,
  type Drawing,
  type Kind,
  type Message,
  type Screen,
} from '../lib/types'
import { dayLabel, hourMin, isOnline, seenAgo } from '../lib/time'
import { DeviceArt } from './DeviceArt'
import { SettingsSheet } from './SettingsSheet'
import { DrawSheet } from './DrawSheet'
import { VoiceSheet } from './VoiceSheet'
import { DrawingView } from './DrawingView'
import { DrawingModal } from './DrawingModal'
import { Gallery } from './Gallery'
import { VoicePlayer } from './VoicePlayer'
import { ReactionIcon } from './ReactionIcon'

type Props = { screen: Screen; onScreenChange: (s: Screen) => void }
type Tab = 'chat' | 'drawings'

const TEN_YEARS = 60 * 60 * 24 * 365 * 10

function merge(list: Message[], m: Message) {
  const i = list.findIndex((x) => x.id === m.id)
  if (i === -1) return [...list, m].sort((a, b) => a.created_at.localeCompare(b.created_at))
  const copy = list.slice()
  copy[i] = { ...copy[i], ...m, pending: false }
  return copy
}

function describe(m: Message) {
  if (m.kind === 'drawing') return 'a drawing'
  if (m.kind === 'voice') return 'a voice note'
  if (m.kind === 'reaction') return REACTION_LABEL[m.body as keyof typeof REACTION_LABEL]?.toLowerCase() ?? 'a reaction'
  return `“${m.body ?? ''}”`
}

export function Chat({ screen, onScreenChange }: Props) {
  const [messages, setMessages] = useState<Message[]>([])
  const [loaded, setLoaded] = useState(false)
  const [tab, setTab] = useState<Tab>('chat')
  const [text, setText] = useState('')
  const [error, setError] = useState<string | null>(null)
  const [toast, setToast] = useState<string | null>(null)
  const [sheet, setSheet] = useState<'settings' | 'draw' | 'voice' | 'react' | null>(null)
  const [viewing, setViewing] = useState<Message | null>(null)
  const [now, setNow] = useState(Date.now())
  const listRef = useRef<HTMLDivElement>(null)
  const inputRef = useRef<HTMLTextAreaElement>(null)
  const screenRef = useRef(screen)
  screenRef.current = screen

  const load = useCallback(async () => {
    const { data, error } = await supabase
      .from('screen_messages')
      .select(MESSAGE_COLS)
      .eq('screen_id', screen.id)
      .order('created_at', { ascending: false })
      .limit(150)
    if (error) setError(error.message)
    else {
      setMessages((old) => {
        const pending = old.filter((m) => m.pending)
        return [...(data as Message[]).reverse(), ...pending]
      })
      setLoaded(true)
    }
  }, [screen.id])

  // something new from the screen: a toast, a buzz, and an alert if the app is in the background
  const announce = useCallback((m: Message) => {
    const what = `The screen sent ${describe(m)}`
    setToast(what)
    setTimeout(() => setToast((t) => (t === what ? null : t)), 4000)
    navigator.vibrate?.(60)
    try {
      if (document.hidden && typeof Notification !== 'undefined' && Notification.permission === 'granted') {
        new Notification(screenRef.current.name, { body: what, icon: '/icon.svg' })
      }
    } catch {
      /* some browsers only allow alerts from a service worker */
    }
  }, [])

  // load + realtime + a backup refresh every 15 s
  useEffect(() => {
    load()
    const ch = supabase
      .channel(`screen-${screen.id}`)
      .on(
        'postgres_changes',
        { event: '*', schema: 'public', table: 'screen_messages', filter: `screen_id=eq.${screen.id}` },
        (p) => {
          if (p.eventType === 'DELETE') {
            setMessages((l) => l.filter((m) => m.id !== (p.old as Message).id))
            return
          }
          const m = p.new as Message
          if (p.eventType === 'INSERT' && m.direction === 'from_screen') announce(m)
          setMessages((l) => merge(l, m))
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
      const { data } = await supabase.from('screens').select(SCREEN_COLS).eq('id', screen.id).single()
      if (data) onScreenChange(data as Screen)
    }, 15_000)
    const tick = setInterval(() => setNow(Date.now()), 5_000)
    return () => {
      supabase.removeChannel(ch)
      clearInterval(refresh)
      clearInterval(tick)
    }
  }, [screen.id, load, onScreenChange, announce])

  // messages from the screen count as seen once they are on your phone screen
  useEffect(() => {
    if (tab !== 'chat' || document.hidden) return
    const ids = messages.filter((m) => m.direction === 'from_screen' && !m.read_at).map((m) => m.id)
    if (!ids.length) return
    supabase
      .from('screen_messages')
      .update({ read_at: new Date().toISOString() })
      .in('id', ids)
      .then(() => undefined)
  }, [messages, tab])

  useLayoutEffect(() => {
    const el = listRef.current
    if (el) el.scrollTop = el.scrollHeight
  }, [messages.length, tab])

  const unread = useMemo(() => messages.filter((m) => m.direction === 'to_screen' && !m.read_at && !m.pending), [messages])
  const online = isOnline(screen.last_seen, now)
  const lastMine = useMemo(() => [...messages].reverse().find((m) => m.direction === 'to_screen'), [messages])

  // one way to send any kind of message, shown at once and confirmed by the database
  const insert = async (kind: Kind, body: string | null, payload: Message['payload']) => {
    setError(null)
    const tempId = -Date.now()
    const temp: Message = {
      id: tempId,
      screen_id: screen.id,
      direction: 'to_screen',
      kind,
      body,
      payload,
      created_at: new Date().toISOString(),
      delivered_at: null,
      read_at: null,
      pending: true,
    }
    setMessages((l) => [...l, temp])
    setTab('chat')
    const { data, error } = await supabase
      .from('screen_messages')
      .insert({ screen_id: screen.id, direction: 'to_screen', kind, body, payload })
      .select(MESSAGE_COLS)
      .single()
    if (error) {
      setMessages((l) => l.filter((m) => m.id !== tempId))
      setError(`Not sent: ${error.message}`)
      return false
    }
    setMessages((l) => merge(l.filter((m) => m.id !== tempId), data as Message))
    return true
  }

  const sendText = async () => {
    const body = text.trim()
    if (!body) return
    if (body.length > MAX_TEXT) {
      setError(`This message has ${body.length} characters; the limit is ${MAX_TEXT}.`)
      return
    }
    setText('')
    inputRef.current?.focus()
    if (!(await insert('text', body, null))) setText(body)
  }

  const sendDrawing = (d: Drawing) => insert('drawing', null, d)

  const sendVoice = async (wav: Blob, ms: number): Promise<string | null> => {
    const path = `${screen.id}/${crypto.randomUUID()}.wav`
    const up = await supabase.storage.from('voice').upload(path, wav, { contentType: 'audio/wav' })
    if (up.error) {
      const msg = up.error.message
      return /bucket not found/i.test(msg)
        ? 'The voice storage is missing. Run supabase/schema.sql again in Supabase, then retry.'
        : `Upload failed: ${msg}`
    }
    // a long-lived private link: the screen downloads the sound from it
    const signed = await supabase.storage.from('voice').createSignedUrl(path, TEN_YEARS)
    if (signed.error || !signed.data) return `Could not create the link: ${signed.error?.message ?? 'unknown error'}`
    const ok = await insert('voice', null, { url: signed.data.signedUrl, path, ms })
    return ok ? null : 'The voice note was uploaded but the message was not saved. Try again.'
  }

  const sendReaction = (id: string) => {
    setSheet(null)
    insert('reaction', id, null)
  }

  const onKey = (e: React.KeyboardEvent<HTMLTextAreaElement>) => {
    const desktop = window.matchMedia('(pointer: fine)').matches
    if (desktop && e.key === 'Enter' && !e.shiftKey) {
      e.preventDefault()
      sendText()
    }
  }

  useLayoutEffect(() => {
    const el = inputRef.current
    if (!el) return
    el.style.height = 'auto'
    el.style.height = Math.min(el.scrollHeight, 160) + 'px'
  }, [text])

  const preview = unread[0] ? (unread[0].kind === 'text' ? unread[0].body : `New ${unread[0].kind}`) : null

  return (
    <div className="chat">
      <header className="chat-head">
        <DeviceArt className="head-art" unread={unread.length > 0} online={online} preview={preview} />
        <div className="head-info">
          <h1>{screen.name}</h1>
          <p className="muted small">
            <span className={`dot ${online ? 'on' : ''}`} />
            {online ? 'on now' : `seen ${seenAgo(screen.last_seen, now)}`}
            {unread.length > 0 && ` · ${unread.length} unread`}
          </p>
        </div>
        <button className="icon-btn" aria-label="Settings" onClick={() => setSheet('settings')}>
          <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" strokeWidth="1.8">
            <circle cx="12" cy="12" r="3" />
            <path d="M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z" />
          </svg>
        </button>
      </header>

      <nav className="tabs" role="tablist">
        <button role="tab" aria-selected={tab === 'chat'} className={tab === 'chat' ? 'on' : ''} onClick={() => setTab('chat')}>
          Messages
        </button>
        <button
          role="tab"
          aria-selected={tab === 'drawings'}
          className={tab === 'drawings' ? 'on' : ''}
          onClick={() => setTab('drawings')}
        >
          Drawings
        </button>
      </nav>

      {tab === 'drawings' ? (
        <div className="messages">
          <Gallery screenId={screen.id} refreshKey={messages.length} onOpen={setViewing} onDraw={() => setSheet('draw')} />
        </div>
      ) : (
        <div className="messages" ref={listRef}>
          {loaded && messages.length === 0 && (
            <div className="empty">
              <p>Send the first message.</p>
              <p className="muted small">The screen chimes and the green light blinks until someone reads it.</p>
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
                  <MessageBubble m={m} mine={mine} onOpen={() => setViewing(m)} />
                </div>
                {mine && m.id === lastMine?.id && <p className="status">{statusText(m)}</p>}
              </div>
            )
          })}
        </div>
      )}

      <form
        className="composer"
        onSubmit={(e) => {
          e.preventDefault()
          sendText()
        }}
      >
        {error && <p className="error composer-error">{error}</p>}
        <div className="composer-row">
          <div className="tools">
            <button type="button" className="tool" aria-label="Draw" onClick={() => setSheet('draw')}>
              <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
                <path d="M4 20l4-1 11-11a2.1 2.1 0 0 0-3-3L5 16z" />
                <path d="M14 7l3 3" />
              </svg>
            </button>
            <button type="button" className="tool" aria-label="Voice note" onClick={() => setSheet('voice')}>
              <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round">
                <rect x="9" y="3" width="6" height="11" rx="3" />
                <path d="M5 11a7 7 0 0 0 14 0M12 18v3" />
              </svg>
            </button>
            <button type="button" className="tool" aria-label="Send a reaction" onClick={() => setSheet(sheet === 'react' ? null : 'react')}>
              <svg viewBox="0 0 24 24" width="22" height="22" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinejoin="round">
                <path d="M12 20s-7-4.4-7-10a4 4 0 0 1 7-2.6A4 4 0 0 1 19 10c0 5.6-7 10-7 10z" />
              </svg>
            </button>
          </div>
          <textarea
            id="message-text"
            ref={inputRef}
            className="composer-input"
            rows={1}
            placeholder="Write on the screen…"
            value={text}
            maxLength={MAX_TEXT + 200}
            onChange={(e) => (setText(e.target.value), setError(null))}
            onKeyDown={onKey}
          />
          <button className="send" aria-label="Send" disabled={!text.trim()}>
            <svg viewBox="0 0 24 24" width="22" height="22" fill="currentColor">
              <path d="M3.4 20.4 21 12 3.4 3.6 3.4 10l12.6 2-12.6 2z" />
            </svg>
          </button>
        </div>
        {sheet === 'react' && (
          <div className="reactions" role="menu" aria-label="Reactions">
            {REACTIONS.map((r) => (
              <button key={r} type="button" role="menuitem" className="reaction" onClick={() => sendReaction(r)}>
                <ReactionIcon id={r} size={36} />
                <span>{REACTION_LABEL[r]}</span>
              </button>
            ))}
          </div>
        )}
        {text.length > MAX_TEXT - 200 && (
          <p className={`counter ${text.length > MAX_TEXT ? 'over' : ''}`}>
            {text.length} / {MAX_TEXT}
          </p>
        )}
      </form>

      {toast && (
        <div className="toast" role="status">
          {toast}
        </div>
      )}

      {sheet === 'settings' && (
        <SettingsSheet screen={screen} onClose={() => setSheet(null)} onScreenChange={onScreenChange} now={now} />
      )}
      {sheet === 'draw' && <DrawSheet onClose={() => setSheet(null)} onSend={sendDrawing} />}
      {sheet === 'voice' && <VoiceSheet onClose={() => setSheet(null)} onSend={sendVoice} />}
      {viewing && (
        <DrawingModal
          message={viewing}
          onClose={() => setViewing(null)}
          onDrawBack={() => {
            setViewing(null)
            setSheet('draw')
          }}
        />
      )}
    </div>
  )
}

function MessageBubble({ m, mine, onOpen }: { m: Message; mine: boolean; onOpen: () => void }) {
  const meta = (
    <span className="meta">
      {!mine && <span className="from">screen · </span>}
      {hourMin(m.created_at)}
      {mine && <Ticks m={m} />}
    </span>
  )
  if (m.kind === 'reaction') {
    return (
      <div className={`bubble bare ${m.pending ? 'pending' : ''}`}>
        <ReactionIcon id={m.body ?? ''} size={64} />
        {meta}
      </div>
    )
  }
  if (m.kind === 'drawing' && isDrawing(m.payload)) {
    return (
      <button className={`bubble media ${m.pending ? 'pending' : ''}`} onClick={onOpen} aria-label="Open drawing">
        <DrawingView drawing={m.payload} className="bubble-drawing" />
        {meta}
      </button>
    )
  }
  if (m.kind === 'voice' && isVoice(m.payload)) {
    return (
      <div className={`bubble ${m.pending ? 'pending' : ''}`}>
        <VoicePlayer voice={m.payload} />
        {meta}
      </div>
    )
  }
  return (
    <div className={`bubble ${m.pending ? 'pending' : ''}`}>
      <p>{m.body}</p>
      {meta}
    </div>
  )
}

function statusText(m: Message) {
  if (m.pending) return 'Sending…'
  if (m.read_at) return `Seen at ${hourMin(m.read_at)}`
  if (m.delivered_at) return 'On the screen'
  return 'Sent, waiting for the screen'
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
