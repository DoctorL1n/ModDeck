import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import { AnimatePresence, motion } from 'motion/react'
import { ChevronDown, Download, ExternalLink, Eye, Flame, Loader2, Lock, MessageSquareReply, RefreshCw, Save, ShieldCheck, Trash2 } from 'lucide-react'
import type { AppReport, ModManifest, ModRequest, ModRequestVote, ModStatus, OnlineMod, Report, ReportStatus, RequestStatus } from '@shared/types'
import { Art, Avatar } from './Brand'
import { CATEGORIES } from './ReportDialog'
import { REPORT_STATUS } from './MyReportsDialog'
import { APP_CATEGORIES } from './AppBugDialog'
import { OwnerNews, OwnerReleases } from './OwnerReleases'
import { useLibrary } from '../state/library'
import { useOnline } from '../state/online'
import { useRequests } from '../state/requests'
import { useToast } from '../state/toast'
import { OWNER_ONLY_STATUSES, STATUS_META } from '../lib/health'
import { timeAgo } from '../lib/format'
import { REQUEST_STATUS, REQUEST_STATUSES, steamArt, steamDbUrl, steamStoreUrl } from '../lib/steam'

const MOD_STATUSES: ModStatus[] = ['working', 'testing', 'updating', 'broken']
const REPORT_STATUSES: ReportStatus[] = ['open', 'investigating', 'fixed', 'wont_fix']

function ModEditor({ mod, row, installedBuild }: { mod: ModManifest; row?: OnlineMod; installedBuild?: string }): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const lib = useLibrary()
  const initial = useMemo(
    () => ({
      status: row?.status ?? 'testing',
      build: row?.supported_build ?? mod.supportedBuild ?? '',
      version: row?.mod_version ?? mod.version,
      notes: row?.notes ?? ''
    }),
    [row, mod]
  )
  const [form, setForm] = useState(initial)
  const [saving, setSaving] = useState(false)
  useEffect(() => setForm(initial), [initial])

  const dirty = !row || JSON.stringify(form) !== JSON.stringify(initial)
  const entry = lib.supported.find((e) => e.mod?.id === mod.id)

  const save = async (): Promise<void> => {
    setSaving(true)
    try {
      await online.saveMod({
        id: mod.id,
        name: mod.name,
        game_app_id: mod.game.steamAppId ?? null,
        status: form.status,
        supported_build: form.build.trim() || null,
        mod_version: form.version.trim() || null,
        notes: form.notes.trim() || null
      })
      toast({ tone: 'success', title: 'Mod updated', body: `${mod.name} is now "${STATUS_META[form.status].label}" for everyone.` })
    } catch (err) {
      toast({ tone: 'error', title: 'Save failed', body: err instanceof Error ? err.message : String(err) })
    } finally {
      setSaving(false)
    }
  }

  return (
    <div className="card modrow">
      <div className="modrow-thumb">
        <Art src={entry?.game.art.capsule} title={mod.game.name} />
      </div>
      <div>
        <div className="modrow-title">
          {mod.name}
          {!row && <span className="role-badge">Not published yet</span>}
          {row && <span className="muted" style={{ fontSize: 12, fontWeight: 400 }}>updated {timeAgo(row.updated_at)}</span>}
        </div>
        {!row && (
          <div className="callout gray modrow-note">
            <Eye size={16} />
            <span>
              No status is published for this mod yet, so players see <b>Status not set</b> and anyone can load it (ModDeck 0.3.1 and older show <b>Working</b>). The status
              picked below is only a draft until you click <b>Publish mod status</b>.
            </span>
          </div>
        )}
        <div className="field">
          <label>{row ? 'Status (everyone sees this)' : 'Status to publish'}</label>
          <div className="status-seg">
            {MOD_STATUSES.map((s) => (
              <button
                key={s}
                className={`status-opt tone-${STATUS_META[s].tone} ${form.status === s ? 'active' : ''}`}
                onClick={() => setForm({ ...form, status: s })}
              >
                <span className="dot" /> {STATUS_META[s].label}
              </button>
            ))}
          </div>
          <p className="field-hint">
            {OWNER_ONLY_STATUSES.includes(form.status)
              ? `While it's ${STATUS_META[form.status].label}, only you can load this mod. Everyone else sees why on the game page.`
              : 'Everyone can load this mod.'}
          </p>
        </div>
        <div className="form-row">
          <div className="field">
            <label>Updated for game build</label>
            <div className="input-with-btn">
              <input className="input mono" value={form.build} onChange={(e) => setForm({ ...form, build: e.target.value })} placeholder="e.g. 25989072" />
              {installedBuild && installedBuild !== form.build && (
                <button className="btn" title="Use the build installed on this PC" onClick={() => setForm({ ...form, build: installedBuild })}>
                  <Download size={14} /> Mine ({installedBuild})
                </button>
              )}
            </div>
          </div>
          <div className="field">
            <label>Mod version</label>
            <input className="input mono" value={form.version} onChange={(e) => setForm({ ...form, version: e.target.value })} />
          </div>
        </div>
        <div className="field">
          <label>Note shown on the mod page (optional)</label>
          <input className="input" value={form.notes} onChange={(e) => setForm({ ...form, notes: e.target.value })} placeholder="e.g. Fix for the latest update is coming this weekend" />
        </div>
        <button className="btn primary" disabled={!dirty || saving} onClick={() => void save()}>
          {saving ? <Loader2 size={15} className="spin" /> : <Save size={15} />} {row ? 'Save changes' : 'Publish mod status'}
        </button>
      </div>
    </div>
  )
}

