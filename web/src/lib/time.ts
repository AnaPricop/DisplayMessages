const ro = 'ro-RO'

export function hourMin(iso: string) {
  return new Date(iso).toLocaleTimeString(ro, { hour: '2-digit', minute: '2-digit' })
}

function sameDay(a: Date, b: Date) {
  return a.getFullYear() === b.getFullYear() && a.getMonth() === b.getMonth() && a.getDate() === b.getDate()
}

export function dayLabel(iso: string) {
  const d = new Date(iso)
  const now = new Date()
  const yesterday = new Date(now)
  yesterday.setDate(now.getDate() - 1)
  if (sameDay(d, now)) return 'Azi'
  if (sameDay(d, yesterday)) return 'Ieri'
  return d.toLocaleDateString(ro, { weekday: 'long', day: 'numeric', month: 'long' })
}

export function isOnline(lastSeen: string | null, now = Date.now()) {
  return !!lastSeen && now - new Date(lastSeen).getTime() < 30_000
}

export function seenAgo(lastSeen: string | null, now = Date.now()) {
  if (!lastSeen) return 'nu s-a conectat încă'
  const s = Math.round((now - new Date(lastSeen).getTime()) / 1000)
  if (s < 60) return 'acum câteva secunde'
  const m = Math.round(s / 60)
  if (m < 60) return `acum ${m} ${m === 1 ? 'minut' : 'minute'}`
  const h = Math.round(m / 60)
  if (h < 24) return `acum ${h} ${h === 1 ? 'oră' : 'ore'}`
  return `la ${new Date(lastSeen).toLocaleDateString(ro, { day: 'numeric', month: 'long' })}`
}
