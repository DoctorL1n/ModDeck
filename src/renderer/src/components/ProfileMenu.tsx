import { useEffect, useRef, useState } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { Bug, ChevronDown, Flag, Loader2, LogOut, ShieldCheck, Sparkles } from 'lucide-react'
import { Avatar, DiscordIcon } from './Brand'
import { MyReportsDialog } from './MyReportsDialog'
import { AppBugDialog } from './AppBugDialog'
import { useOnline } from '../state/online'
import { useNav } from '../state/nav'
import { useToast } from '../state/toast'

export function ProfileMenu(): React.JSX.Element {
  const online = useOnline()
  const nav = useNav()
  const toast = useToast()
  const [open, setOpen] = useState(false)
  const [reportsOpen, setReportsOpen] = useState(false)
  const [bugOpen, setBugOpen] = useState(false)
  const ref = useRef<HTMLDivElement>(null)

  useEffect(() => {
    if (!open) return
    const onDown = (e: MouseEvent): void => {
      if (ref.current && !ref.current.contains(e.target as Node)) setOpen(false)
    }
    window.addEventListener('mousedown', onDown)
    return () => window.removeEventListener('mousedown', onDown)
  }, [open])

  const signIn = async (): Promise<void> => {
    if (!online.configured) {
      toast({
        tone: 'info',
        title: 'Online features are not set up yet',
        body: 'Add your Supabase URL and key to .env (see docs/ONLINE-SETUP.md), then restart ModDeck.'
      })
      return
    }
    try {
      await online.login()
    } catch (err) {
      toast({ tone: 'error', title: 'Login failed', body: err instanceof Error ? err.message : String(err) })
    }
  }

  if (!online.session) {
    return (
      <button className="signin-btn" onClick={signIn} disabled={online.loginPending}>
        {online.loginPending ? <Loader2 size={16} className="spin" /> : <DiscordIcon size={16} />}
        {online.loginPending ? 'Waiting for Discord…' : 'Sign in with Discord'}
      </button>
    )
  }

  const p = online.profile
  const meta = online.session.user.user_metadata as Record<string, string | undefined>
  const name = p?.display_name ?? p?.username ?? meta.full_name ?? meta.name ?? 'Player'
  const avatar = p?.avatar_url ?? meta.avatar_url

  return (
    <div className="profile" ref={ref}>
      <button className="profile-btn" onClick={() => setOpen((o) => !o)}>
        <Avatar url={avatar} name={name} owner={online.isOwner} />
        <span>{name}</span>
        <motion.span animate={{ rotate: open ? 180 : 0 }} style={{ display: 'flex' }}>
          <ChevronDown size={15} />
        </motion.span>
      </button>
      <AnimatePresence>
        {open && (
          <motion.div
            className="dropdown"
            initial={{ opacity: 0, scale: 0.92, y: -6 }}
            animate={{ opacity: 1, scale: 1, y: 0 }}
            exit={{ opacity: 0, scale: 0.95, y: -4 }}
            transition={{ type: 'spring', stiffness: 420, damping: 30 }}
          >
            <div className="dropdown-head">
              <Avatar url={avatar} name={name} owner={online.isOwner} />
              <div>
                <div className="dropdown-name">{name}</div>
                <div className="dropdown-sub">
                  <span className={`role-badge ${online.isOwner ? 'owner' : ''}`}>{online.isOwner ? 'Owner' : 'Member'}</span>
                  {p?.username && <span>@{p.username}</span>}
                </div>
              </div>
            </div>
            {online.isOwner && (
              <button
                className="dropdown-item"
                onClick={() => {
                  setOpen(false)
                  nav.openOwner()
                }}
              >
                <ShieldCheck size={16} /> Owner Panel
              </button>
            )}
            <button
              className="dropdown-item"
              onClick={() => {
                setOpen(false)
                setReportsOpen(true)
              }}
            >
              <Flag size={16} /> My reports
            </button>
            <button
              className="dropdown-item"
              onClick={() => {
                setOpen(false)
                nav.openRequests()
              }}
            >
              <Sparkles size={16} /> Mod requests
            </button>
            <button
              className="dropdown-item"
              onClick={() => {
                setOpen(false)
                setBugOpen(true)
              }}
            >
              <Bug size={16} /> Report a ModDeck bug
            </button>
            <button
              className="dropdown-item"
              onClick={() => {
                setOpen(false)
                void online.logout()
              }}
            >
              <LogOut size={16} /> Log out
            </button>
          </motion.div>
        )}
      </AnimatePresence>
      <MyReportsDialog open={reportsOpen} onClose={() => setReportsOpen(false)} />
      <AppBugDialog open={bugOpen} onClose={() => setBugOpen(false)} />
    </div>
  )
}
