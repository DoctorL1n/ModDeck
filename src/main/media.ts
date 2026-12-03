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

async function downloadFromCdn(appId: number, kind: Kind): Promise<string | undefined> {
  const name = CDN_NAMES[kind]
  if (!name) return undefined
  try {
    const res = await net.fetch(`${CDN}/${appId}/${name}`)
    if (!res.ok) return undefined
    const buf = Buffer.from(await res.arrayBuffer())
    await fsp.mkdir(cacheDir(), { recursive: true })
    const file = join(cacheDir(), `${appId}_${kind}`)
    await fsp.writeFile(file, buf)
    return file
  } catch {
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
      file = (await findInSteamCache(appId, kind)) ?? (await downloadFromCdn(appId, kind)) ?? null
      resolved.set(key, file)
    }
    if (!file) return notFound()
    return net.fetch(pathToFileURL(file).toString())
  })
}