function ReportItem({ report, supportedBuild, fresh, onChange }: { report: Report; supportedBuild?: string | null; fresh: boolean; onChange(r: Report): void }): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const [note, setNote] = useState(report.owner_note ?? '')
  useEffect(() => setNote(report.owner_note ?? ''), [report.owner_note])
  const cat = CATEGORIES.find((c) => c.key === report.category)
  const who = report.reporter?.display_name ?? report.reporter?.username ?? 'Unknown user'
  const buildDiffers = !!supportedBuild && !!report.game_build && report.game_build !== supportedBuild

  const patch = async (p: Partial<Pick<Report, 'status' | 'owner_note'>>): Promise<void> => {
    const prev = report
    onChange({ ...report, ...p })
    try {
      await online.updateReport(report.id, p)
    } catch (err) {
      onChange(prev)
      toast({ tone: 'error', title: 'Update failed', body: err instanceof Error ? err.message : String(err) })
    }
  }

  return (
    <motion.div layout className={`report ${fresh ? 'fresh' : ''}`} initial={{ opacity: 0, y: 12 }} animate={{ opacity: 1, y: 0 }} exit={{ opacity: 0, scale: 0.97 }}>
      <div className="report-head">
        <Avatar url={report.reporter?.avatar_url} name={who} />
        <span className="who">{who}</span>
        <span className="muted">{timeAgo(report.created_at)}</span>
        <span className="meta-chip">{report.mod_id}</span>
        {cat && (
          <span className="meta-chip">
            <cat.Icon size={12} /> {cat.label}
          </span>
        )}
        {report.feature && <span className="meta-chip">{report.feature}</span>}
      </div>
      <div className="report-msg">{report.message}</div>
      <div className="meta-chips" style={{ marginBottom: 12 }}>
        <span className={`meta-chip ${buildDiffers ? 'amber' : ''}`} title={buildDiffers ? `Mod is set to build ${supportedBuild}` : undefined}>
          Game build {report.game_build ?? '?'}
          {buildDiffers && ' (not the supported build)'}
        </span>
        <span className="meta-chip">Mod v{report.mod_version ?? '?'}</span>
        <span className="meta-chip">ModDeck v{report.loader_version ?? '?'}</span>
      </div>
      <div className="report-foot">
        {REPORT_STATUSES.map((s) => (
          <button
            key={s}
            className={`status-opt small tone-${REPORT_STATUS[s].tone} ${report.status === s ? 'active' : ''}`}
            onClick={() => report.status !== s && void patch({ status: s })}
          >
            {REPORT_STATUS[s].label}
          </button>
        ))}
        <input
          className="input"
          placeholder="Reply to the reporter (they see this in My reports)"
          value={note}
          onChange={(e) => setNote(e.target.value)}
          onKeyDown={(e) => e.key === 'Enter' && (e.target as HTMLInputElement).blur()}
          onBlur={() => note.trim() !== (report.owner_note ?? '') && void patch({ owner_note: note.trim() || null })}
        />
        <MessageSquareReply size={15} className="muted" />
      </div>
    </motion.div>
  )
}

// ---------------------------------------------------------------- mod requests

