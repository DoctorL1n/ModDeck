// The remote catalog: published mod releases and news, read from Supabase with the public key.
// One tiny request checks `catalog_state.revision`; the catalog itself is only downloaded when that
// number changed. The last good catalog is cached on disk, so ModDeck works offline, and a failed
// check never removes anything. Signatures are checked again whenever the cache is read.
import { app, net } from 'electron'
import { promises as fsp } from 'node:fs'
import { join } from 'node:path'
import type { ChangeType, NewsEntry, RemoteState } from '@shared/types'
import { REMOTE_SYNC_INTERVAL_MS } from '@shared/constants'
import { DEFAULT_RULES, parseRelease, type ReleaseRules, type RemoteRelease } from './release'

const SUPABASE_URL = import.meta.env.VITE_SUPABASE_URL
const SUPABASE_KEY = import.meta.env.VITE_SUPABASE_PUBLISHABLE_KEY ?? import.meta.env.VITE_SUPABASE_ANON_KEY
const configured =
  !!SUPABASE_URL && !!SUPABASE_KEY && !SUPABASE_URL.includes('YOUR-PROJECT') && !SUPABASE_KEY.includes('xxxx')

export interface ReleaseRow {
  id: number
  mod_id: string
  version: string
  record: string
  signature: string
  is_published: boolean
  revoked: boolean
}

export interface CatalogCache {
  v: 1
  revision: number
  syncedAt: number
  releases: ReleaseRow[]
  news: unknown[]
}

let cache: CatalogCache | null = null
let releases: RemoteRelease[] = []
let revoked = new Set<string>()
let state: RemoteState = { phase: configured ? 'syncing' : 'disabled', news: [], modsRevision: 0 }
const listeners = new Set<(s: RemoteState) => void>()
let onCatalogChanged: (() => Promise<void>) | null = null

const key = (modId: string, version: string): string => `${modId}@${version}`
const cacheFile = (): string => join(app.getPath('userData'), 'remote-catalog.json')

function set(patch: Partial<RemoteState>): void {
  state = { ...state, ...patch }
  for (const cb of listeners) cb(state)
}

export const getRemoteState = (): RemoteState => state
export function onRemoteState(cb: (s: RemoteState) => void): () => void {
  listeners.add(cb)
  return () => listeners.delete(cb)
}

/** Published, correctly signed releases that aren't revoked. */
export const availableReleases = (): RemoteRelease[] => releases
/** Revoked versions are never loaded, whatever their source. */
export const isRevoked = (modId: string, version: string): boolean => revoked.has(key(modId, version))

/** Tells the app the mod list may have changed (a download finished). */
export function notifyModsChanged(): void {
  set({ modsRevision: state.modsRevision + 1 })
}

const CHANGE_TYPES: ChangeType[] = ['new', 'updated', 'fixed']

/** News isn't signed: it's only text, shown escaped. Anything malformed is dropped. */
export function parseNews(rows: unknown): NewsEntry[] {
  const out: NewsEntry[] = []
  for (const n of Array.isArray(rows) ? rows : []) {
    if (!n || typeof n !== 'object') continue
    const e = n as Record<string, unknown>
    if (!Number.isInteger(e.id) || typeof e.title !== 'string' || !e.title || typeof e.published_at !== 'string') continue
    const changes = (Array.isArray(e.changes) ? e.changes : [])
      .filter((c): c is { type: ChangeType; text: string } => !!c && CHANGE_TYPES.includes(c.type) && typeof c.text === 'string' && c.text.length > 0)
      .slice(0, 50)
      .map((c) => ({ type: c.type, text: c.text.slice(0, 300) }))
    out.push({
      id: e.id as number,
      modId: typeof e.mod_id === 'string' ? e.mod_id : null,
      version: typeof e.version === 'string' ? e.version.slice(0, 20) : null,
      title: e.title.slice(0, 120),
      summary: typeof e.summary === 'string' && e.summary ? e.summary.slice(0, 1000) : null,
      changes,
      publishedAt: e.published_at
    })
  }
  return out.sort((a, b) => b.publishedAt.localeCompare(a.publishedAt))
}

