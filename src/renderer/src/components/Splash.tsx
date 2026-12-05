import { AnimatePresence, motion } from 'motion/react'
import { RefreshCw } from 'lucide-react'
import type { ScanProgress, UpdateState } from '@shared/types'
import { Logo } from './Brand'
import { formatBytes } from '../lib/format'

interface Props {
  progress: ScanProgress | null
  error: string | null
  onRetry(): void
  /** Shown instead of the scan progress while an update downloads or installs. */
  update?: UpdateState
  onSkipUpdate?(): void
}

export function Splash({ progress, error, onRetry, update, onSkipUpdate }: Props): React.JSX.Element {
  const updating = update?.phase === 'downloading' || update?.phase === 'installing'
  const updatePct =
    update?.phase === 'installing' ? 100 : update?.total ? Math.round(((update.received ?? 0) / update.total) * 100) : 0
  const pct = Math.max(4, updating ? updatePct : Math.round((progress?.progress ?? 0) * 100))
  const message = updating
    ? update?.phase === 'installing'
      ? `Installing ModDeck ${update.version ?? ''}…`
      : `Downloading ModDeck ${update?.version ?? ''}… ${updatePct}%`
    : (progress?.message ?? 'Starting up…')
  const messageKey = updating ? `update-${update?.phase}` : (progress?.message ?? 'start')
  return (
    <motion.div
      className="splash"
      exit={{ opacity: 0, scale: 1.05, filter: 'blur(10px)' }}
      transition={{ duration: 0.6, ease: [0.22, 1, 0.36, 1] }}
    >
      <div className="splash-drag" />
      <div className="splash-blob a" />
      <div className="splash-blob b" />

      <motion.div
        className="splash-logo"
        initial={{ scale: 0.5, opacity: 0, rotate: -20 }}
        animate={{ scale: 1, opacity: 1, rotate: 0 }}
        transition={{ type: 'spring', stiffness: 170, damping: 15 }}
      >
        <motion.div animate={{ y: [0, -6, 0] }} transition={{ duration: 3, repeat: Infinity, ease: 'easeInOut' }}>
          <Logo size={124} />
        </motion.div>
      </motion.div>

      <motion.h1 initial={{ y: 14, opacity: 0 }} animate={{ y: 0, opacity: 1 }} transition={{ delay: 0.15, duration: 0.5 }}>
        Mod<span>Deck</span>
      </motion.h1>

      {error && !updating ? (
        <>
          <p className="splash-status" style={{ color: 'var(--red)' }}>
            Scan failed: {error}
          </p>
          <button className="btn" onClick={onRetry} style={{ position: 'relative' }}>
            <RefreshCw size={15} /> Try again
          </button>
        </>
      ) : (
        <>
          <motion.div className="splash-bar" initial={{ opacity: 0, scaleX: 0.6 }} animate={{ opacity: 1, scaleX: 1 }} transition={{ delay: 0.25 }}>
            <motion.div className="splash-bar-fill" animate={{ width: `${pct}%` }} transition={{ ease: 'easeOut', duration: 0.45 }} />
          </motion.div>
          <AnimatePresence mode="wait">
            <motion.p
              key={messageKey}
              className="splash-status"
              initial={{ opacity: 0, y: 6 }}
              animate={{ opacity: 1, y: 0 }}
              exit={{ opacity: 0, y: -6 }}
              transition={{ duration: 0.18 }}
            >
              {message}
            </motion.p>
          </AnimatePresence>
          {update?.phase === 'downloading' ? (
            <div className="splash-update">
              <span>
                {formatBytes(update.received)} of {formatBytes(update.total)}
              </span>
              <button className="splash-skip" onClick={onSkipUpdate}>
                Skip this time
              </button>
            </div>
          ) : update?.phase === 'installing' ? (
            <p className="splash-found">ModDeck restarts by itself in a moment</p>
          ) : (
            <p className="splash-found">{progress?.phase === 'done' ? 'Opening your library' : `${progress?.found ?? 0} ${progress?.found === 1 ? 'game' : 'games'} found`}</p>
          )}
        </>
      )}
    </motion.div>
  )
}
