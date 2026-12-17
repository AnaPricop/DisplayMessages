import { useState } from 'react'
import { supabase } from '../lib/supabase'
import { WALLPAPERS, withDefaults, type Screen, type Settings } from '../lib/types'
import { seenAgo } from '../lib/time'

type Props = { screen: Screen; onClose: () => void; onScreenChange: (s: Screen) => void; now: number }

const HOURS = Array.from({ length: 24 }, (_, h) => h)
const hh = (h: number) => `${String(h).padStart(2, '0')}:00`

export function SettingsSheet({ screen, onClose, onScreenChange, now }: Props) {
  const [name, setName] = useState(screen.name)
  const [settings, setSettings] = useState(() => withDefaults(screen.settings))
  const [showKey, setShowKey] = useState(false)
  const [copied, setCopied] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const [notify, setNotify] = useState(() =>
    typeof Notification === 'undefined' ? 'unsupported' : Notification.permission,
  )

  const save = async (patch: Partial<Settings>) => {
    const next = { ...settings, ...patch }
    setSettings(next)
    setError(null)
    const { error } = await supabase.from('screens').update({ settings: next }).eq('id', screen.id)
    if (error) setError(error.message)
    else onScreenChange({ ...screen, settings: next })
  }

  const saveName = async () => {
    const n = name.trim()
    if (!n || n === screen.name) return
    const { error } = await supabase.from('screens').update({ name: n }).eq('id', screen.id)
    if (error) setError(error.message)
    else onScreenChange({ ...screen, name: n })
  }

  const setPhrase = (i: number, v: string) => {
    const phrases = settings.phrases.slice()
    phrases[i] = v
    setSettings({ ...settings, phrases })
  }
  const savePhrases = () => save({ phrases: settings.phrases.map((p) => p.trim()).filter(Boolean).slice(0, 6) })

  const copy = async () => {
    try {
      await navigator.clipboard.writeText(screen.device_key)
      setCopied(true)
      setTimeout(() => setCopied(false), 1500)
    } catch {
      setShowKey(true)
    }
  }

  const askNotify = async () => {
    try {
      setNotify(await Notification.requestPermission())
    } catch {
      setNotify('unsupported')
    }
  }

  const phrases = [...settings.phrases, '', '', '', '', '', ''].slice(0, 6)

  return (
    <div className="sheet-backdrop" onClick={onClose}>
      <div className="sheet settings" role="dialog" aria-label="Settings" onClick={(e) => e.stopPropagation()}>
        <div className="sheet-grip" />
        <h2>Settings</h2>

        <label className="field">
          <span>Screen name</span>
          <input id="settings-name" className="input" value={name} onChange={(e) => setName(e.target.value)} onBlur={saveName} />
        </label>

        <div className="field">
          <span>Wallpaper</span>
          <div className="wallpapers" role="radiogroup" aria-label="Wallpaper">
            {WALLPAPERS.map((w) => (
              <button
                key={w.id}
                role="radio"
                aria-checked={settings.wallpaper === w.id}
                className={`wallpaper ${settings.wallpaper === w.id ? 'on' : ''}`}
                style={{ background: `linear-gradient(${w.top}, ${w.bottom})`, color: w.ink }}
                onClick={() => save({ wallpaper: w.id })}
              >
                <b>12:30</b>
                <small>{w.name}</small>
              </button>
            ))}
          </div>
        </div>

        <div className="field">
          <span>Quick phrases on the screen</span>
          <p className="muted small">The screen can send these back to you with one tap.</p>
          <div className="phrases">
            {phrases.map((p, i) => (
              <input
                key={i}
                id={`phrase-${i}`}
                className="input"
                value={p}
                maxLength={40}
                placeholder="Empty"
                onChange={(e) => setPhrase(i, e.target.value)}
                onBlur={savePhrases}
              />
            ))}
          </div>
        </div>

        <div className="field">
          <span>Volume on the screen: {settings.volume}%</span>
          <input
            id="settings-volume"
            type="range"
            min={0}
            max={100}
            step={5}
            value={settings.volume}
            onChange={(e) => setSettings({ ...settings, volume: Number(e.target.value) })}
            onPointerUp={() => save({ volume: settings.volume })}
            onKeyUp={() => save({ volume: settings.volume })}
          />
        </div>

        <div className="field">
          <label className="switch-row">
            <input type="checkbox" checked={settings.quiet} onChange={(e) => save({ quiet: e.target.checked })} />
            <span>Quiet hours: no sounds and a dimmer screen</span>
          </label>
          {settings.quiet && (
            <div className="hours">
              <select className="input" value={settings.quietFrom} onChange={(e) => save({ quietFrom: Number(e.target.value) })}>
                {HOURS.map((h) => (
                  <option key={h} value={h}>
                    {hh(h)}
                  </option>
                ))}
              </select>
              <span className="muted">to</span>
              <select className="input" value={settings.quietTo} onChange={(e) => save({ quietTo: Number(e.target.value) })}>
                {HOURS.map((h) => (
                  <option key={h} value={h}>
                    {hh(h)}
                  </option>
                ))}
              </select>
            </div>
          )}
        </div>

        <div className="field">
          <span>Alerts on this phone</span>
          {notify === 'granted' && <p className="muted small">On. You get an alert when the screen sends something while the app is open.</p>}
          {notify === 'default' && (
            <button className="btn-quiet left" onClick={askNotify}>
              Turn on alerts
            </button>
          )}
          {notify === 'denied' && <p className="muted small">Blocked in the browser settings for this site.</p>}
          {notify === 'unsupported' && (
            <p className="muted small">Add the app to your Home Screen to get alerts on iPhone.</p>
          )}
        </div>

        <div className="field">
          <span>Device key</span>
          <p className="muted small">
            Goes in <code>secrets.h</code> as <code>DEVICE_KEY</code>. Never put it on GitHub.
          </p>
          <div className="key-row">
            <code className="key">{showKey ? screen.device_key : '•'.repeat(16)}</code>
            <button className="btn-quiet" onClick={() => setShowKey((v) => !v)}>
              {showKey ? 'Hide' : 'Show'}
            </button>
            <button className="btn-quiet" onClick={copy}>
              {copied ? 'Copied' : 'Copy'}
            </button>
          </div>
        </div>

        <p className="muted small">Screen last connected {seenAgo(screen.last_seen, now)}.</p>
        {error && <p className="error">{error}</p>}

        <div className="sheet-actions">
          <button className="btn-quiet danger" onClick={() => supabase.auth.signOut()}>
            Sign out
          </button>
          <button className="btn" onClick={onClose}>
            Done
          </button>
        </div>
      </div>
    </div>
  )
}
