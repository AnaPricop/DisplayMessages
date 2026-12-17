import { useState } from 'react'
import { supabase } from '../lib/supabase'
import { DeviceArt } from './DeviceArt'

export function Login() {
  const [email, setEmail] = useState('')
  const [password, setPassword] = useState('')
  const [error, setError] = useState<string | null>(null)
  const [busy, setBusy] = useState(false)

  const submit = async (e: React.FormEvent) => {
    e.preventDefault()
    if (!email.trim() || !password) {
      setError('Scrie emailul și parola.')
      return
    }
    setBusy(true)
    setError(null)
    const { error } = await supabase.auth.signInWithPassword({ email: email.trim(), password })
    if (error) setError(error.message === 'Invalid login credentials' ? 'Email sau parolă greșită.' : error.message)
    setBusy(false)
  }

  return (
    <main className="center-page">
      <DeviceArt className="login-art" unread />
      <h1>Ecranul</h1>
      <p className="muted">Mesaje, desene și vocale pentru ecranul de acasă.</p>
      <form onSubmit={submit} className="form">
        <label className="field">
          <span>Email</span>
          <input
            id="login-email"
            className="input"
            type="email"
            autoComplete="email"
            value={email}
            onChange={(e) => (setEmail(e.target.value), setError(null))}
          />
        </label>
        <label className="field">
          <span>Parolă</span>
          <input
            id="login-password"
            className="input"
            type="password"
            autoComplete="current-password"
            value={password}
            onChange={(e) => (setPassword(e.target.value), setError(null))}
          />
        </label>
        {error && <p className="error">{error}</p>}
        <button className="btn" disabled={busy}>
          {busy ? 'Intru…' : 'Intră în cont'}
        </button>
        <p className="muted small">Același cont ca la detectorul de aer.</p>
      </form>
    </main>
  )
}
