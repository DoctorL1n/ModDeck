import { useEffect, useMemo, useRef, useState } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { CheckCircle2, Flame, Loader2, Search, Sparkles, X } from 'lucide-react'
import type { ModRequest, SteamSearchResult } from '@shared/types'
import { Art } from './Brand'
import { RequestDialog } from './RequestDialog'
import { useOnline } from '../state/online'
import { useLibrary } from '../state/library'
import { useRequests, type RequestableGame } from '../state/requests'
import { useToast } from '../state/toast'
import { REQUEST_STATUS, isActiveRequest, steamArt } from '../lib/steam'

type Filter = 'top' | 'new' | 'progress' | 'added' | 'mine'

const FILTERS: { key: Filter; label: string }[] = [
  { key: 'top', label: 'Most wanted' },
  { key: 'new', label: 'Newest' },
  { key: 'progress', label: 'Planned & in progress' },
  { key: 'added', label: 'Added' },
  { key: 'mine', label: 'My votes' }
]

function SteamSearch({ onPick }: { onPick(g: RequestableGame): void }): React.JSX.Element {
  const req = useRequests()
  const online = useOnline()
  const lib = useLibrary()
  const [q, setQ] = useState('')
  const [results, setResults] = useState<SteamSearchResult[] | null>(null)
  const [loading, setLoading] = useState(false)
  const [error, setError] = useState('')
  const seq = useRef(0)

  useEffect(() => {
    const term = q.trim()
    if (!term) {
      setResults(null)
      setError('')
      setLoading(false)
      return
    }
    const id = ++seq.current
    setLoading(true)
    const t = setTimeout(() => {
      window.moddeck.searchSteam(term).then(
        (r) => {
          if (id !== seq.current) return
          setResults(r)
          setError('')
          setLoading(false)
        },
        () => {
          if (id !== seq.current) return
          setResults(null)
          setError("Couldn't reach Steam. Check your internet connection and try again.")
          setLoading(false)
        }
      )
    }, 350)
    return () => clearTimeout(t)
  }, [q])

  const modAppIds = useMemo(
    () => new Set([...lib.mods.map((m) => m.game.steamAppId), ...Object.values(online.mods).map((m) => m.game_app_id)].filter(Boolean) as number[]),
    [lib.mods, online.mods]
  )

  return (
    <div className="req-search card">
      <label className="req-search-box">
        <Search size={18} />
        <input
          value={q}
          onChange={(e) => setQ(e.target.value)}
          placeholder="Search Steam for a game, or paste a Steam / SteamDB link"
          spellCheck={false}
        />
        {loading ? <Loader2 size={16} className="spin muted" /> : q && (
          <button className="icon-btn" onClick={() => setQ('')} aria-label="Clear search">
            <X size={15} />
          </button>
        )}
      </label>
      <AnimatePresence initial={false}>
        {(results || error) && (
          <motion.div className="req-results" initial={{ opacity: 0, height: 0 }} animate={{ opacity: 1, height: 'auto' }} exit={{ opacity: 0, height: 0 }}>
            {error && <div className="form-error" style={{ margin: 12 }}>{error}</div>}
            {results?.length === 0 && <div className="req-results-empty">No Steam games found for “{q.trim()}”.</div>}
            {results?.map((r, i) => {
              const existing = req.byAppId[r.appId]
              const voted = !!req.myVotes[r.appId]
              const supported = modAppIds.has(r.appId)
              return (
                <motion.button
                  key={r.appId}
                  className="req-result"
                  disabled={!r.isGame}
                  onClick={() => onPick({ appId: r.appId, name: r.name })}
                  initial={{ opacity: 0, x: -8 }}
                  animate={{ opacity: 1, x: 0, transition: { delay: i * 0.03 } }}
                >
                  <Art src={r.image ?? steamArt(r.appId, 'header')} title={r.name} className="req-result-img" initial />
                  <span className="req-result-name">
                    {r.name}
                    <span className="mono muted">App {r.appId}</span>
                  </span>
                  {!r.isGame ? (
                    <span className="meta-chip">Not a game</span>
                  ) : supported ? (
                    <span className="meta-chip green">
                      <CheckCircle2 size={12} /> Has a mod
                    </span>
                  ) : existing ? (
                    <span className={`req-pill ${voted ? 'voted' : ''}`}>
                      <Flame size={13} /> {existing.votes} · {voted ? 'Voted' : REQUEST_STATUS[existing.status].label}
                    </span>
                  ) : (
                    <span className="req-pill new">
                      <Sparkles size={13} /> Request
                    </span>
                  )}
                </motion.button>
              )
            })}
          </motion.div>
        )}
      </AnimatePresence>
    </div>
  )
}

