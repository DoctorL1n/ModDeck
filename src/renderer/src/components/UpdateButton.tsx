import { AnimatePresence, motion } from 'motion/react'
import { ArrowDown, ArrowDownToLine, Loader2, RotateCw } from 'lucide-react'
import { useUpdateState } from '../state/update'

const RING_R = 14
const RING_C = 2 * Math.PI * RING_R

/**
 * Top-bar update button, next to the bug report button. It appears when a newer ModDeck is out:
 * download icon → progress ring while it downloads → "Restart to update" → ModDeck reopens updated.
 */
export function UpdateButton(): React.JSX.Element {
  const s = useUpdateState()
  const failed = s.phase === 'error' && !!s.version
  const visible = s.phase === 'available' || s.phase === 'downloading' || s.phase === 'ready' || s.phase === 'installing' || failed
  const pct = s.total ? Math.min(1, (s.received ?? 0) / s.total) : 0

  let tip = ''
  let onClick: (() => void) | undefined
  if (s.phase === 'available') {
    tip = `ModDeck ${s.version} is available. Click to download.`
    onClick = () => void window.moddeck.update.download()
  } else if (failed) {
    tip = `${s.message ?? 'The update failed.'} Click to try again.`
    onClick = () => void window.moddeck.update.download()
  } else if (s.phase === 'downloading') {
    tip = `Downloading ModDeck ${s.version}… ${Math.round(pct * 100)}%`
  } else if (s.phase === 'ready') {
    tip = `ModDeck ${s.version} is ready. Restart to install it.`
    onClick = () => void window.moddeck.update.install()
  }

  const pill = s.phase === 'ready' || s.phase === 'installing'
  return (
    <AnimatePresence initial={false}>
      {visible && (
        <motion.button
          key="update"
          layout
          className={`upd ${pill ? 'pill' : 'icon'} ${failed ? 'failed' : ''}`}
          data-tip={tip || undefined}
          aria-label={tip || 'Updating ModDeck'}
          onClick={onClick}
          disabled={!onClick}
          initial={{ opacity: 0, scale: 0.6 }}
          animate={{ opacity: 1, scale: 1 }}
          exit={{ opacity: 0, scale: 0.6 }}
          transition={{ type: 'spring', stiffness: 420, damping: 30 }}
        >
          <AnimatePresence mode="wait" initial={false}>
            {s.phase === 'downloading' ? (
              <motion.span key="dl" className="upd-inner" initial={{ opacity: 0 }} animate={{ opacity: 1 }} exit={{ opacity: 0 }}>
                <svg className="upd-ring" viewBox="0 0 34 34" aria-hidden>
                  <circle cx="17" cy="17" r={RING_R} className="track" />
                  <circle cx="17" cy="17" r={RING_R} className="bar" strokeDasharray={RING_C} strokeDashoffset={RING_C * (1 - pct)} />
                </svg>
                <ArrowDown size={15} className="upd-bob" />
              </motion.span>
            ) : s.phase === 'ready' ? (
              <motion.span key="ready" className="upd-inner" initial={{ opacity: 0, y: 4 }} animate={{ opacity: 1, y: 0 }} exit={{ opacity: 0 }}>
                <RotateCw size={15} /> Restart to update
              </motion.span>
            ) : s.phase === 'installing' ? (
              <motion.span key="inst" className="upd-inner" initial={{ opacity: 0 }} animate={{ opacity: 1 }} exit={{ opacity: 0 }}>
                <Loader2 size={15} className="spin" /> Restarting…
              </motion.span>
            ) : (
              <motion.span key="get" className="upd-inner" initial={{ opacity: 0 }} animate={{ opacity: 1 }} exit={{ opacity: 0 }}>
                <ArrowDownToLine size={17} />
                <span className="upd-dot" />
              </motion.span>
            )}
          </AnimatePresence>
        </motion.button>
      )}
    </AnimatePresence>
  )
}
