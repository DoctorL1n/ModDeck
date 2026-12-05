import { app, net, protocol } from 'electron'
import { promises as fsp } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'
import { MEDIA_SCHEME } from '@shared/constants'
import { exists, readDirSafe } from './util/fs'
import { getSteamRoots } from './scanner'

type Kind = 'capsule' | 'hero' | 'logo' | 'header' | 'icon'
const KINDS = new Set<Kind>(['capsule', 'hero', 'logo', 'header', 'icon'])

const LOCAL_NAMES: Record<Kind, string[]> = {
  capsule: ['library_600x900.jpg', 'library_600x900_2x.jpg', 'library_capsule.jpg'],
  hero: ['library_hero.jpg'],
  logo: ['logo.png'],
  header: ['library_header.jpg', 'header.jpg'],
  icon: []
}
const CDN_NAMES: Partial<Record<Kind, string>> = {
  capsule: 'library_600x900.jpg',
  hero: 'library_hero.jpg',
  logo: 'logo.png',
  header: 'header.jpg'
}
const CDN = 'https://shared.cloudflare.steamstatic.com/store_item_assets/steam/apps'
const ICON_CDN = 'https://shared.cloudflare.steamstatic.com/community_assets/images/apps'
const STORE_ITEMS = 'https://api.steampowered.com/IStoreBrowseService/GetItems/v1'
/** Store asset names, best first. Newer games keep their artwork in hashed folders, so only the store API knows the path. */
const STORE_ASSET_KEYS: Partial<Record<Kind, string[]>> = {
  capsule: ['library_capsule', 'library_capsule_2x'],
  hero: ['library_hero', 'library_hero_2x'],
  header: ['header', 'header_2x']
}
const ICON_FILE = /^[0-9a-f]{40}\.jpg$/i

// `${appId}/${kind}` -> resolved file path, or null when nothing exists.
const resolved = new Map<string, string | null>()

const cacheDir = (): string => join(app.getPath('userData'), 'art-cache')

async function findInSteamCache(appId: number, kind: Kind): Promise<string | undefined> {
  for (const root of getSteamRoots()) {
    const base = join(root, 'appcache', 'librarycache')
    const dir = join(base, String(appId))
    const entries = await readDirSafe(dir)
    if (entries.length > 0) {
      if (kind === 'icon') {
        const icon = entries.find((e) => e.isFile() && ICON_FILE.test(e.name))
        if (icon) return join(dir, icon.name)
      }
      for (const name of LOCAL_NAMES[kind]) {
        if (entries.some((e) => e.isFile() && e.name.toLowerCase() === name)) return join(dir, name)
      }
      // Newer clients keep some assets in hashed sub-folders.
      for (const sub of entries.filter((e) => e.isDirectory())) {
        for (const name of LOCAL_NAMES[kind]) {
          const p = join(dir, sub.name, name)
          if (await exists(p)) return p
        }
      }
    }
    // Older clients: flat files named <appid>_<name>.
    for (const name of kind === 'icon' ? ['icon.jpg'] : LOCAL_NAMES[kind]) {
      const p = join(base, `${appId}_${name}`)
      if (await exists(p)) return p
    }
  }
  const cached = join(cacheDir(), `${appId}_${kind}`)
  if (await exists(cached)) return cached
  return undefined
}

type Assets = Record<string, unknown>
// App id -> the store's asset list (null when the store has none). Failed requests aren't kept, so they're retried.
const storeAssets = new Map<number, Promise<Assets | null>>()

function getStoreAssets(appId: number): Promise<Assets | null> {
  let pending = storeAssets.get(appId)
  if (!pending) {
    const input = { ids: [{ appid: appId }], context: { language: 'english', country_code: 'US' }, data_request: { include_assets: true } }
    pending = net
      .fetch(`${STORE_ITEMS}?input_json=${encodeURIComponent(JSON.stringify(input))}`)
      .then(async (res) => {
        if (!res.ok) throw new Error(`HTTP ${res.status}`)
        const body = (await res.json()) as { response?: { store_items?: { assets?: Assets }[] } }
        return body.response?.store_items?.[0]?.assets ?? null
      })
    pending.catch(() => storeAssets.delete(appId))
    storeAssets.set(appId, pending)
  }
  return pending
}

