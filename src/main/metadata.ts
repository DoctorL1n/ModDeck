import { app, net } from 'electron'
import { promises as fsp } from 'node:fs'
import { join } from 'node:path'
import type { GameDetails } from '@shared/types'

interface CacheEntry {
  fetchedAt: number
  details: GameDetails | null
}

const TTL_MS = 7 * 24 * 3600 * 1000
let cache: Record<string, CacheEntry> | null = null

const cacheFile = (): string => join(app.getPath('userData'), 'metadata-cache.json')

async function loadCache(): Promise<Record<string, CacheEntry>> {
  if (cache) return cache
  try {
    cache = JSON.parse(await fsp.readFile(cacheFile(), 'utf8')) as Record<string, CacheEntry>
  } catch {
    cache = {}
  }
  return cache
}

async function saveCache(): Promise<void> {
  if (!cache) return
  await fsp.mkdir(app.getPath('userData'), { recursive: true })
  await fsp.writeFile(cacheFile(), JSON.stringify(cache))
}

interface StoreItem {
  appid?: number
  success?: number
  basic_info?: {
    short_description?: string
    developers?: { name: string }[]
    publishers?: { name: string }[]
  }
  release?: { steam_release_date?: number; original_release_date?: number }
}

/** Fetches developer/publisher/release info from the public Steam store API, cached for a week. */
async function fetchBatch(appIds: number[]): Promise<Record<number, GameDetails | null>> {
  const input = {
    ids: appIds.map((appid) => ({ appid })),
    context: { language: 'english', country_code: 'US' },
    data_request: { include_basic_info: true, include_release: true }
  }
  const url = `https://api.steampowered.com/IStoreBrowseService/GetItems/v1?input_json=${encodeURIComponent(JSON.stringify(input))}`
  const res = await net.fetch(url)
  if (!res.ok) throw new Error(`Steam API ${res.status}`)
  const json = (await res.json()) as { response?: { store_items?: StoreItem[] } }
  const out: Record<number, GameDetails | null> = {}
  for (const id of appIds) out[id] = null
  for (const item of json.response?.store_items ?? []) {
    if (!item.appid || item.success !== 1) continue
    const ts = item.release?.original_release_date ?? item.release?.steam_release_date
    out[item.appid] = {
      developers: item.basic_info?.developers?.map((d) => d.name) ?? [],
      publishers: item.basic_info?.publishers?.map((p) => p.name) ?? [],
      description: item.basic_info?.short_description,
      releaseDate: ts
        ? new Date(ts * 1000).toLocaleDateString('en-US', { year: 'numeric', month: 'short', day: 'numeric' })
        : undefined,
      storeUrl: `https://store.steampowered.com/app/${item.appid}/`
    }
  }
  return out
}

export async function getSteamDetails(appIds: number[]): Promise<Record<number, GameDetails>> {
  const c = await loadCache()
  const now = Date.now()
  const missing = appIds.filter((id) => !c[id] || now - c[id].fetchedAt > TTL_MS)
  for (let i = 0; i < missing.length; i += 40) {
    const batch = missing.slice(i, i + 40)
    try {
      const fetched = await fetchBatch(batch)
      for (const id of batch) c[id] = { fetchedAt: now, details: fetched[id] ?? null }
    } catch {
      // Offline: keep whatever is cached.
    }
  }
  if (missing.length > 0) await saveCache().catch(() => undefined)

  const out: Record<number, GameDetails> = {}
  for (const id of appIds) {
    const d = c[id]?.details
    out[id] = d ?? { developers: [], publishers: [], storeUrl: `https://store.steampowered.com/app/${id}/` }
  }
  return out
}
