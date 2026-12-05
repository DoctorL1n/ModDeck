// Signed mod releases: checks the Ed25519 signature first, then every field ModDeck uses.
// Nothing here touches the network or the disk.
import { createPublicKey, verify, type KeyObject } from 'node:crypto'
import type { GameGraphics, GraphicsApi, ModChangelogEntry, ModFeature, ModFeatureTab, ModManifest } from '@shared/types'
import { MOD_SIGNING_KEYS, MODS_DOWNLOAD_PREFIX } from '@shared/constants'

/** mod.json as it travels inside a signed release. */
export type RemoteManifest = Omit<ModManifest, 'dllPath' | 'dllExists' | 'source' | 'download'>

export interface RemoteRelease {
  modId: string
  version: string
  minAppVersion: string
  file: { name: string; url: string; size: number; sha256: string }
  manifest: RemoteManifest
  /** The signed JSON text and its signature, kept so the cache can be checked again. */
  record: string
  signature: string
}

export interface ReleaseRules {
  /** Trusted public keys (SPKI DER, base64). */
  keys: readonly string[]
  /** Every file URL must be `<prefix><modId>-v<version>/<file name>`. */
  downloadPrefix: string
}

export const DEFAULT_RULES: ReleaseRules = { keys: MOD_SIGNING_KEYS, downloadPrefix: MODS_DOWNLOAD_PREFIX }

