import { useEffect, useState } from 'react'
import { motion } from 'motion/react'
import { Bomb, Flag, HelpCircle, Loader2, PlugZap, Send, Wrench } from 'lucide-react'
import type { AppInfo, ReportCategory } from '@shared/types'
import { Modal } from './Modal'
import { DiscordIcon } from './Brand'
import type { Entry } from '../state/library'
import { useOnline } from '../state/online'
import { useToast } from '../state/toast'
import { modHealth } from '../lib/health'

export const CATEGORIES: { key: ReportCategory; label: string; Icon: typeof Flag }[] = [
  { key: 'wont_load', label: "Mod won't load", Icon: PlugZap },
  { key: 'crash', label: 'Game crashes', Icon: Bomb },
  { key: 'feature_broken', label: 'A feature is broken', Icon: Wrench },
  { key: 'other', label: 'Something else', Icon: HelpCircle }
]

export function ReportDialog({ open, onClose, entry }: { open: boolean; onClose(): void; entry: Entry }): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const { game, mod } = entry
  const [info, setInfo] = useState<AppInfo | null>(null)
  const [category, setCategory] = useState<ReportCategory>('wont_load')
  const [feature, setFeature] = useState('')
  const [message, setMessage] = useState('')
  const [sending, setSending] = useState(false)
  const [error, setError] = useState('')

  useEffect(() => {
    void window.moddeck.appInfo().then(setInfo)
  }, [])
  useEffect(() => {
    if (!open) return
    setCategory('wont_load')
    setFeature('')
    setMessage('')
    setError('')
  }, [open])

  if (!mod) return <></>
  const onlineMod = online.mods[mod.id]
  const health = modHealth(mod, game, onlineMod, online.modsLoaded)
  const modVersion = onlineMod?.mod_version ?? mod.version
  const features = mod.tabs.flatMap((t) => t.features.map((f) => `${t.tab} › ${f.name}`))

  const submit = async (): Promise<void> => {
    const text = message.trim()
    if (text.length < 3) {
      setError('Please describe what went wrong.')
      return
    }
    if (category === 'feature_broken' && !feature) {
      setError('Pick the feature that is broken.')
      return
    }
    setSending(true)
    setError('')
    try {
      await online.submitReport({
        mod_id: mod.id,
        category,
        feature: category === 'feature_broken' ? feature : null,
        message: text,
        game_build: game.buildId ?? null,
        mod_version: modVersion,
        loader_version: info?.version ?? null
      })
      toast({ tone: 'success', title: 'Report sent', body: 'Thanks! You can follow it under My reports.' })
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
      title={`Report a problem · ${mod.name}`}
      icon={<Flag size={18} className="tone-amber" />}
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
              {sending ? <Loader2 size={15} className="spin" /> : <Send size={15} />} Send report
            </button>
          </>
        ) : undefined
      }
    >
      {!online.configured ? (
        <div className="login-gate">Online features aren't set up yet, so reports can't be sent. See docs/ONLINE-SETUP.md.</div>
      ) : !signedIn ? (
        <div className="login-gate">
          Sign in with Discord to send reports. That way the mod author can see who reported it and you can follow its status.
          <button className="btn discord" onClick={() => void online.login().catch((e: Error) => toast({ tone: 'error', title: 'Login failed', body: e.message }))}>
            <DiscordIcon /> Sign in with Discord
          </button>
        </div>
      ) : (
        <>
          <div className="field">
            <label>What's wrong?</label>
            <div className="choice-grid">
              {CATEGORIES.map(({ key, label, Icon }) => (
                <motion.button key={key} className={`choice ${category === key ? 'active' : ''}`} onClick={() => setCategory(key)} whileTap={{ scale: 0.97 }}>
                  <Icon size={17} /> {label}
                </motion.button>
              ))}
            </div>
          </div>
          {category === 'feature_broken' && (
            <motion.div className="field" initial={{ opacity: 0, height: 0 }} animate={{ opacity: 1, height: 'auto' }}>
              <label>Which feature?</label>
              <select className="select" value={feature} onChange={(e) => setFeature(e.target.value)}>
                <option value="">Choose a feature…</option>
                {features.map((f) => (
                  <option key={f} value={f}>
                    {f}
                  </option>
                ))}
              </select>
            </motion.div>
          )}
          <div className="field">
            <label>Describe it</label>
            <textarea
              className="textarea"
              placeholder="What did you do, what happened, and what did you expect?"
              maxLength={2000}
              value={message}
              onChange={(e) => setMessage(e.target.value)}
            />
          </div>
          <div className="field" style={{ marginBottom: 0 }}>
            <label>Sent automatically</label>
            <div className="meta-chips">
              <span className={`meta-chip ${health.buildMatches === false ? 'amber' : ''}`}>Game build {game.buildId ?? 'unknown'}</span>
              <span className="meta-chip">Mod v{modVersion}</span>
              <span className="meta-chip">Mod made for build {health.supportedBuild ?? '—'}</span>
              <span className="meta-chip">ModDeck v{info?.version ?? '…'}</span>
            </div>
          </div>
          {error && <div className="form-error">{error}</div>}
        </>
      )}
    </Modal>
  )
}
