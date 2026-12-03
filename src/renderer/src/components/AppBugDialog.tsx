import { useEffect, useState } from 'react'
import { motion } from 'motion/react'
import { Bug, HardDrive, Lightbulb, Loader2, LogIn, Palette, Send, Skull } from 'lucide-react'
import type { AppInfo, AppReportCategory } from '@shared/types'
import { Modal } from './Modal'
import { DiscordIcon } from './Brand'
import { useOnline } from '../state/online'
import { useNav } from '../state/nav'
import { useLibrary } from '../state/library'
import { useToast } from '../state/toast'

export const APP_CATEGORIES: { key: AppReportCategory; label: string; Icon: typeof Bug; hint: string }[] = [
  { key: 'bug', label: "Something doesn't work", Icon: Bug, hint: 'What did you click, what happened, and what did you expect?' },
  { key: 'crash', label: 'ModDeck crashed or froze', Icon: Skull, hint: 'What were you doing right before it crashed or stopped responding?' },
  { key: 'scan', label: 'A game is missing or wrong', Icon: HardDrive, hint: 'Which game, where is it installed, and which launcher is it from?' },
  { key: 'login', label: 'Login or account problem', Icon: LogIn, hint: 'What happened when you tried to sign in?' },
  { key: 'visual', label: 'Something looks wrong', Icon: Palette, hint: 'Which screen, and what looks off?' },
  { key: 'idea', label: 'Idea or suggestion', Icon: Lightbulb, hint: 'What would make ModDeck better for you?' }
]

/** Short description of where the user is, sent with the report. */
function useScreenLabel(): string {
  const { view } = useNav()
  const lib = useLibrary()
  switch (view.name) {
    case 'home':
      return 'Library'
    case 'game':
      return `Game page: ${lib.entryById(view.id)?.game.name ?? view.id}`.slice(0, 120)
    case 'requests':
      return 'Mod requests'
    case 'owner':
      return 'Owner Panel'
  }
}

export function AppBugDialog({ open, onClose }: { open: boolean; onClose(): void }): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const screen = useScreenLabel()
  const [info, setInfo] = useState<AppInfo | null>(null)
  const [category, setCategory] = useState<AppReportCategory>('bug')
  const [message, setMessage] = useState('')
  const [sending, setSending] = useState(false)
  const [error, setError] = useState('')
  // Freeze the screen label when the dialog opens, so it doesn't change while typing.
  const [where, setWhere] = useState(screen)

  useEffect(() => {
    void window.moddeck.appInfo().then(setInfo)
  }, [])
  useEffect(() => {
    if (!open) return
    setCategory('bug')
    setMessage('')
    setError('')
    setWhere(screen)
  }, [open]) // eslint-disable-line react-hooks/exhaustive-deps -- only when it opens

  const cat = APP_CATEGORIES.find((c) => c.key === category)!

  const submit = async (): Promise<void> => {
    const text = message.trim()
    if (text.length < 3) {
      setError(category === 'idea' ? 'Please describe your idea.' : 'Please describe what went wrong.')
      return
    }
    setSending(true)
    setError('')
    try {
      await online.submitAppReport({
        category,
        message: text,
        app_version: info?.version ?? null,
        os_version: info?.os ?? null,
        screen: where
      })
      toast({ tone: 'success', title: category === 'idea' ? 'Idea sent' : 'Bug report sent', body: 'Thanks! You can follow it under My reports.' })
      onClose()
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err))
    } finally {
      setSending(false)
    }
  }

  const signedIn = !!online.session
  return (
    <Modal
      open={open}
      onClose={onClose}
      title="Report a ModDeck bug"
      icon={<Bug size={18} className="tone-violet" />}
      footer={
        signedIn ? (
          <>
            <span className="grow muted" style={{ fontSize: 12 }}>
              Sent as {online.profile?.display_name ?? online.profile?.username ?? 'you'}
            </span>
            <button className="btn" onClick={onClose}>
              Cancel
            </button>
            <button className="btn primary" onClick={() => void submit()} disabled={sending}>
              {sending ? <Loader2 size={15} className="spin" /> : <Send size={15} />} Send
            </button>
          </>
        ) : undefined
      }
    >
      {!online.configured ? (
        <div className="login-gate">Online features aren't set up yet, so bug reports can't be sent.</div>
      ) : !signedIn ? (
        <div className="login-gate">
          Sign in with Discord to report bugs. That way you can follow the status and get a reply.
          <button className="btn discord" onClick={() => void online.login().catch((e: Error) => toast({ tone: 'error', title: 'Login failed', body: e.message }))}>
            <DiscordIcon /> Sign in with Discord
          </button>
        </div>
      ) : (
        <>
          <p className="muted" style={{ margin: '0 0 14px', fontSize: 13 }}>
            This is for problems with ModDeck itself. If a mod isn't working, use <b>Report a problem</b> on that game's page instead.
          </p>
          <div className="field">
            <label>What kind of problem?</label>
            <div className="choice-grid">
              {APP_CATEGORIES.map(({ key, label, Icon }) => (
                <motion.button key={key} className={`choice ${category === key ? 'active' : ''}`} onClick={() => setCategory(key)} whileTap={{ scale: 0.97 }}>
                  <Icon size={17} /> {label}
                </motion.button>
              ))}
            </div>
          </div>
          <div className="field">
            <label>{category === 'idea' ? 'Your idea' : 'Describe it'}</label>
            <textarea className="textarea" placeholder={cat.hint} maxLength={2000} value={message} onChange={(e) => setMessage(e.target.value)} />
          </div>
          <div className="field" style={{ marginBottom: 0 }}>
            <label>Sent automatically</label>
            <div className="meta-chips">
              <span className="meta-chip">ModDeck v{info?.version ?? '…'}</span>
              <span className="meta-chip">{info?.os ?? '…'}</span>
              <span className="meta-chip">Screen: {where}</span>
            </div>
          </div>
          {error && <div className="form-error">{error}</div>}
        </>
      )}
    </Modal>
  )
}
