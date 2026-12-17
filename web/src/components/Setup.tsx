import { useState } from 'react'
import { supabase } from '../lib/supabase'
import type { Screen } from '../lib/types'
import { DeviceArt } from './DeviceArt'

export function Setup({ onCreated }: { onCreated: (s: Screen) => void }) {
  const [name, setName] = useState('Ecranul')
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)

  const create = async () => {
    setBusy(true)
    setError(null)
    const { data, error } = await supabase
      .from('screens')
      .insert({ name: name.trim() || 'Ecranul' })
      .select('id, name, device_key, last_seen')
      .single()
    setBusy(false)
    if (error) setError(error.message)
    else onCreated(data as Screen)
  }

  return (
    <main className="center-page">
      <DeviceArt className="login-art" preview="Salut!" />
      <h1>Adaugă ecranul</h1>
      <p className="muted">
        Îi dăm un nume și o cheie. Cheia o pui în <code>secrete.h</code> pe placă, ca ecranul să-și găsească mesajele.
      </p>
      <div className="form">
        <label className="field">
          <span>Numele ecranului</span>
          <input id="screen-name" className="input" value={name} onChange={(e) => setName(e.target.value)} />
        </label>
        {error && <p className="error">{error}</p>}
        <button className="btn" disabled={busy} onClick={create}>
          {busy ? 'Se creează…' : 'Creează ecranul'}
        </button>
      </div>
    </main>
  )
}
