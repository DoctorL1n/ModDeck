import { useCallback, useEffect, useState } from 'react'
import { motion } from 'motion/react'
import { Check, Sparkles } from 'lucide-react'
import { APP_CHANGELOG, type AppChangelogEntry } from '@shared/changelog'
import { Modal } from './Modal'
import { readSettings } from '../state/settings'

/** Versions whose "What's new" popup the user turned off with "Never show again". */
const HIDDEN_KEY = 'moddeck.whatsNew.hidden'
/** Closed for this run of the app only. */
const CLOSED_KEY = 'moddeck.whatsNew.closed'
/** Fired by the sidebar's "What's new" button to open the popup on demand. */
export const OPEN_WHATS_NEW = 'moddeck:whats-new'

function hiddenVersions(): string[] {
  try {
    const v: unknown = JSON.parse(localStorage.getItem(HIDDEN_KEY) ?? '[]')
    return Array.isArray(v) ? v.filter((x): x is string => typeof x === 'string') : []
  } catch {
    return []
  }
}

export function openWhatsNew(): void {
  window.dispatchEvent(new Event(OPEN_WHATS_NEW))
}

/**
 * Shows the changelog of the version that's running, after an update (and after the first install).
 * "Close" hides it until ModDeck is opened again; "Never show again" hides it for this version only,
 * so the next version's changelog still shows.
 */
export function WhatsNew(): React.JSX.Element {
  const [entry, setEntry] = useState<AppChangelogEntry | null>(null)
  const [open, setOpen] = useState(false)
  const [onDemand, setOnDemand] = useState(false)

  useEffect(() => {
    let live = true
    let timer: ReturnType<typeof setTimeout> | undefined
    void window.moddeck.appInfo().then((info) => {
      if (!live) return
      const current = APP_CHANGELOG.find((e) => e.version === info.version) ?? null
      setEntry(current ?? APP_CHANGELOG[0] ?? null)
      if (!current || !readSettings().whatsNew || hiddenVersions().includes(current.version) || sessionStorage.getItem(CLOSED_KEY) === current.version) return
      // Let the library fade in first.
      timer = setTimeout(() => live && setOpen(true), 700)
    })
    const onOpen = (): void => {
      setOnDemand(true)
      setOpen(true)
    }
    window.addEventListener(OPEN_WHATS_NEW, onOpen)
    return () => {
      live = false
      if (timer) clearTimeout(timer)
      window.removeEventListener(OPEN_WHATS_NEW, onOpen)
    }
  }, [])

  const close = useCallback(() => {
    if (entry) sessionStorage.setItem(CLOSED_KEY, entry.version)
    setOpen(false)
    setOnDemand(false)
  }, [entry])

  const neverAgain = (): void => {
    if (entry) {
      const hidden = hiddenVersions().filter((v) => v !== entry.version)
      // Keep the list short: only recent versions matter.
      localStorage.setItem(HIDDEN_KEY, JSON.stringify([...hidden, entry.version].slice(-20)))
    }
    close()
  }

  const older = entry ? APP_CHANGELOG.filter((e) => e.version !== entry.version) : []

  return (
    <Modal
      open={open && !!entry}
      onClose={close}
      width={560}
      icon={
        <span className="wn-icon">
          <Sparkles size={18} />
        </span>
      }
      title={
        <>
          What's new in ModDeck <span className="wn-ver">v{entry?.version}</span>
        </>
      }
      footer={
        <>
          {!onDemand && (
            <button className="btn" onClick={neverAgain}>
              Never show again
            </button>
          )}
          <span className="grow" />
          <button className="btn primary" onClick={close}>
            <Check size={15} /> Got it
          </button>
        </>
      }
    >
      {entry && (
        <>
          <div className="wn-meta">
            {entry.headline && <p className="wn-headline">{entry.headline}</p>}
            <span className="muted">Released {entry.date}</span>
          </div>
          <ul className="wn-list">
            {entry.notes.map((n, i) => (
              <motion.li key={n} initial={{ opacity: 0, x: -8 }} animate={{ opacity: 1, x: 0 }} transition={{ delay: 0.12 + i * 0.05 }}>
                <span className="wn-dot" />
                <span>{n}</span>
              </motion.li>
            ))}
          </ul>
          {onDemand && older.length > 0 && (
            <div className="wn-older">
              {older.map((e) => (
                <div key={e.version} className="changelog-item">
                  <h4>
                    v{e.version} <span className="muted" style={{ fontWeight: 400, fontSize: 12 }}>{e.date}</span>
                  </h4>
                  <ul>
                    {e.notes.map((n) => (
                      <li key={n}>{n}</li>
                    ))}
                  </ul>
                </div>
              ))}
            </div>
          )}
        </>
      )}
    </Modal>
  )
}
