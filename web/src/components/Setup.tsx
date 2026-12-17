import { useState } from 'react'
import { supabase } from '../lib/supabase'
import { SCREEN_COLS, type Screen } from '../lib/types'
import { DeviceArt } from './DeviceArt'

export function Setup({ onCreated }: { onCreated: (s: Screen) => void }) {
  const [name, setName] = useState('My screen')
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)

  const create = async () => {
    setBusy(true)
    setError(null)
    const { data, error } = await supabase
      .from('screens')
      .insert({ name: name.trim() || 'My screen' })
      .select(SCREEN_COLS)
      .single()
    setBusy(false)
    if (error) setError(error.message)
    else onCreated(data as Screen)
  }

  return (
    <main className="center-page">
      <DeviceArt className="login-art" preview="Hello!" />
      <h1>Add your screen</h1>
      <p className="muted">
        It gets a name and a key. The key goes in <code>secrets.h</code> on the board, so the screen can find its messages.
      </p>
      <div className="form">
        <label className="field">
          <span>Screen name</span>
          <input id="screen-name" className="input" value={name} onChange={(e) => setName(e.target.value)} />
        </label>
        {error && <p className="error">{error}</p>}
        <button className="btn" disabled={busy} onClick={create}>
          {busy ? 'Creating…' : 'Create the screen'}
        </button>
      </div>
    </main>
  )
}
