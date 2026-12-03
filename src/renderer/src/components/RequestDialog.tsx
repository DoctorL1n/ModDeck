import { useEffect, useState } from 'react'
import { motion } from 'motion/react'
import { CheckCircle2, ExternalLink, Flame, Loader2, Send, ShieldAlert, Sparkles, ThumbsUp, Undo2 } from 'lucide-react'
import { Modal } from './Modal'
import { Art, DiscordIcon } from './Brand'
import { useOnline } from '../state/online'
import { useLibrary } from '../state/library'
import { useRequests, type RequestableGame } from '../state/requests'
import { useToast } from '../state/toast'
import { REQUEST_STATUS, isActiveRequest, steamArt, steamDbUrl, steamStoreUrl } from '../lib/steam'
import { timeAgo } from '../lib/format'

/** Is there already a ModDeck mod for this Steam game? */
export function useHasMod(appId: number | undefined): boolean {
  const online = useOnline()
  const lib = useLibrary()
  if (!appId) return false
  return lib.mods.some((m) => m.game.steamAppId === appId) || Object.values(online.mods).some((m) => m.game_app_id === appId)
}

export function RequestDialog({ open, onClose, game: incoming }: { open: boolean; onClose(): void; game: RequestableGame | null }): React.JSX.Element {
  // Keep showing the last game while the dialog animates closed.
  const [game, setGame] = useState(incoming)
  useEffect(() => {
    if (incoming) setGame(incoming)
  }, [incoming])
  const online = useOnline()
  const lib = useLibrary()
  const req = useRequests()
  const toast = useToast()
  const [message, setMessage] = useState('')
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState('')
  const hasMod = useHasMod(game?.appId)

  useEffect(() => {
    if (!open) return
    setMessage('')
    setError('')
  }, [open, game?.appId])

  const existing = game ? req.byAppId[game.appId] : undefined
  const myVote = game ? req.myVotes[game.appId] : undefined
  const installed = game ? lib.scan?.games.find((g) => g.appId === game.appId) : undefined
  const antiCheat = installed?.antiCheat ?? []
  const closed = !!existing && !isActiveRequest(existing)
  const canRequest = !!game && !hasMod && antiCheat.length === 0 && !myVote && !closed
  const signedIn = !!online.session

  const submit = async (): Promise<void> => {
    if (!game) return
    setBusy(true)
    setError('')
    try {
      const result = await req.requestMod(game, message)
      toast({
        tone: 'success',
        title: result === 'created' ? 'Mod requested' : 'Vote added',
        body: result === 'created' ? `${game.name} is on the request list. Others can now vote for it too.` : `Your vote for ${game.name} was counted.`
      })
      onClose()
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err))
    } finally {
      setBusy(false)
    }
  }

  const removeVote = async (): Promise<void> => {
    if (!game) return
    setBusy(true)
    try {
      await req.unvote(game.appId)
      toast({ tone: 'info', title: 'Vote removed', body: `You no longer ask for a ${game.name} mod.` })
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err))
    } finally {
      setBusy(false)
    }
  }

  const s = existing ? REQUEST_STATUS[existing.status] : null

  return (
    <Modal
      open={open && !!incoming}
      onClose={onClose}
      title="Request a mod"
      icon={<Sparkles size={18} className="tone-violet" />}
      width={560}
      footer={
        signedIn && canRequest ? (
          <>
            <span className="grow muted" style={{ fontSize: 12 }}>
              Sent as {online.profile?.display_name ?? online.profile?.username ?? 'you'}
            </span>
            <button className="btn" onClick={onClose}>
              Cancel
            </button>
            <button className="btn primary" onClick={() => void submit()} disabled={busy}>
              {busy ? <Loader2 size={15} className="spin" /> : existing ? <ThumbsUp size={15} /> : <Send size={15} />}
              {existing ? 'Add my vote' : 'Request mod'}
            </button>
          </>
        ) : undefined
      }
    >
      {game && (
        <>
          <div className="req-hero">
            <Art src={steamArt(game.appId, 'header')} title={game.name} className="req-hero-img" />
            <div className="req-hero-shade" />
            <div className="req-hero-text">
              <div className="req-hero-name">{game.name}</div>
              <div className="req-hero-links">
                <span className="mono">App {game.appId}</span>
                <span className="link" onClick={() => void window.moddeck.openExternal(steamStoreUrl(game.appId))}>
                  Steam <ExternalLink size={11} />
                </span>
                <span className="link" onClick={() => void window.moddeck.openExternal(steamDbUrl(game.appId))}>
                  SteamDB <ExternalLink size={11} />
                </span>
              </div>
            </div>
          </div>

          {existing && s && (
            <motion.div className="req-state" initial={{ opacity: 0, y: 6 }} animate={{ opacity: 1, y: 0 }}>
              <span className="req-votes">
                <Flame size={15} /> {existing.votes} {existing.votes === 1 ? 'player wants' : 'players want'} this
              </span>
              <span className={`status-opt small active tone-${s.tone}`}>{s.label}</span>
              <span className="muted" style={{ fontSize: 12 }}>
                {s.hint}
              </span>
              {existing.owner_note && <div className="owner-note" style={{ width: '100%' }}>From the mod author: {existing.owner_note}</div>}
            </motion.div>
          )}

          {hasMod ? (
            <div className="callout green">
              <CheckCircle2 size={16} />
              <span>ModDeck already has a mod for this game. Install the game and it shows up under Supported.</span>
            </div>
          ) : antiCheat.length > 0 ? (
            <div className="callout red">
              <ShieldAlert size={16} />
              <span>
                {game.name} uses {antiCheat.join(', ')}. ModDeck doesn't make mods for games with anti-cheat, because players could get banned.
              </span>
            </div>
          ) : !online.configured ? (
            <div className="login-gate">Online features aren't set up yet, so requests can't be sent.</div>
          ) : !signedIn ? (
            <div className="login-gate">
              Sign in with Discord to request mods and vote. One vote per player keeps the list fair.
              <button className="btn discord" onClick={() => void online.login().catch((e: Error) => toast({ tone: 'error', title: 'Login failed', body: e.message }))}>
                <DiscordIcon /> Sign in with Discord
              </button>
            </div>
          ) : myVote ? (
            <div className="callout blue">
              <ThumbsUp size={16} />
              <span className="grow">
                You asked for this {timeAgo(myVote.created_at)}.{myVote.message ? ` Your note: “${myVote.message}”` : ''}
              </span>
              <button className="btn sm" onClick={() => void removeVote()} disabled={busy}>
                <Undo2 size={13} /> Remove my vote
              </button>
            </div>
          ) : closed ? (
            <div className="callout gray">
              <span>This request is closed ({s?.label.toLowerCase()}), so it can't get new votes.</span>
            </div>
          ) : (
            <div className="field" style={{ marginBottom: 0 }}>
              <label>What should the mod do? (optional)</label>
              <textarea
                className="textarea"
                style={{ minHeight: 90 }}
                maxLength={500}
                placeholder="e.g. Infinite stamina, unlock all levels, a free camera…"
                value={message}
                onChange={(e) => setMessage(e.target.value)}
              />
            </div>
          )}
          {error && <div className="form-error">{error}</div>}
        </>
      )}
    </Modal>
  )
}