export const MAX_MOD_FILE = 50 * 1024 * 1024
const SEMVER = /^\d{1,4}\.\d{1,4}\.\d{1,4}$/
const MOD_ID = /^[a-z0-9][a-z0-9-]{0,39}$/
const DLL_NAME = /^[\w.-]{1,80}\.dll$/i
const EXE_NAME = /^[^\\/:*?"<>|]{1,120}\.exe$/i
const SIGNATURE = /^[A-Za-z0-9+/]{86}==$/
const GRAPHICS: GraphicsApi[] = ['d3d11', 'd3d12', 'vulkan', 'opengl']

const keyCache = new Map<string, KeyObject | null>()
function publicKey(b64: string): KeyObject | null {
  if (!keyCache.has(b64)) {
    let key: KeyObject | null = null
    try {
      key = createPublicKey({ key: Buffer.from(b64, 'base64'), format: 'der', type: 'spki' })
      if (key.asymmetricKeyType !== 'ed25519') key = null
    } catch {
      key = null
    }
    keyCache.set(b64, key)
  }
  return keyCache.get(b64) ?? null
}

/** True if one of the trusted keys signed exactly these bytes. */
export function signatureValid(record: string, signature: string, keys: readonly string[]): boolean {
  if (!SIGNATURE.test(signature)) return false
  const data = Buffer.from(record, 'utf8')
  const sig = Buffer.from(signature, 'base64')
  return keys.some((k) => {
    const key = publicKey(k)
    try {
      return !!key && verify(null, data, key, sig)
    } catch {
      return false
    }
  })
}

// ---- field checks ------------------------------------------------------------

type Obj = Record<string, unknown>
const isObj = (v: unknown): v is Obj => typeof v === 'object' && v !== null && !Array.isArray(v)
const text = (v: unknown, max: number): v is string => typeof v === 'string' && v.length > 0 && v.length <= max
const optText = (v: unknown, max: number): boolean => v === undefined || text(v, max)

class Invalid extends Error {}
function need(ok: boolean, what: string): asserts ok {
  if (!ok) throw new Invalid(what)
}

function cleanGraphics(g: unknown): GameGraphics | undefined {
  if (g === undefined) return undefined
  need(isObj(g) && Array.isArray(g.apis) && g.apis.length <= 4, 'game.graphics')
  const apis = g.apis as unknown[]
  need(apis.every((a) => GRAPHICS.includes(a as GraphicsApi)), 'game.graphics.apis')
  need(optText(g.launchOption, 80) && optText(g.note, 500), 'game.graphics')
  return { apis: apis as GraphicsApi[], launchOption: g.launchOption as string | undefined, note: g.note as string | undefined }
}

function cleanTabs(tabs: unknown): ModFeatureTab[] {
  if (tabs === undefined) return []
  need(Array.isArray(tabs) && tabs.length <= 20, 'tabs')
  return tabs.map((t): ModFeatureTab => {
    need(isObj(t) && text(t.tab, 40) && optText(t.icon, 30) && Array.isArray(t.features) && t.features.length <= 60, 'tabs[]')
    const features = (t.features as unknown[]).map((f): ModFeature => {
      need(isObj(f) && text(f.name, 80) && text(f.description, 600), 'tabs[].features[]')
      need(f.status === undefined || f.status === 'ready' || f.status === 'planned' || f.status === 'beta', 'feature status')
      return { name: f.name as string, description: f.description as string, status: f.status as ModFeature['status'] }
    })
    return { tab: t.tab as string, icon: t.icon as string | undefined, features }
  })
}

function cleanChangelog(c: unknown): ModChangelogEntry[] | undefined {
  if (c === undefined) return undefined
  need(Array.isArray(c) && c.length <= 50, 'changelog')
  return c.map((e): ModChangelogEntry => {
    need(isObj(e) && text(e.version, 20) && text(e.date, 20) && Array.isArray(e.notes) && e.notes.length <= 40, 'changelog[]')
    need((e.notes as unknown[]).every((n) => text(n, 400)), 'changelog[].notes')
    return { version: e.version as string, date: e.date as string, notes: e.notes as string[] }
  })
}

/** Rebuilds mod.json from known fields only, so nothing unexpected reaches the app. */
function cleanManifest(m: unknown, modId: string, version: string, dll: string, minAppVersion: string): RemoteManifest {
  need(isObj(m), 'manifest')
  need(m.id === modId && m.version === version && m.dll === dll, 'manifest id, version or dll')
  need(text(m.name, 80) && text(m.description, 2000), 'manifest name or description')
  const g = m.game
  need(isObj(g) && text(g.name, 120) && typeof g.processName === 'string' && EXE_NAME.test(g.processName), 'game')
  need(g.steamAppId === undefined || (Number.isInteger(g.steamAppId) && (g.steamAppId as number) > 0), 'game.steamAppId')
  need(g.waitForModule === undefined || (typeof g.waitForModule === 'string' && DLL_NAME.test(g.waitForModule)), 'game.waitForModule')
  need(g.injectDelayMs === undefined || (Number.isInteger(g.injectDelayMs) && (g.injectDelayMs as number) >= 0 && (g.injectDelayMs as number) <= 60000), 'game.injectDelayMs')
  need(optText(m.supportedBuild, 40) && optText(m.engine, 60) && optText(m.hotkey, 30), 'manifest details')
  return {
    id: modId,
    name: m.name as string,
    version,
    description: m.description as string,
    game: {
      name: g.name as string,
      steamAppId: g.steamAppId as number | undefined,
      processName: g.processName as string,
      waitForModule: g.waitForModule as string | undefined,
      injectDelayMs: g.injectDelayMs as number | undefined,
      graphics: cleanGraphics(g.graphics)
    },
    supportedBuild: m.supportedBuild as string | undefined,
    engine: m.engine as string | undefined,
    dll,
    hotkey: m.hotkey as string | undefined,
    tabs: cleanTabs(m.tabs),
    changelog: cleanChangelog(m.changelog),
    minAppVersion
  }
}

/**
 * Checks a release row: the signature over `record` first, then the record's contents.
 * Returns the release, or why ModDeck must not use it.
 */
export function parseRelease(row: { record?: unknown; signature?: unknown }, rules: ReleaseRules = DEFAULT_RULES): RemoteRelease | { error: string } {
  const { record, signature } = row
  if (typeof record !== 'string' || typeof signature !== 'string' || record.length > 200_000) return { error: 'The release has no record or signature.' }
  if (!signatureValid(record, signature, rules.keys)) return { error: "The signature doesn't match any key ModDeck trusts." }
  try {
    let r: unknown
    try {
      r = JSON.parse(record)
    } catch {
      throw new Invalid('record JSON')
    }
    need(isObj(r) && r.format === 1, 'format')
    const { modId, version, minAppVersion, file } = r
    need(typeof modId === 'string' && MOD_ID.test(modId), 'modId')
    need(typeof version === 'string' && SEMVER.test(version), 'version')
    need(typeof minAppVersion === 'string' && SEMVER.test(minAppVersion), 'minAppVersion')
    need(isObj(file) && typeof file.name === 'string' && DLL_NAME.test(file.name), 'file.name')
    need(file.url === `${rules.downloadPrefix}${modId}-v${version}/${file.name}`, 'file.url')
    need(Number.isInteger(file.size) && (file.size as number) > 0 && (file.size as number) <= MAX_MOD_FILE, 'file.size')
    need(typeof file.sha256 === 'string' && /^[0-9a-f]{64}$/.test(file.sha256), 'file.sha256')
    return {
      modId,
      version,
      minAppVersion,
      file: { name: file.name, url: file.url as string, size: file.size as number, sha256: file.sha256 as string },
      manifest: cleanManifest(r.manifest, modId, version, file.name, minAppVersion),
      record,
      signature
    }
  } catch (err) {
    if (err instanceof Invalid) return { error: `The release record is signed but its ${err.message} isn't valid.` }
    throw err
  }
}