function RequestRow({ r }: { r: ModRequest }): React.JSX.Element {
  const req = useRequests()
  const lib = useLibrary()
  const toast = useToast()
  const [note, setNote] = useState(r.owner_note ?? '')
  const [votes, setVotes] = useState<ModRequestVote[] | null>(null)
  const [open, setOpen] = useState(false)
  useEffect(() => setNote(r.owner_note ?? ''), [r.owner_note])
  const installed = lib.scan?.games.find((g) => g.appId === r.app_id)

  const patch = async (p: Partial<Pick<ModRequest, 'status' | 'owner_note'>>): Promise<void> => {
    try {
      await req.updateRequest(r.app_id, p)
    } catch (err) {
      toast({ tone: 'error', title: 'Update failed', body: err instanceof Error ? err.message : String(err) })
    }
  }

  const toggleVotes = async (): Promise<void> => {
    const next = !open
    setOpen(next)
    if (next) {
      try {
        setVotes(await req.listVotes(r.app_id))
      } catch (err) {
        toast({ tone: 'error', title: "Couldn't load votes", body: err instanceof Error ? err.message : String(err) })
      }
    }
  }

  const remove = async (): Promise<void> => {
    if (!window.confirm(`Delete the request for ${r.name} and all ${r.votes} votes? This can't be undone.`)) return
    try {
      await req.deleteRequest(r.app_id)
      toast({ tone: 'info', title: 'Request deleted', body: r.name })
    } catch (err) {
      toast({ tone: 'error', title: 'Delete failed', body: err instanceof Error ? err.message : String(err) })
    }
  }

  return (
    <motion.div layout className="card modrow" initial={{ opacity: 0, y: 12 }} animate={{ opacity: 1, y: 0 }} exit={{ opacity: 0, scale: 0.97 }}>
      <div className="modrow-thumb">
        <Art src={steamArt(r.app_id, 'capsule')} title={r.name} />
      </div>
      <div style={{ minWidth: 0 }}>
        <div className="modrow-title">
          {r.name}
          <span className="req-pill">
            <Flame size={13} /> {r.votes}
          </span>
          <span className="muted" style={{ fontSize: 12, fontWeight: 400 }}>
            requested {timeAgo(r.created_at)}
          </span>
          {installed && <span className="role-badge">On this PC{installed.engine ? ` · ${installed.engine}` : ''}</span>}
          <span className="grow" />
          <span className="link" style={{ fontSize: 12, fontWeight: 500 }} onClick={() => void window.moddeck.openExternal(steamStoreUrl(r.app_id))}>
            Steam <ExternalLink size={11} />
          </span>
          <span className="link" style={{ fontSize: 12, fontWeight: 500 }} onClick={() => void window.moddeck.openExternal(steamDbUrl(r.app_id))}>
            SteamDB <ExternalLink size={11} />
          </span>
        </div>
        <div className="status-seg" style={{ marginBottom: 10 }}>
          {REQUEST_STATUSES.map((s) => (
            <button
              key={s}
              className={`status-opt small tone-${REQUEST_STATUS[s].tone} ${r.status === s ? 'active' : ''}`}
              onClick={() => r.status !== s && void patch({ status: s })}
            >
              {REQUEST_STATUS[s].label}
            </button>
          ))}
        </div>
        <div className="report-foot">
          <input
            className="input"
            placeholder="Public note shown on the request (e.g. “Starting after the IN HEAT mod”)"
            maxLength={500}
            value={note}
            onChange={(e) => setNote(e.target.value)}
            onKeyDown={(e) => e.key === 'Enter' && (e.target as HTMLInputElement).blur()}
            onBlur={() => note.trim() !== (r.owner_note ?? '') && void patch({ owner_note: note.trim() || null })}
          />
          <button className="btn sm" onClick={() => void toggleVotes()}>
            {r.votes} {r.votes === 1 ? 'vote' : 'votes'}
            <motion.span animate={{ rotate: open ? 180 : 0 }} style={{ display: 'flex' }}>
              <ChevronDown size={13} />
            </motion.span>
          </button>
          <button className="btn sm danger" title="Delete request (spam)" onClick={() => void remove()}>
            <Trash2 size={13} />
          </button>
        </div>
        <AnimatePresence initial={false}>
          {open && (
            <motion.div className="voters" initial={{ opacity: 0, height: 0 }} animate={{ opacity: 1, height: 'auto' }} exit={{ opacity: 0, height: 0 }}>
              {!votes && <Loader2 size={16} className="spin muted" />}
              {votes?.length === 0 && <span className="muted">No votes.</span>}
              {votes?.map((v) => {
                const who = v.voter?.display_name ?? v.voter?.username ?? 'Unknown user'
                return (
                  <div key={v.user_id} className="voter">
                    <Avatar url={v.voter?.avatar_url} name={who} />
                    <div>
                      <div>
                        <b>{who}</b> <span className="muted">{timeAgo(v.created_at)}</span>
                      </div>
                      {v.message ? <div className="voter-msg">{v.message}</div> : <div className="muted">No message</div>}
                    </div>
                  </div>
                )
              })}
            </motion.div>
          )}
        </AnimatePresence>
      </div>
    </motion.div>
  )
}

