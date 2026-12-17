const locale = 'en-GB'

export function hourMin(iso: string) {
  return new Date(iso).toLocaleTimeString(locale, { hour: '2-digit', minute: '2-digit' })
}

function sameDay(a: Date, b: Date) {
  return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate()
}

export function dayLabel(iso: string) {
  const d = new Date(iso)
  const now = new Date()
  const yesterday = new Date(now)
  yesterday.setDate(now.getDate() - 1)
  if (sameDay(d, now)) return 'Today'
  if (sameDay(d, yesterday)) return 'Yesterday'
  return d.toLocaleDateString(locale, { weekday: 'long', day: 'numeric', month: 'long' })
}

export function shortDate(iso: string) {
  const d = new Date(iso)
  const label = dayLabel(iso)
  if (label === 'Today' || label === 'Yesterday') return `${label}, ${hourMin(iso)}`
  return d.toLocaleDateString(locale, { day: 'numeric', month: 'short' })
}

export function isOnline(lastSeen: string | null, now = Date.now()) {
  return !!lastSeen && now - new Date(lastSeen).getTime() < 30_000
}

export function seenAgo(lastSeen: string | null, now = Date.now()) {
  if (!lastSeen) return 'never connected yet'
  const s = Math.round((now - new Date(lastSeen).getTime()) / 1000)
  if (s < 60) return 'a few seconds ago'
  const m = Math.round(s / 60)
  if (m < 60) return `${m} ${m === 1 ? 'minute' : 'minutes'} ago`
  const h = Math.round(m / 60)
  if (h < 24) return `${h} ${h === 1 ? 'hour' : 'hours'} ago`
  return `on ${new Date(lastSeen).toLocaleDateString(locale, { day: 'numeric', month: 'long' })}`
}

export function duration(ms: number) {
  const s = Math.max(0, Math.round(ms / 1000))
  return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`
}
