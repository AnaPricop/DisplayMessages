// The wooden box, drawn: black slanted case, glowing screen, buttons on top and the green LED.
type Props = {
  className?: string
  /** the green LED blinks: the screen has unread messages */
  unread?: boolean
  /** text shown on the small screen (latest message) */
  preview?: string | null
  online?: boolean
}

export function DeviceArt({ className, unread, preview, online = true }: Props) {
  return (
    <div className={`device-art ${className ?? ''}`} aria-hidden="true">
      <svg viewBox="0 0 240 150" className="device-svg">
        {/* body: lid on top, slanted front */}
        <path d="M24 44 L216 44 L232 142 L8 142 Z" fill="var(--wood-2)" />
        <rect x="24" y="12" width="192" height="34" rx="6" fill="var(--wood)" />
        {/* buttons on top */}
        <rect x="62" y="24" width="10" height="10" rx="2" fill="#3a3a42" />
        <circle cx="120" cy="29" r="7" className={unread ? 'led led-on' : 'led'} />
        <circle cx="178" cy="29" r="8" fill="#5a5a64" />
        <circle cx="178" cy="29" r="3.5" fill="#2b2b31" />
        {/* the screen */}
        <rect x="46" y="58" width="148" height="72" rx="6" fill={online ? 'var(--glow)' : '#3a3a42'} />
      </svg>
      {preview !== undefined && (
        <div className={`device-screen ${online ? '' : 'off'}`}>
          <span>{online ? preview || 'No new messages' : 'Offline'}</span>
        </div>
      )}
    </div>
  )
}