function OwnerRequests(): React.JSX.Element {
  const req = useRequests()
  const [filter, setFilter] = useState<RequestStatus | 'all'>('open')
  const list = req.requests.filter((r) => filter === 'all' || r.status === filter)
  return (
    <div className="owner-section">
      <div className="filters">
        <div className="chips">
          {([...REQUEST_STATUSES, 'all'] as const).map((s) => (
            <button key={s} className={`chip ${filter === s ? 'active' : ''}`} onClick={() => setFilter(s)}>
              {filter === s && <motion.span layoutId="owner-req-chip" className="chip-pill" />}
              <span>
                {s === 'all' ? 'All' : REQUEST_STATUS[s].label} <em>{s === 'all' ? req.requests.length : req.requests.filter((r) => r.status === s).length}</em>
              </span>
            </button>
          ))}
        </div>
      </div>
      {list.length === 0 && <div className="empty-state">No requests here.</div>}
      <div className="stack">
        <AnimatePresence mode="popLayout">
          {list.map((r) => (
            <RequestRow key={r.app_id} r={r} />
          ))}
        </AnimatePresence>
      </div>
    </div>
  )
}

// ---------------------------------------------------------------- ModDeck bug reports

function AppBugItem({ report, fresh, onChange }: { report: AppReport; fresh: boolean; onChange(r: AppReport): void }): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const [note, setNote] = useState(report.owner_note ?? '')
  useEffect(() => setNote(report.owner_note ?? ''), [report.owner_note])
  const cat = APP_CATEGORIES.find((c) => c.key === report.category)
  const who = report.reporter?.display_name ?? report.reporter?.username ?? 'Unknown user'

  const patch = async (p: Partial<Pick<AppReport, 'status' | 'owner_note'>>): Promise<void> => {
    const prev = report
    onChange({ ...report, ...p })
    try {
      await online.updateAppReport(report.id, p)
    } catch (err) {
      onChange(prev)
      toast({ tone: 'error', title: 'Update failed', body: err instanceof Error ? err.message : String(err) })
    }
  }

  return (
    <motion.div layout className={`report ${fresh ? 'fresh' : ''}`} initial={{ opacity: 0, y: 12 }} animate={{ opacity: 1, y: 0 }} exit={{ opacity: 0, scale: 0.97 }}>
      <div className="report-head">
        <Avatar url={report.reporter?.avatar_url} name={who} />
        <span className="who">{who}</span>
        <span className="muted">{timeAgo(report.created_at)}</span>
        {cat && (
          <span className="meta-chip">
            <cat.Icon size={12} /> {cat.label}
          </span>
        )}
        {report.screen && <span className="meta-chip">{report.screen}</span>}
      </div>
      <div className="report-msg">{report.message}</div>
      <div className="meta-chips" style={{ marginBottom: 12 }}>
        <span className="meta-chip">ModDeck v{report.app_version ?? '?'}</span>
        <span className="meta-chip">{report.os_version ?? 'Unknown OS'}</span>
      </div>
      <div className="report-foot">
        {REPORT_STATUSES.map((s) => (
          <button
            key={s}
            className={`status-opt small tone-${REPORT_STATUS[s].tone} ${report.status === s ? 'active' : ''}`}
            onClick={() => report.status !== s && void patch({ status: s })}
          >
            {REPORT_STATUS[s].label}
          </button>
        ))}
        <input
          className="input"
          placeholder="Reply to the reporter (they see this in My reports)"
          value={note}
          onChange={(e) => setNote(e.target.value)}
          onKeyDown={(e) => e.key === 'Enter' && (e.target as HTMLInputElement).blur()}
          onBlur={() => note.trim() !== (report.owner_note ?? '') && void patch({ owner_note: note.trim() || null })}
        />
        <MessageSquareReply size={15} className="muted" />
      </div>
    </motion.div>
  )
}