/** The CDN address of an asset named by the store API, if it has one for this kind. */
async function storeAssetUrl(appId: number, kind: Kind): Promise<string | undefined> {
  const assets = await getStoreAssets(appId)
  if (!assets) return undefined
  if (kind === 'icon') {
    const hash = assets.community_icon
    return typeof hash === 'string' && /^[0-9a-f]{40}$/i.test(hash) ? `${ICON_CDN}/${appId}/${hash}.jpg` : undefined
  }
  for (const key of STORE_ASSET_KEYS[kind] ?? []) {
    const file = assets[key]
    if (typeof file === 'string' && /^[\w-]+(\/[\w-]+)*\.(jpg|png)$/i.test(file)) return `${CDN}/${appId}/${file}`
  }
  return undefined
}

/** Downloads an image. undefined: the CDN doesn't have it. Throws on network errors. */
async function fetchImage(url: string): Promise<Buffer | undefined> {
  const res = await net.fetch(url)
  if (res.status === 404 || res.status === 403) return undefined
  if (!res.ok) throw new Error(`HTTP ${res.status}`)
  if (!res.headers.get('content-type')?.startsWith('image/')) return undefined
  return Buffer.from(await res.arrayBuffer())
}

/**
 * Downloads the artwork into ModDeck's art cache. Older games have it at a fixed address; newer ones in a
 * hashed folder that the store API names. Returns null when Steam has none, and throws when offline.
 */
async function downloadFromCdn(appId: number, kind: Kind): Promise<string | null> {
  const name = CDN_NAMES[kind]
  let buf = name ? await fetchImage(`${CDN}/${appId}/${name}`) : undefined
  if (!buf) {
    const url = await storeAssetUrl(appId, kind)
    if (url) buf = await fetchImage(url)
  }
  if (!buf) return null
  await fsp.mkdir(cacheDir(), { recursive: true })
  const file = join(cacheDir(), `${appId}_${kind}`)
  await fsp.writeFile(file, buf)
  return file
}

// Requests for the same artwork share one lookup.
const pendingArt = new Map<string, Promise<string | null | undefined>>()

/** The artwork's file, null when Steam has none, or undefined when it couldn't be checked (offline). */
async function resolveArt(appId: number, kind: Kind): Promise<string | null | undefined> {
  const local = await findInSteamCache(appId, kind)
  if (local) return local
  try {
    return await downloadFromCdn(appId, kind)
  } catch {
    // Offline or a Steam hiccup: don't remember the miss, so the next request tries again.
    return undefined
  }
}

const notFound = (): Response => new Response(null, { status: 404 })

/** Serves Steam artwork as moddeck-media://steam/<appid>/<kind>, from Steam's local cache first. */
export function registerMediaProtocol(): void {
  protocol.handle(MEDIA_SCHEME, async (request) => {
    const url = new URL(request.url)
    if (url.hostname !== 'steam') return notFound()
    const [appIdStr, kindStr] = url.pathname.replace(/^\/+/, '').split('/')
    if (!/^\d{1,10}$/.test(appIdStr) || !KINDS.has(kindStr as Kind)) return notFound()
    const appId = Number(appIdStr)
    const kind = kindStr as Kind
    const key = `${appId}/${kind}`

    let file = resolved.get(key)
    if (file === undefined) {
      let pending = pendingArt.get(key)
      if (!pending) {
        pending = resolveArt(appId, kind).finally(() => pendingArt.delete(key))
        pendingArt.set(key, pending)
      }
      file = await pending
      if (file !== undefined) resolved.set(key, file)
    }
    if (!file) return notFound()
    return net.fetch(pathToFileURL(file).toString())
  })
}