/** Turns cached rows into what the app uses. Rows with a bad signature are ignored. */
export function applyCatalog(c: CatalogCache, rules: ReleaseRules = DEFAULT_RULES): void {
  const next: RemoteRelease[] = []
  const nextRevoked = new Set<string>()
  for (const row of Array.isArray(c.releases) ? c.releases : []) {
    if (!row || typeof row !== 'object' || typeof row.mod_id !== 'string' || typeof row.version !== 'string') continue
    if (row.revoked) {
      nextRevoked.add(key(row.mod_id, row.version))
      continue
    }
    if (!row.is_published) continue
    const r = parseRelease(row, rules)
    if ('error' in r) {
      console.warn(`[remote] ignoring ${row.mod_id} ${row.version}: ${r.error}`)
      continue
    }
    if (r.modId === row.mod_id && r.version === row.version) next.push(r)
  }
  releases = next
  revoked = nextRevoked
  set({ news: parseNews(c.news) })
}

let ready: Promise<void> | null = null
/** Reads the cached catalog once, so the mod list is right from the first frame, offline too. */
export function catalogReady(): Promise<void> {
  ready ??= (async () => {
    try {
      const c = JSON.parse(await fsp.readFile(cacheFile(), 'utf8')) as CatalogCache
      if (c?.v !== 1) return
      cache = c
      applyCatalog(c)
      set({ syncedAt: c.syncedAt })
    } catch {
      // No cache yet, or unreadable: start empty. The next check fills it.
    }
  })()
  return ready
}

async function saveCache(): Promise<void> {
  if (!cache) return
  const file = cacheFile()
  await fsp.mkdir(app.getPath('userData'), { recursive: true })
  await fsp.writeFile(`${file}.tmp`, JSON.stringify(cache))
  await fsp.rename(`${file}.tmp`, file)
}

async function rest<T>(path: string): Promise<T> {
  const res = await net.fetch(`${SUPABASE_URL}/rest/v1/${path}`, {
    headers: { apikey: SUPABASE_KEY!, Accept: 'application/json' },
    cache: 'no-store',
    signal: AbortSignal.timeout(15_000)
  })
  if (!res.ok) throw new Error(`the server answered ${res.status}`)
  return (await res.json()) as T
}

let running: Promise<RemoteState> | null = null

/** Checks Supabase now. Concurrent calls share one check. */
export function syncCatalog(): Promise<RemoteState> {
  if (!configured) return Promise.resolve(state)
  if (running) return running
  running = (async () => {
    await catalogReady()
    set({ phase: 'syncing' })
    try {
      const rows = await rest<{ revision: number }[]>('catalog_state?select=revision&id=eq.1')
      const revision = Number(rows[0]?.revision ?? 0)
      const changed = !cache || cache.revision !== revision
      if (changed) {
        const [rel, news] = await Promise.all([
          rest<ReleaseRow[]>('mod_releases?select=id,mod_id,version,record,signature,is_published,revoked&or=(is_published.eq.true,revoked.eq.true)&order=id'),
          rest<unknown[]>('changelog_entries?select=id,mod_id,version,title,summary,changes,published_at&is_published=eq.true&order=published_at.desc&limit=100')
        ])
        cache = { v: 1, revision, syncedAt: Date.now(), releases: Array.isArray(rel) ? rel : [], news: Array.isArray(news) ? news : [] }
        applyCatalog(cache)
      } else {
        cache!.syncedAt = Date.now()
      }
      await saveCache().catch((err) => console.warn('[remote] could not save the catalog:', err))
      set({ phase: 'ok', syncedAt: cache!.syncedAt, message: undefined, ...(changed ? { modsRevision: state.modsRevision + 1 } : {}) })
      if (changed && onCatalogChanged) void onCatalogChanged().catch((err) => console.warn('[remote] background update failed:', err))
    } catch (err) {
      set({
        phase: 'offline',
        message: `Couldn't reach the ModDeck server (${err instanceof Error ? err.message : String(err)}). Mods downloaded before still work.`
      })
    }
    return state
  })().finally(() => (running = null))
  return running
}

/** Starts the checks: now, then every 30 minutes. `changed` runs after a new catalog arrived. */
export function startRemoteSync(changed: () => Promise<void>): void {
  onCatalogChanged = changed
  if (!configured) return
  void syncCatalog()
  setInterval(() => void syncCatalog(), REMOTE_SYNC_INTERVAL_MS)
}