function OwnerAppBugs(): React.JSX.Element {
  const online = useOnline()
  const toast = useToast()
  const [reports, setReports] = useState<AppReport[] | null>(null)
  const [filter, setFilter] = useState<ReportStatus | 'all'>('open')
  const seen = useRef<Set<number> | null>(null)
  const [fresh, setFresh] = useState<Set<number>>(new Set())

  useEffect(() => {
    online.listAppReports().then(
      (list) => {
        if (seen.current) {
          const added = list.filter((r) => !seen.current!.has(r.id)).map((r) => r.id)
          if (added.length) setFresh(new Set(added))
        }
        seen.current = new Set(list.map((r) => r.id))
        setReports(list)
      },
      (err: Error) => toast({ tone: 'error', title: "Couldn't load bug reports", body: err.message })
    )
  }, [online.listAppReports, online.appReportsVersion, toast])

  const list = (reports ?? []).filter((r) => filter === 'all' || r.status === filter)
  return (
    <div className="owner-section">
      <div className="filters">
        <div className="chips">
          {(['open', 'investigating', 'fixed', 'wont_fix', 'all'] as const).map((s) => (
            <button key={s} className={`chip ${filter === s ? 'active' : ''}`} onClick={() => setFilter(s)}>
              {filter === s && <motion.span layoutId="owner-bug-chip" className="chip-pill" />}
              <span>{s === 'all' ? 'All' : REPORT_STATUS[s].label}</span>
            </button>
          ))}
        </div>
      </div>
      {!reports && (
        <div className="empty-state">
          <Loader2 className="spin" />
        </div>
      )}
      {reports && list.length === 0 && <div className="empty-state">No ModDeck bugs here. 🎉</div>}
      <div className="reports">
        <AnimatePresence mode="popLayout">
          {list.map((r) => (
            <AppBugItem
              key={r.id}
              report={r}
              fresh={fresh.has(r.id)}
              onChange={(next) => setReports((all) => (all ?? []).map((x) => (x.id === next.id ? next : x)))}
            />
          ))}
        </AnimatePresence>
      </div>
    </div>
  )
}

type OwnerTab = 'reports' | 'requests' | 'bugs' | 'releases' | 'news'

