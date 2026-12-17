import { createClient } from '@supabase/supabase-js'

// Acceptam si URL-ul copiat cu /rest/v1/ la final sau cu spatii: pastram doar https://xxxx.supabase.co
const rawUrl = (import.meta.env.VITE_SUPABASE_URL as string | undefined)?.trim()
const url = rawUrl?.replace(/\/rest\/v1\/?$/, '').replace(/\/+$/, '')
const key = (import.meta.env.VITE_SUPABASE_ANON_KEY as string | undefined)?.trim()

export const configMissing = !url || !key

export const supabase = createClient(url || 'http://localhost', key || 'missing', {
  auth: { persistSession: true, autoRefreshToken: true },
})
