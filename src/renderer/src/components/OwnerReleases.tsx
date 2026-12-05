// Owner Panel tabs for remote content: mod releases (import, publish, roll back, revoke) and news.
// Every write here goes through the owner's Discord session; the database refuses them for anyone
// else. A release can only be imported after ModDeck checked its signature and the file on GitHub.
import { useCallback, useEffect, useMemo, useRef, useState } from 'react'
import { Ban, FileUp, Loader2, Pencil, Plus, RotateCcw, Save, Send, Trash2, Undo2, X } from 'lucide-react'
import type { ChangeType, ChangelogRow, ModReleaseRow, NewsChange, ReleaseCheck } from '@shared/types'
import { compareVersions } from '@shared/version'
import { supabase } from '../lib/supabase'
import { useLibrary } from '../state/library'
import { useRemote } from '../state/remote'
import { useToast } from '../state/toast'
import { formatBytes, timeAgo } from '../lib/format'
import { CHANGE_LABEL } from './NewsPanel'

const errText = (e: unknown): string => (e instanceof Error ? e.message : String(e))

function ReleaseState({ row }: { row: ModReleaseRow }): React.JSX.Element {
  if (row.revoked) return <span className="meta-chip red">Revoked</span>
  if (row.is_published) return <span className="meta-chip green">Published</span>
  return <span className="meta-chip">Draft</span>
}

