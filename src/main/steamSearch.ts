import { net } from 'electron'
import type { SteamSearchResult } from '@shared/types'

// Steam's store item type (EStoreAppType): 0 = game, 1 = demo, 4 = DLC, 11 = soundtrack, ...
const STEAM_GAME = 0

interface StoreItem {
  appid?: number
  name?: string
  type?: number
  success?: number
}

/**
 * Pulls a Steam app id out of what the user typed: a bare id ("1962890"), a Steam store or
 * community link, a SteamDB link (steamdb.info/app/1962890) or a steam:// link.
 */
export function parseAppId(input: string): number | null {
  const s = input.trim()
  if (/^\d{1,9}$/.test(s)) return Number(s)
  const m =
    s.match(/(?:store\.steampowered\.com|steamcommunity\.com|steamdb\.info)\/(?:app|sub)\/(\d{1,9})/i) ??
    s.match(/^steam:\/\/(?:run|rungameid|store|nav\/games\/details)\/(\d{1,9})/i)
  return m ? Number(m[1]) : null
}

/** Names and types for a batch of app ids, from the public Steam store API. */
async function getItems(appIds: number[]): Promise<Map<number, StoreItem>> {
  const input = { ids: appIds.map((appid) => ({ appid })), context: { language: 'english', country_code: 'US' }, data_request: {} }
  const res = await net.fetch(`https://api.steampowered.com/IStoreBrowseService/GetItems/v1?input_json=${encodeURIComponent(JSON.stringify(input))}`)
  if (!res.ok) throw new Error(`Steam API ${res.status}`)
  const json = (await res.json()) as { response?: { store_items?: StoreItem[] } }
  const out = new Map<number, StoreItem>()
  for (const item of json.response?.store_items ?? []) if (item.appid && item.success === 1) out.set(item.appid, item)
  return out
}

/** Searches the Steam store for games. Soundtracks, DLC and demos are left out. */
export async function searchSteam(query: string): Promise<SteamSearchResult[]> {
  const q = query.trim().slice(0, 120)
  if (!q) return []

  const id = parseAppId(q)
  if (id) {
    const item = (await getItems([id]).catch(() => new Map<number, StoreItem>())).get(id)
    if (item?.name) return [{ appId: id, name: item.name, isGame: item.type === STEAM_GAME }]
    // A link to something that isn't on the store. A bare number may still be part of a name ("1979 Revolution").
    if (!/^\d+$/.test(q)) return []
  }
  if (q.length < 2) return []

  const res = await net.fetch(`https://store.steampowered.com/api/storesearch/?term=${encodeURIComponent(q)}&l=english&cc=US`)
  if (!res.ok) throw new Error(`Steam search failed (${res.status})`)
  const json = (await res.json()) as { items?: { type?: string; id?: number; name?: string; tiny_image?: string }[] }
  const hits = (json.items ?? []).filter((i) => i.type === 'app' && Number.isInteger(i.id) && i.name).slice(0, 20)
  if (hits.length === 0) return []

  // If the type lookup fails, show everything rather than nothing.
  const types = await getItems(hits.map((h) => h.id!)).catch(() => null)
  return hits
    .filter((h) => !types || types.get(h.id!)?.type === STEAM_GAME)
    .slice(0, 10)
    .map((h) => ({ appId: h.id!, name: h.name!, image: h.tiny_image, isGame: true }))
}
