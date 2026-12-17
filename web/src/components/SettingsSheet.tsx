import { useState } from 'react'
import { supabase } from '../lib/supabase'
import type { Screen } from '../lib/types'
import { seenAgo } from '../lib/time'

type Props = { screen: Screen; onClose: () => void; onScreenChange: (s: Screen) => void; now: number }

export function SettingsSheet({ screen, onClose, onScreenChange, now }: Props) {
  const [name, setName] = useState(screen.name)
  const [showKey, setShowKey] = useState(false)
  const [copied, setCopied] = useState(false)
  const [saving, setSaving] = useState(false)
  const [error, setError] = useState<string | null>(null)

  const saveName = async () => {
    const n = name.trim()
    if (!n || n === screen.name) return
    setSaving(true)
    const { error } = await supabase.from('screens').update({ name: n }).eq('id', screen.id)
    setSaving(false)
    if (error) setError(error.message)
    else onScreenChange({ ...screen, name: n })
  }

  const copy = async () => {
    try {
      await navigator.clipboard.writeText(screen.device_key)
      setCopied(true)
      setTimeout(() => setCopied(false), 1500)
    } catch {
      setShowKey(true)
    }
  }

  return (
    <div className="sheet-backdrop" onClick={onClose}>
      <div className="sheet" role="dialog" aria-label="Setări" onClick={(e) => e.stopPropagation()}>
        <div className="sheet-grip" />
        <h2>Setări</h2>

        <label className="field">
          <span>Numele ecranului</span>
          <input
            id="settings-name"
            className="input"
            value={name}
            onChange={(e) => setName(e.target.value)}
            onBlur={saveName}
            disabled={saving}
          />
        </label>

        <div className="field">
          <span>Cheia ecranului</span>
          <p className="muted small">
            Merge în <code>secrete.h</code>, la <code>CHEIE_ECRAN</code>. Nu o pune pe GitHub.
          </p>
          <div className="key-row">
            <code className="key">{showKey ? screen.device_key : '•'.repeat(16)}</code>
            <button className="btn-quiet" onClick={() => setShowKey((v) => !v)}>
              {showKey ? 'Ascunde' : 'Arată'}
            </button>
            <button className="btn-quiet" onClick={copy}>
              {copied ? 'Copiată' : 'Copiază'}
            </button>
          </div>
        </div>

        <p className="muted small">Ultima conectare a ecranului: {seenAgo(screen.last_seen, now)}.</p>
        {error && <p className="error">{error}</p>}

        <div className="sheet-actions">
          <button className="btn-quiet danger" onClick={() => supabase.auth.signOut()}>
            Ieși din cont
          </button>
          <button className="btn" onClick={onClose}>
            Gata
          </button>
        </div>
      </div>
    </div>
  )
}
