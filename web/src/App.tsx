import { useEffect, useState } from 'react'
import type { Session } from '@supabase/supabase-js'
import { configMissing, supabase } from './lib/supabase'
import { SCREEN_COLS, type Screen } from './lib/types'
import { Login } from './components/Login'
import { Setup } from './components/Setup'
import { Chat } from './components/Chat'

export function App() {
  const [session, setSession] = useState<Session | null | undefined>(undefined)

  useEffect(() => {
    supabase.auth.getSession().then(({ data }) => setSession(data.session))
    const { data } = supabase.auth.onAuthStateChange((_e, s) => setSession(s))
    return () => data.subscription.unsubscribe()
  }, [])

  if (configMissing) {
    return (
      <main className="center-page">
        <h1>Setup missing</h1>
        <p className="muted">
          Add <code>VITE_SUPABASE_URL</code> and <code>VITE_SUPABASE_ANON_KEY</code> in Vercel (or in <code>.env</code>), then
          redeploy.
        </p>
      </main>
    )
  }
  if (session === undefined) return <div className="splash" />
  if (!session) return <Login />
  return <Home />
}

function Home() {
  const [screen, setScreen] = useState<Screen | null | undefined>(undefined)
  const [error, setError] = useState<string | null>(null)

  useEffect(() => {
    supabase
      .from('screens')
      .select(SCREEN_COLS)
      .order('created_at')
      .limit(1)
      .then(({ data, error }) => {
        if (error) setError(error.message)
        else setScreen((data?.[0] as Screen | undefined) ?? null)
      })
  }, [])

  if (error) {
    return (
      <main className="center-page">
        <h1>Could not load the screen</h1>
        <p className="muted">{error}</p>
        <p className="muted small">Did you run <code>supabase/schema.sql</code> in Supabase?</p>
      </main>
    )
  }
  if (screen === undefined) return <div className="splash" />
  if (!screen) return <Setup onCreated={setScreen} />
  return <Chat screen={screen} onScreenChange={setScreen} />
}
