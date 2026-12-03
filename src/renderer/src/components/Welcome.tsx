import { motion } from 'motion/react'
import { ChevronRight, Loader2, UserRound } from 'lucide-react'
import { DiscordIcon, Logo } from './Brand'
import { useOnline } from '../state/online'
import { useToast } from '../state/toast'

const rise = (delay: number) => ({
  initial: { opacity: 0, y: 16 },
  animate: { opacity: 1, y: 0 },
  transition: { delay, duration: 0.5, ease: [0.22, 1, 0.36, 1] as const }
})

/** Shown after the splash until the player signs in with Discord or chooses to continue as a guest. */
export function Welcome(): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const pending = online.loginPending

  const signIn = async (): Promise<void> => {
    try {
      await online.login()
    } catch (err) {
      toast({ tone: 'error', title: 'Login failed', body: err instanceof Error ? err.message : String(err) })
    }
  }

  return (
    <motion.div
      className="splash welcome"
      initial={{ opacity: 0 }}
      animate={{ opacity: 1 }}
      exit={{ opacity: 0, scale: 1.04, filter: 'blur(8px)' }}
      transition={{ duration: 0.5, ease: [0.22, 1, 0.36, 1] }}
    >
      <div className="splash-drag" />
      <div className="splash-blob a" />
      <div className="splash-blob b" />

      <motion.div
        className="splash-logo"
        initial={{ scale: 0.7, opacity: 0 }}
        animate={{ scale: 1, opacity: 1 }}
        transition={{ type: 'spring', stiffness: 170, damping: 16 }}
      >
        <motion.div animate={{ y: [0, -5, 0] }} transition={{ duration: 3, repeat: Infinity, ease: 'easeInOut' }}>
          <Logo size={92} />
        </motion.div>
      </motion.div>

      <motion.h1 {...rise(0.08)}>
        Welcome to Mod<span>Deck</span>
      </motion.h1>
      <motion.p className="welcome-sub" {...rise(0.14)}>
        How do you want to continue?
      </motion.p>

      <motion.div className="welcome-options" {...rise(0.2)}>
        <button className="welcome-option discord" onClick={signIn} disabled={pending}>
          <span className="welcome-option-icon">{pending ? <Loader2 size={22} className="spin" /> : <DiscordIcon size={22} />}</span>
          <span className="welcome-option-text">
            <b>{pending ? 'Waiting for Discord…' : 'Sign in with Discord'}</b>
            <small>{pending ? 'Finish signing in in your browser.' : 'Load mods, report problems, request new mods and vote on requests.'}</small>
          </span>
          {!pending && <ChevronRight size={18} className="welcome-option-arrow" />}
        </button>
        {pending && (
          <button className="welcome-cancel" onClick={online.cancelLogin}>
            Cancel
          </button>
        )}

        <div className="welcome-or">
          <span>or</span>
        </div>

        <button className="welcome-option guest" onClick={online.continueAsGuest}>
          <span className="welcome-option-icon">
            <UserRound size={22} />
          </span>
          <span className="welcome-option-text">
            <b>Continue as guest</b>
            <small>Browse your games and load mods. You can sign in later from the top bar.</small>
          </span>
          <ChevronRight size={18} className="welcome-option-arrow" />
        </button>
      </motion.div>
    </motion.div>
  )
}