export function OwnerReleases(): React.JSX.Element {
  const toast = useToast()
  const remote = useRemote()
  const lib = useLibrary()
  const fileInput = useRef<HTMLInputElement>(null)
  const [rows, setRows] = useState<ModReleaseRow[] | null>(null)
  const [checking, setChecking] = useState(false)
  const [check, setCheck] = useState<ReleaseCheck | null>(null)
  const [busy, setBusy] = useState<number | 'add' | null>(null)

  const load = useCallback(async () => {
    if (!supabase) return
    const { data, error } = await supabase
      .from('mod_releases')
      .select('id,mod_id,version,file_size,sha256,file_url,is_published,revoked,created_at,published_at')
      .order('created_at', { ascending: false })
    if (error) toast({ tone: 'error', title: "Couldn't load releases", body: error.message })
    else setRows((data ?? []) as ModReleaseRow[])
  }, [toast])
  useEffect(() => {
    void load()
  }, [load])

  // The owner's own ModDeck picks the change up right away; players at their next check.
  const afterChange = async (): Promise<void> => {
    await load()
    await remote.refresh()
  }

  const pick = async (file: File): Promise<void> => {
    setChecking(true)
    setCheck(null)
    try {
      setCheck(await window.moddeck.remote.checkRelease(await file.text()))
    } catch (e) {
      setCheck({ ok: false, message: errText(e) })
    } finally {
      setChecking(false)
    }
  }

  const add = async (publish: boolean): Promise<void> => {
    const r = check?.release
    if (!r || !supabase) return
    setBusy('add')
    try {
      // A release needs its mod's row (status, supported build). A new mod starts as "testing";
      // an existing row is left as it is.
      const { error: modError } = await supabase
        .from('mods')
        .upsert({ id: r.modId, name: r.name, game_app_id: r.gameAppId, mod_version: r.version, status: 'testing' }, { onConflict: 'id', ignoreDuplicates: true })
      if (modError) throw new Error(modError.message)
      const { error } = await supabase.from('mod_releases').insert({
        record: r.record,
        signature: r.signature,
        mod_id: r.modId,
        version: r.version,
        file_url: r.url,
        file_size: r.size,
        sha256: r.sha256,
        is_published: publish
      })
      if (error) throw new Error(error.code === '23505' ? `${r.name} ${r.version} was already added.` : error.message)
      toast({
        tone: 'success',
        title: publish ? 'Release published' : 'Release added as a draft',
        body: publish ? `Players get ${r.name} ${r.version} at their next check: startup, every 30 minutes, or Rescan.` : 'Publish it from the list when you are ready.'
      })
      setCheck(null)
      await afterChange()
    } catch (e) {
      toast({ tone: 'error', title: "Couldn't add the release", body: errText(e) })
    } finally {
      setBusy(null)
    }
  }

  const change = async (row: ModReleaseRow, patch: Partial<Pick<ModReleaseRow, 'is_published' | 'revoked'>>, question?: string): Promise<void> => {
    if (!supabase || (question && !window.confirm(question))) return
    setBusy(row.id)
    const { error } = await supabase.from('mod_releases').update(patch).eq('id', row.id)
    setBusy(null)
    if (error) toast({ tone: 'error', title: 'Change failed', body: error.message })
    else await afterChange()
  }

  const remove = async (row: ModReleaseRow): Promise<void> => {
    if (!supabase || !window.confirm(`Delete the draft ${row.mod_id} ${row.version}? The file on GitHub stays.`)) return
    setBusy(row.id)
    const { error } = await supabase.from('mod_releases').delete().eq('id', row.id)
    setBusy(null)
    if (error) toast({ tone: 'error', title: 'Delete failed', body: error.message })
    else await afterChange()
  }

  const byMod = useMemo(() => {
    const groups = new Map<string, ModReleaseRow[]>()
    for (const r of rows ?? []) groups.set(r.mod_id, [...(groups.get(r.mod_id) ?? []), r])
    for (const list of groups.values()) list.sort((a, b) => compareVersions(b.version, a.version))
    return [...groups.entries()]
  }, [rows])
  const modName = (id: string): string => lib.mods.find((m) => m.id === id)?.name ?? id
  const rel = check?.release

  return (
    <div className="owner-section">
      <h2>Mod releases</h2>
      <p className="muted" style={{ marginTop: -4 }}>
        Build the mod, run <code className="mono">node scripts/publish-mod.cjs &lt;mod id&gt;</code>, attach the DLL to a release in DoctorL1n/ModDeck-mods,
        then import the <code className="mono">release.json</code> here. ModDeck checks the signature and the file on GitHub before anything is added.
      </p>
      <div style={{ display: 'flex', gap: 8, margin: '12px 0 16px' }}>
        <button className="btn primary" disabled={checking} onClick={() => fileInput.current?.click()}>
          {checking ? <Loader2 size={15} className="spin" /> : <FileUp size={15} />} {checking ? 'Checking…' : 'Import release.json'}
        </button>
        <input
          ref={fileInput}
          type="file"
          accept=".json,application/json"
          hidden
          onChange={(e) => {
            const f = e.target.files?.[0]
            e.target.value = ''
            if (f) void pick(f)
          }}
        />
      </div>

      {check && (
        <div className="card release-check">
          <div className={`callout ${check.ok ? 'blue' : 'red'}`}>
            <span>{check.message}</span>
          </div>
          {rel && (
            <>
              <dl>
                <dt>Mod</dt>
                <dd>
                  {rel.name} <span className="muted">({rel.modId})</span>
                </dd>
                <dt>Version</dt>
                <dd>{rel.version}</dd>
                <dt>File</dt>
                <dd>{formatBytes(rel.size)}</dd>
                <dt>SHA-256</dt>
                <dd className="mono">{rel.sha256}</dd>
                <dt>Download</dt>
                <dd className="mono">{rel.url}</dd>
                <dt>Needs ModDeck</dt>
                <dd>{rel.minAppVersion} or newer</dd>
              </dl>
              <div style={{ display: 'flex', gap: 8, justifyContent: 'flex-end' }}>
                <button className="btn" onClick={() => setCheck(null)}>
                  <X size={15} /> Cancel
                </button>
                <button className="btn" disabled={busy === 'add'} onClick={() => void add(false)}>
                  <Save size={15} /> Add as draft
                </button>
                <button className="btn primary" disabled={busy === 'add'} onClick={() => void add(true)}>
                  <Send size={15} /> Add and publish
                </button>
              </div>
            </>
          )}
        </div>
      )}

      {rows && rows.length === 0 && <div className="empty-state">No remote releases yet. Mods in the installer still work as before.</div>}
      {byMod.map(([modId, list]) => {
        const live = list.find((r) => r.is_published && !r.revoked)
        return (
          <div key={modId} className="release-mod">
            <h3>
              {modName(modId)} <span className="muted">· players get {live ? `v${live.version}` : 'the copy in the installer'}</span>
            </h3>
            {list.map((r) => (
              <div key={r.id} className="release-row">
                <span className="ver">v{r.version}</span>
                <ReleaseState row={r} />
                <span className="when">
                  {formatBytes(r.file_size)} · added {timeAgo(r.created_at)}
                  {r.published_at ? ` · published ${timeAgo(r.published_at)}` : ''}
                </span>
                {r.revoked ? (
                  <button className="btn sm" disabled={busy === r.id} onClick={() => void change(r, { revoked: false })}>
                    <Undo2 size={14} /> Un-revoke
                  </button>
                ) : r.is_published ? (
                  <>
                    <button
                      className="btn sm"
                      disabled={busy === r.id}
                      title="Roll back: players go back to the previous published version"
                      onClick={() => void change(r, { is_published: false }, `Unpublish ${modName(modId)} ${r.version}? Players go back to the previous published version (or the installer's copy) at their next check.`)}
                    >
                      <RotateCcw size={14} /> Unpublish
                    </button>
                    <button
                      className="btn sm danger"
                      disabled={busy === r.id}
                      title="ModDeck refuses to load this version, even copies players already downloaded"
                      onClick={() => void change(r, { revoked: true }, `Revoke ${modName(modId)} ${r.version}? ModDeck will refuse to load this version, even copies players already downloaded. Use it for a harmful or badly broken release.`)}
                    >
                      <Ban size={14} /> Revoke
                    </button>
                  </>
                ) : (
                  <>
                    <button className="btn sm primary" disabled={busy === r.id} onClick={() => void change(r, { is_published: true })}>
                      <Send size={14} /> Publish
                    </button>
                    <button className="btn sm danger" disabled={busy === r.id} title="Delete this draft" onClick={() => void remove(r)}>
                      <Trash2 size={14} />
                    </button>
                  </>
                )}
              </div>
            ))}
          </div>
        )
      })}
    </div>
  )
}

