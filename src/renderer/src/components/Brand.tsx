import { useId, useMemo, useState, useEffect } from 'react'
import dragonSvg from '../../../../resources/brand/dragon.svg?raw'
import { gradientFor } from '../lib/format'

// Crops the mark's empty margin so the dragon fills the box.
const MARK_VIEWBOX = '50 44 412 436'

/** The ModDeck dragon, from resources/brand/dragon.svg (the same file the app icons are built from). */
export function Logo({ size = 28, className }: { size?: number; className?: string }): React.JSX.Element {
  // SVG ids are document-wide, so each instance gets its own prefix.
  const uid = 'dl' + useId().replace(/[^a-zA-Z0-9_-]/g, '')
  const html = useMemo(
    () =>
      dragonSvg
        .replace(/<!--[\s\S]*?-->/g, '')
        .replace(/viewBox="[^"]*"/, `viewBox="${MARK_VIEWBOX}" width="${size}" height="${size}" aria-hidden="true" focusable="false"`)
        .replace(/id="([^"]+)"/g, `id="${uid}-$1"`)
        .replace(/url\(#([^)]+)\)/g, `url(#${uid}-$1)`)
        .replace(/href="#([^"]+)"/g, `href="#${uid}-$1"`),
    [uid, size]
  )
  return <span className={`logo ${className ?? ''}`} style={{ width: size, height: size }} dangerouslySetInnerHTML={{ __html: html }} />
}

export function DiscordIcon({ size = 16 }: { size?: number }): React.JSX.Element {
  return (
    <svg width={size} height={size} viewBox="0 0 24 24" fill="currentColor" aria-hidden>
      <path d="M20.317 4.37a19.79 19.79 0 0 0-4.885-1.515.074.074 0 0 0-.079.037c-.21.375-.444.865-.608 1.25a18.27 18.27 0 0 0-5.487 0 12.64 12.64 0 0 0-.617-1.25.077.077 0 0 0-.079-.037A19.74 19.74 0 0 0 3.677 4.37a.07.07 0 0 0-.032.027C.533 9.046-.32 13.58.099 18.057a.082.082 0 0 0 .031.057 19.9 19.9 0 0 0 5.993 3.03.078.078 0 0 0 .084-.028c.462-.63.874-1.295 1.226-1.994a.076.076 0 0 0-.041-.106 13.1 13.1 0 0 1-1.872-.892.077.077 0 0 1-.008-.128c.126-.094.252-.192.372-.291a.074.074 0 0 1 .078-.01c3.928 1.793 8.18 1.793 12.062 0a.074.074 0 0 1 .078.009c.12.099.246.198.373.292a.077.077 0 0 1-.006.127 12.3 12.3 0 0 1-1.873.892.077.077 0 0 0-.041.107c.36.698.772 1.362 1.225 1.993a.076.076 0 0 0 .084.028 19.84 19.84 0 0 0 6.002-3.03.077.077 0 0 0 .032-.054c.5-5.177-.838-9.674-3.549-13.66a.061.061 0 0 0-.031-.03zM8.02 15.33c-1.183 0-2.157-1.085-2.157-2.419 0-1.333.956-2.419 2.157-2.419 1.21 0 2.176 1.096 2.157 2.42 0 1.333-.956 2.418-2.157 2.418zm7.975 0c-1.183 0-2.157-1.085-2.157-2.419 0-1.333.955-2.419 2.157-2.419 1.21 0 2.176 1.096 2.157 2.42 0 1.333-.946 2.418-2.157 2.418z" />
    </svg>
  )
}

interface ArtProps {
  src?: string
  title: string
  className?: string
  /** Show only the first letter in the fallback (small icons). */
  initial?: boolean
  showTitle?: boolean
}

/** Game artwork with a generated gradient fallback when the image is missing. */
export function Art({ src, title, className, initial, showTitle = true }: ArtProps): React.JSX.Element {
  const [failed, setFailed] = useState(false)
  useEffect(() => setFailed(false), [src])
  if (!src || failed) {
    return (
      <div className={`art-fallback ${className ?? ''}`} style={{ background: gradientFor(title) }}>
        {showTitle && <span>{initial ? title.charAt(0).toUpperCase() : title}</span>}
      </div>
    )
  }
  return <img src={src} alt="" className={className} draggable={false} onError={() => setFailed(true)} />
}

export function Avatar({ url, name, owner, className }: { url?: string | null; name?: string | null; owner?: boolean; className?: string }): React.JSX.Element {
  const [failed, setFailed] = useState(false)
  const cls = `avatar ${owner ? 'owner' : ''} ${className ?? ''}`
  if (!url || failed) {
    return (
      <div className={`${cls} art-fallback`} style={{ background: gradientFor(name ?? '?'), padding: 0, fontSize: 13 }}>
        {(name ?? '?').charAt(0).toUpperCase()}
      </div>
    )
  }
  return <img src={url} alt="" className={cls} draggable={false} onError={() => setFailed(true)} />
}