export function OwnerPanel(): React.JSX.Element {
  const online = useOnline()
  const lib = useLibrary()
  const req = useRequests()
  const toast = useToast()
  const [tab, setTab] = useState<OwnerTab>('reports')
  const [reports, setReports] = useState<Report[] | null>(null)
  const [loading, setLoading] = useState(false)
  const [statusFilter, setStatusFilter] = useState<ReportStatus | 'all'>('open')
  const [modFilter, setModFilter] = useState('all')
  const seen = useRef<Set<number> | null>(null)
  const [fresh, setFresh] = useState<Set<number>>(new Set())

  const load = useCallback(async () => {
    setLoading(true)
    try {
      const list = await online.listReports()
      if (seen.current) {
        const added = list.filter((r) => !seen.current!.has(r.id)).map((r) => r.id)
        if (added.length) setFresh(new Set(added))
      }
      seen.current = new Set(list.map((r) => r.id))
      setReports(list)
    } catch (err) {
      toast({ tone: 'error', title: "Couldn't load reports", body: err instanceof Error ? err.message : String(err) })
    } finally {
      setLoading(false)
    }
  }, [online.listReports, toast])

  useEffect(() => {
    if (online.isOwner) void load()
  }, [online.isOwner, online.reportsVersion, load])

  const filtered = useMemo(
    () => (reports ?? []).filter((r) => (statusFilter === 'all' || r.status === statusFilter) && (modFilter === 'all' || r.mod_id === modFilter)),
    [reports, statusFilter, modFilter]
  )

  if (!online.isOwner) {
    return (
      <div className="owner-page">
        <div className="empty-state">
          <Lock size={22} />
          <p>Only the owner can open this panel.</p>
        </div>
      </div>
    )
  }

  const count = (s: ReportStatus): number => (reports ?? []).filter((r) => r.status === s).length
  const onCurrentBuild = (reports ?? []).filter((r) => r.status === 'open' && r.game_build && r.game_build === online.mods[r.mod_id]?.supported_build).length
  const newRequests = req.requests.filter((r) => r.status === 'open').length
  const stats = [
    { n: reports ? count('open') : null, l: 'Open mod reports', tone: 'tone-blue' },
    { n: reports ? onCurrentBuild : null, l: 'Open on the supported build', tone: 'tone-red' },
    { n: online.openAppReportCount, l: 'Open ModDeck bugs', tone: 'tone-amber' },
    { n: newRequests, l: 'New mod requests', tone: 'tone-violet' }
  ]
  const tabs: { key: OwnerTab; label: string; count: number }[] = [
    { key: 'reports', label: 'Mods & reports', count: reports ? count('open') : 0 },
    { key: 'requests', label: 'Mod requests', count: newRequests },
    { key: 'bugs', label: 'ModDeck bugs', count: online.openAppReportCount },
    { key: 'releases', label: 'Releases', count: 0 },
    { key: 'news', label: 'News', count: 0 }
  ]

  return (
    <div className="owner-page">
      <div className="owner-head">
        <ShieldCheck size={26} className="tone-blue" />
        <h1>Owner Panel</h1>
        <span className="live">
          <span className="dot pulse" /> Live
        </span>
        <div style={{ flex: 1 }} />
        <button className="btn" onClick={() => void load()} disabled={loading}>
          <RefreshCw size={15} className={loading ? 'spin' : ''} /> Refresh
        </button>
      </div>

      <div className="stats">
        {stats.map((s, i) => (
          <motion.div key={s.l} className="statcard" initial={{ opacity: 0, y: 12 }} animate={{ opacity: 1, y: 0, transition: { delay: i * 0.05 } }}>
            <div className={`n ${s.tone}`}>{s.n ?? '–'}</div>
            <div className="l">{s.l}</div>
          </motion.div>
        ))}
      </div>

      <div className="owner-tabs">
        {tabs.map((t) => (
          <button key={t.key} className={`owner-tab ${tab === t.key ? 'active' : ''}`} onClick={() => setTab(t.key)}>
            {t.label}
            {t.count > 0 && <span className="count-pill">{t.count}</span>}
            {tab === t.key && <motion.span layoutId="owner-tab-underline" className="owner-tab-underline" transition={{ type: 'spring', stiffness: 500, damping: 38 }} />}
          </button>
        ))}
      </div>

      {tab === 'requests' && <OwnerRequests />}
      {tab === 'bugs' && <OwnerAppBugs />}
      {tab === 'releases' && <OwnerReleases />}
      {tab === 'news' && <OwnerNews />}
      {tab === 'reports' && (
      <>
      <div className="owner-section">
        <h2>Mods</h2>
        <div className="stack">
          {lib.mods.map((m) => (
            <ModEditor
              key={m.id}
              mod={m}
              row={online.mods[m.id]}
              installedBuild={lib.supported.find((e) => e.mod?.id === m.id)?.game.buildId}
            />
          ))}
        </div>
      </div>

      <div className="owner-section">
        <h2>Problem reports</h2>
        <div className="filters">
          <div className="chips">
            {(['open', 'investigating', 'fixed', 'wont_fix', 'all'] as const).map((s) => (
              <button key={s} className={`chip ${statusFilter === s ? 'active' : ''}`} onClick={() => setStatusFilter(s)}>
                {statusFilter === s && <motion.span layoutId="owner-chip" className="chip-pill" />}
                <span>{s === 'all' ? 'All' : REPORT_STATUS[s].label}</span>
              </button>
            ))}
          </div>
          <select className="select" value={modFilter} onChange={(e) => setModFilter(e.target.value)}>
            <option value="all">All mods</option>
            {lib.mods.map((m) => (
              <option key={m.id} value={m.id}>
                {m.name}
              </option>
            ))}
          </select>
        </div>
        {reports && filtered.length === 0 && <div className="empty-state">No reports here. 🎉</div>}
        <div className="reports">
          <AnimatePresence mode="popLayout">
            {filtered.map((r) => (
              <ReportItem
                key={r.id}
                report={r}
                fresh={fresh.has(r.id)}
                supportedBuild={online.mods[r.mod_id]?.supported_build}
                onChange={(next) => setReports((list) => (list ?? []).map((x) => (x.id === next.id ? next : x)))}
              />
            ))}
          </AnimatePresence>
        </div>
      </div>
      </>
      )}
    </div>
  )
}