// ---- News ----------------------------------------------------------------------

interface Draft {
  id?: number
  title: string
  summary: string
  modId: string
  version: string
  changes: NewsChange[]
  published: boolean
}

const EMPTY: Draft = { title: '', summary: '', modId: '', version: '', changes: [{ type: 'new', text: '' }], published: false }
const TYPES: ChangeType[] = ['new', 'updated', 'fixed']

export function OwnerNews(): React.JSX.Element {
  const toast = useToast()
  const remote = useRemote()
  const lib = useLibrary()
  const [rows, setRows] = useState<ChangelogRow[] | null>(null)
  const [draft, setDraft] = useState<Draft | null>(null)
  const [busy, setBusy] = useState(false)

  const load = useCallback(async () => {
    if (!supabase) return
    const { data, error } = await supabase.from('changelog_entries').select('*').order('created_at', { ascending: false })
    if (error) toast({ tone: 'error', title: "Couldn't load news", body: error.message })
    else setRows((data ?? []) as ChangelogRow[])
  }, [toast])
  useEffect(() => {
    void load()
  }, [load])

  const afterChange = async (): Promise<void> => {
    await load()
    await remote.refresh()
  }

  const save = async (publish: boolean): Promise<void> => {
    if (!supabase || !draft) return
    const body = {
      title: draft.title.trim(),
      summary: draft.summary.trim() || null,
      mod_id: draft.modId || null,
      version: draft.version.trim() || null,
      changes: draft.changes.filter((c) => c.text.trim()).map((c) => ({ type: c.type, text: c.text.trim() })),
      is_published: publish
    }
    if (!body.title) {
      toast({ tone: 'error', title: 'Add a title first' })
      return
    }
    setBusy(true)
    const { error } = draft.id
      ? await supabase.from('changelog_entries').update(body).eq('id', draft.id)
      : await supabase.from('changelog_entries').insert(body)
    setBusy(false)
    if (error) {
      toast({ tone: 'error', title: 'Save failed', body: error.message })
      return
    }
    toast({ tone: 'success', title: publish ? 'News published' : 'Draft saved', body: publish ? 'Players see it at their next check.' : undefined })
    setDraft(null)
    await afterChange()
  }

  const setPublished = async (row: ChangelogRow, published: boolean): Promise<void> => {
    if (!supabase) return
    const { error } = await supabase.from('changelog_entries').update({ is_published: published }).eq('id', row.id)
    if (error) toast({ tone: 'error', title: 'Change failed', body: error.message })
    else await afterChange()
  }

  const remove = async (row: ChangelogRow): Promise<void> => {
    if (!supabase || !window.confirm(`Delete "${row.title}"? This can't be undone.`)) return
    const { error } = await supabase.from('changelog_entries').delete().eq('id', row.id)
    if (error) toast({ tone: 'error', title: 'Delete failed', body: error.message })
    else await afterChange()
  }

  const edit = (row: ChangelogRow): void =>
    setDraft({
      id: row.id,
      title: row.title,
      summary: row.summary ?? '',
      modId: row.mod_id ?? '',
      version: row.version ?? '',
      changes: row.changes.length ? row.changes : [{ type: 'new', text: '' }],
      published: row.is_published
    })

  // Notes from the mod's own changelog for that version, to start from.
  const modNotes = draft?.modId ? (lib.mods.find((m) => m.id === draft.modId)?.changelog?.find((c) => c.version === draft.version.trim())?.notes ?? []) : []
  const setChange = (i: number, patch: Partial<NewsChange>): void =>
    setDraft((d) => (d ? { ...d, changes: d.changes.map((c, j) => (j === i ? { ...c, ...patch } : c)) } : d))
  const modName = (id: string | null): string => (id ? (lib.mods.find((m) => m.id === id)?.name ?? id) : 'ModDeck')

  return (
    <div className="owner-section">
      <h2>News</h2>
      <p className="muted" style={{ marginTop: -4 }}>
        Entries appear in every player's bell at the top, with a badge until they open it.
      </p>
      {!draft && (
        <button className="btn primary" style={{ margin: '12px 0 16px' }} onClick={() => setDraft(EMPTY)}>
          <Plus size={15} /> New entry
        </button>
      )}

      {draft && (
        <div className="card" style={{ margin: '12px 0 18px' }}>
          <div className="field">
            <label>Title</label>
            <input className="input" maxLength={120} value={draft.title} onChange={(e) => setDraft({ ...draft, title: e.target.value })} placeholder="Sex-Pop Demon Hunters mod 0.1.1" />
          </div>
          <div className="form-row">
            <div className="field">
              <label>Mod (optional)</label>
              <select className="select" value={draft.modId} onChange={(e) => setDraft({ ...draft, modId: e.target.value })}>
                <option value="">ModDeck itself</option>
                {lib.mods.map((m) => (
                  <option key={m.id} value={m.id}>
                    {m.name}
                  </option>
                ))}
              </select>
            </div>
            <div className="field">
              <label>Version (optional)</label>
              <input className="input" maxLength={20} value={draft.version} onChange={(e) => setDraft({ ...draft, version: e.target.value })} placeholder="0.1.1" />
            </div>
          </div>
          <div className="field">
            <label>Summary (optional)</label>
            <textarea className="textarea" maxLength={1000} style={{ minHeight: 70 }} value={draft.summary} onChange={(e) => setDraft({ ...draft, summary: e.target.value })} />
          </div>
          <div className="field">
            <label>Changes</label>
            {draft.changes.map((c, i) => (
              <div key={i} className="change-row">
                <select className="select" value={c.type} onChange={(e) => setChange(i, { type: e.target.value as ChangeType })}>
                  {TYPES.map((t) => (
                    <option key={t} value={t}>
                      {CHANGE_LABEL[t]}
                    </option>
                  ))}
                </select>
                <input className="input" maxLength={300} value={c.text} onChange={(e) => setChange(i, { text: e.target.value })} />
                <button className="icon-btn" title="Remove" onClick={() => setDraft({ ...draft, changes: draft.changes.filter((_, j) => j !== i) })}>
                  <X size={15} />
                </button>
              </div>
            ))}
            <div style={{ display: 'flex', gap: 8 }}>
              <button className="btn sm" disabled={draft.changes.length >= 50} onClick={() => setDraft({ ...draft, changes: [...draft.changes, { type: 'new', text: '' }] })}>
                <Plus size={14} /> Add a change
              </button>
              {modNotes.length > 0 && (
                <button className="btn sm" onClick={() => setDraft({ ...draft, changes: modNotes.slice(0, 50).map((text) => ({ type: 'new', text: text.slice(0, 300) })) })}>
                  Use the mod's changelog for {draft.version.trim()}
                </button>
              )}
            </div>
          </div>
          <div style={{ display: 'flex', gap: 8, justifyContent: 'flex-end' }}>
            <button className="btn" onClick={() => setDraft(null)}>
              <X size={15} /> Cancel
            </button>
            <button className="btn" disabled={busy} onClick={() => void save(false)}>
              <Save size={15} /> {draft.published ? 'Unpublish and save' : 'Save draft'}
            </button>
            <button className="btn primary" disabled={busy} onClick={() => void save(true)}>
              <Send size={15} /> {draft.published ? 'Save' : 'Publish'}
            </button>
          </div>
        </div>
      )}

      {rows && rows.length === 0 && !draft && <div className="empty-state">No news yet.</div>}
      {rows?.map((r) => (
        <div key={r.id} className="release-row">
          <span className="ver" style={{ minWidth: 0, flex: 1 }}>
            {r.title}
          </span>
          {r.is_published ? <span className="meta-chip green">Published</span> : <span className="meta-chip">Draft</span>}
          <span className="when" style={{ flex: 'none' }}>
            {modName(r.mod_id)}
            {r.version ? ` ${r.version}` : ''} · {timeAgo(r.published_at ?? r.created_at)}
          </span>
          <button className="btn sm" title="Edit" onClick={() => edit(r)}>
            <Pencil size={14} />
          </button>
          {r.is_published ? (
            <button className="btn sm" onClick={() => void setPublished(r, false)}>
              <RotateCcw size={14} /> Unpublish
            </button>
          ) : (
            <button className="btn sm primary" onClick={() => void setPublished(r, true)}>
              <Send size={14} /> Publish
            </button>
          )}
          <button className="btn sm danger" title="Delete" onClick={() => void remove(r)}>
            <Trash2 size={14} />
          </button>
        </div>
      ))}
    </div>
  )
}