function RequestCard({ r, rank, onOpen }: { r: ModRequest; rank?: number; onOpen(): void }): React.JSX.Element {
  const req = useRequests()
  const online = useOnline()
  const lib = useLibrary()
  const toast = useToast()
  const [busy, setBusy] = useState(false)
  const voted = !!req.myVotes[r.app_id]
  const active = isActiveRequest(r)
  const installed = lib.scan?.games.some((g) => g.appId === r.app_id)
  const s = REQUEST_STATUS[r.status]

  const toggleVote = async (e: React.MouseEvent): Promise<void> => {
    e.stopPropagation()
    if (!online.session || (!active && !voted)) return onOpen()
    setBusy(true)
    try {
      if (voted) await req.unvote(r.app_id)
      else await req.requestMod({ appId: r.app_id, name: r.name }, '')
    } catch (err) {
      toast({ tone: 'error', title: "Couldn't save your vote", body: err instanceof Error ? err.message : String(err) })
    } finally {
      setBusy(false)
    }
  }

  return (
    <motion.div
      layout
      className={`req-card ${active ? '' : 'closed'}`}
      onClick={onOpen}
      initial={{ opacity: 0, y: 14 }}
      animate={{ opacity: 1, y: 0 }}
      exit={{ opacity: 0, scale: 0.95 }}
      transition={{ type: 'spring', stiffness: 380, damping: 34 }}
      whileHover={{ y: -4 }}
    >
      <div className="req-card-art">
        <Art src={steamArt(r.app_id, 'capsule')} title={r.name} />
        {rank !== undefined && rank < 3 && <span className={`req-rank r${rank + 1}`}>#{rank + 1}</span>}
        {installed && <span className="req-installed">Installed</span>}
      </div>
      <div className="req-card-body">
        <div className="req-card-name" title={r.name}>
          {r.name}
        </div>
        <span className={`status-opt small active tone-${s.tone}`}>{s.label}</span>
        {r.owner_note && (
          <div className="req-card-note" title={r.owner_note}>
            {r.owner_note}
          </div>
        )}
        <button className={`req-vote ${voted ? 'voted' : ''}`} onClick={(e) => void toggleVote(e)} disabled={busy} title={voted ? 'Remove my vote' : 'I want this mod too'}>
          {busy ? <Loader2 size={15} className="spin" /> : <Flame size={15} />}
          <motion.span key={r.votes} initial={{ y: -8, opacity: 0 }} animate={{ y: 0, opacity: 1 }}>
            {r.votes}
          </motion.span>
          <span className="req-vote-label">{voted ? 'Voted' : active ? 'Want it' : 'Closed'}</span>
        </button>
      </div>
    </motion.div>
  )
}

export function RequestsPage(): React.JSX.Element {
  const req = useRequests()
  const online = useOnline()
  const [filter, setFilter] = useState<Filter>('top')
  const [dialogGame, setDialogGame] = useState<RequestableGame | null>(null)

  const list = useMemo(() => {
    const all = req.requests
    switch (filter) {
      case 'top':
        return all.filter(isActiveRequest)
      case 'new':
        return [...all].filter(isActiveRequest).sort((a, b) => b.created_at.localeCompare(a.created_at))
      case 'progress':
        return all.filter((r) => r.status === 'planned' || r.status === 'in_progress')
      case 'added':
        return all.filter((r) => r.status === 'added')
      case 'mine':
        return all.filter((r) => req.myVotes[r.app_id])
    }
  }, [req.requests, req.myVotes, filter])

  const totalVotes = req.requests.reduce((n, r) => n + r.votes, 0)

  return (
    <div className="req-page">
      <div className="req-head">
        <div>
          <h1>
            <Sparkles size={24} className="tone-violet" /> Mod requests
          </h1>
          <p>Vote for the games you want a mod for. Can't find yours? Search Steam and request it.</p>
        </div>
        <div className="req-head-stats">
          <div>
            <b>{req.requests.length}</b> games
          </div>
          <div>
            <b>{totalVotes}</b> votes
          </div>
        </div>
      </div>

      <SteamSearch onPick={setDialogGame} />

      <div className="filters" style={{ marginTop: 22 }}>
        <div className="chips">
          {FILTERS.filter((f) => f.key !== 'mine' || online.session).map((f) => (
            <button key={f.key} className={`chip ${filter === f.key ? 'active' : ''}`} onClick={() => setFilter(f.key)}>
              {filter === f.key && <motion.span layoutId="req-chip" className="chip-pill" />}
              <span>{f.label}</span>
            </button>
          ))}
        </div>
      </div>

      {!online.configured ? (
        <div className="empty-state">Online features aren't set up yet, so requests can't be shown.</div>
      ) : !req.loaded ? (
        <div className="empty-state">
          <Loader2 className="spin" />
        </div>
      ) : list.length === 0 ? (
        <div className="empty-state">
          {filter === 'mine'
            ? "You haven't voted for any games yet."
            : filter === 'top' || filter === 'new'
              ? 'No requests yet. Search for a game above and be the first!'
              : 'Nothing here yet.'}
        </div>
      ) : (
        <div className="req-grid">
          <AnimatePresence mode="popLayout">
            {list.map((r, i) => (
              <RequestCard key={r.app_id} r={r} rank={filter === 'top' ? i : undefined} onOpen={() => setDialogGame({ appId: r.app_id, name: r.name })} />
            ))}
          </AnimatePresence>
        </div>
      )}

      <RequestDialog open={!!dialogGame} onClose={() => setDialogGame(null)} game={dialogGame} />
    </div>
  )
}
