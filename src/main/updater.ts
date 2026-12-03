// Auto-update for installed builds.
// - On launch: read latest.yml from the update feed (electron-builder writes it next to the
//   installer). If it names a newer version, download that installer while the splash shows
//   progress, check its SHA-512, run it silently and quit. The installer starts ModDeck again.
// - While ModDeck is open: check again every 30 minutes. A newer version makes the update button
//   appear in the top bar; the user downloads it from there and restarts to install it.
// Development builds only check when MODDECK_UPDATE_URL is set, and never install.
import { app, net } from 'electron'
import { spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import { createReadStream, createWriteStream } from 'node:fs'
import { mkdir, readdir, rm } from 'node:fs/promises'
import { join } from 'node:path'
import { UPDATE_FEED_URL } from '@shared/constants'
import type { UpdateState } from '@shared/types'

const CHECK_TIMEOUT_MS = 8000
/** Give up when a download stalls for this long. */
const STALL_MS = 30000
/** How often to look for a new version while ModDeck is open. MODDECK_UPDATE_INTERVAL_MS overrides it, for testing. */
const RECHECK_MS = Number(process.env.MODDECK_UPDATE_INTERVAL_MS) || 30 * 60 * 1000

interface Release {
  version: string
  path: string
  sha512: string
  size?: number
}

let state: UpdateState = { phase: 'checking' }
const listeners = new Set<(s: UpdateState) => void>()
/** The newest release the feed has named. */
let release: Release | null = null
/** A downloaded, verified installer for `release`. */
let readyFile: string | null = null
let download: AbortController | null = null
let skipRequested = false
let recheckTimer: ReturnType<typeof setInterval> | null = null

function set(next: UpdateState): void {
  state = next
  for (const l of listeners) l(state)
}

export function getUpdateState(): UpdateState {
  return state
}

export function onUpdateState(cb: (s: UpdateState) => void): () => void {
  listeners.add(cb)
  return () => listeners.delete(cb)
}

/** Base URL that holds latest.yml and the installer. MODDECK_UPDATE_URL overrides it, for testing. */
function feedUrl(): string {
  return (process.env.MODDECK_UPDATE_URL || UPDATE_FEED_URL).trim().replace(/\/+$/, '')
}

/** Reads the fields ModDeck needs from electron-builder's latest.yml. */
function parseLatestYml(text: string): Release | null {
  const top: Record<string, string> = {}
  let size: number | undefined
  for (const line of text.split(/\r?\n/)) {
    const m = /^([A-Za-z0-9_]+):\s*(.*)$/.exec(line)
    if (m) top[m[1]] = m[2].trim().replace(/^['"]|['"]$/g, '')
    const s = /^\s+size:\s*(\d+)/.exec(line)
    if (s && size === undefined) size = Number(s[1])
  }
  const { version, path, sha512 } = top
  // The installer must be a plain file name in the same folder as latest.yml.
  if (!version || !path || !sha512 || !/^[\w.\- ]+\.exe$/i.test(path) || path.includes('..')) return null
  return { version, path, sha512, size }
}

/** 1 when a is newer than b, -1 when older, 0 when equal. A pre-release sorts below its release. */
function compareVersions(a: string, b: string): number {
  const split = (v: string): [number[], string] => {
    const [main, pre = ''] = v.replace(/^v/i, '').split('-', 2)
    return [main.split('.').map((n) => Number.parseInt(n, 10) || 0), pre]
  }
  const [an, ap] = split(a)
  const [bn, bp] = split(b)
  for (let i = 0; i < Math.max(an.length, bn.length); i++) {
    const d = (an[i] ?? 0) - (bn[i] ?? 0)
    if (d !== 0) return d > 0 ? 1 : -1
  }
  if (ap === bp) return 0
  if (!ap) return 1
  if (!bp) return -1
  return ap > bp ? 1 : -1
}

const isNewer = (rel: Release): boolean => compareVersions(rel.version, app.getVersion()) > 0

function updateDir(): string {
  return join(app.getPath('temp'), 'moddeck-update')
}

async function fetchRelease(): Promise<Release> {
  const res = await net.fetch(`${feedUrl()}/latest.yml`, { signal: AbortSignal.timeout(CHECK_TIMEOUT_MS), cache: 'no-store' })
  if (!res.ok) throw new Error(`HTTP ${res.status}`)
  const rel = parseLatestYml(await res.text())
  if (!rel) throw new Error('latest.yml is missing the version, file or checksum')
  return rel
}

/** SHA-512 (base64) of a file, or null when it can't be read. */
function hashFile(file: string): Promise<string | null> {
  return new Promise((resolve) => {
    const hash = createHash('sha512')
    createReadStream(file)
      .on('data', (chunk) => hash.update(chunk))
      .on('end', () => resolve(hash.digest('base64')))
      .on('error', () => resolve(null))
  })
}

/** Downloads the release's installer, hashing it on the way, or reuses a verified earlier download. */
async function getInstaller(rel: Release, background: boolean): Promise<string> {
  const dir = updateDir()
  await mkdir(dir, { recursive: true })
  // Drop installers of other versions.
  for (const f of await readdir(dir).catch(() => [] as string[])) {
    if (f !== rel.path) await rm(join(dir, f), { recursive: true, force: true }).catch(() => undefined)
  }
  const file = join(dir, rel.path)
  if ((await hashFile(file)) === rel.sha512) return file

  download = new AbortController()
  const ctrl = download
  let stall = setTimeout(() => ctrl.abort(), STALL_MS)
  try {
    const res = await net.fetch(`${feedUrl()}/${encodeURIComponent(rel.path)}`, { signal: ctrl.signal, cache: 'no-store' })
    if (!res.ok || !res.body) throw new Error(`The download failed (HTTP ${res.status}).`)
    const total = rel.size ?? (Number(res.headers.get('content-length')) || 0)
    const hash = createHash('sha512')
    const out = createWriteStream(file)
    let received = 0
    let lastEmit = 0
    set({ phase: 'downloading', version: rel.version, received, total, background })
    const reader = res.body.getReader()
    try {
      for (;;) {
        const { done, value } = await reader.read()
        if (done) break
        clearTimeout(stall)
        stall = setTimeout(() => ctrl.abort(), STALL_MS)
        hash.update(value)
        if (!out.write(value)) await new Promise<void>((r) => out.once('drain', () => r()))
        received += value.byteLength
        const now = Date.now()
        if (now - lastEmit > 120) {
          lastEmit = now
          set({ phase: 'downloading', version: rel.version, received, total, background })
        }
      }
    } finally {
      await new Promise<void>((r) => out.end(() => r()))
    }
    if (rel.size && received !== rel.size) throw new Error('The download was incomplete.')
    if (hash.digest('base64') !== rel.sha512) throw new Error("The downloaded update didn't match its checksum, so it wasn't installed.")
    return file
  } catch (e) {
    await rm(file, { force: true }).catch(() => undefined)
    throw e
  } finally {
    clearTimeout(stall)
    download = null
  }
}

function downloadError(e: unknown): string {
  return e instanceof Error && !/abort/i.test(e.message) ? e.message : 'The download stalled.'
}

/** Runs the installer and quits. Development builds stop short of running it. */
function install(file: string, version: string): void {
  if (!app.isPackaged) {
    set({ phase: 'error', version, message: 'Development build: the update was downloaded and checked, but not installed.' })
    return
  }
  set({ phase: 'installing', version })
  // NSIS installer made by electron-builder: /S = silent, --updated = keep the install folder and
  // settings, --force-run = start ModDeck again when done. It waits for this app to close.
  const child = spawn(file, ['/S', '--updated', '--force-run'], { detached: true, stdio: 'ignore' })
  child.unref()
  setTimeout(() => app.quit(), 400)
}

/** Background check while the app is open: only tells the UI that a newer version exists. */
async function recheck(): Promise<void> {
  if (state.phase === 'checking' || state.phase === 'downloading' || state.phase === 'ready' || state.phase === 'installing') return
  try {
    const rel = await fetchRelease()
    if (isNewer(rel)) {
      release = rel
      if (state.phase !== 'available' || state.version !== rel.version) set({ phase: 'available', version: rel.version })
    } else if (state.phase !== 'latest') {
      set({ phase: 'latest' })
    }
  } catch (e) {
    console.warn('[updater] background check failed:', e)
  }
}

function scheduleRechecks(): void {
  if (!recheckTimer) recheckTimer = setInterval(() => void recheck(), RECHECK_MS)
}

/** The user chose "Skip this time" on the splash: stop the download and open the app. */
export function skipUpdate(): void {
  if (state.phase !== 'downloading') return
  skipRequested = true
  download?.abort()
  set({ phase: 'available', version: state.version })
}

/** The update button in the top bar: download the newer version in the background. */
export async function downloadUpdate(): Promise<void> {
  if (!release || !isNewer(release)) return
  if (state.phase !== 'available' && state.phase !== 'error') return
  const rel = release
  skipRequested = false
  try {
    readyFile = await getInstaller(rel, true)
    set({ phase: 'ready', version: rel.version })
  } catch (e) {
    if (skipRequested) return
    console.warn('[updater] download failed:', e)
    set({ phase: 'error', version: rel.version, message: downloadError(e) })
  }
}

/** "Restart to update": run the downloaded installer. */
export function installUpdate(): void {
  if (state.phase !== 'ready' || !readyFile || !release) return
  install(readyFile, release.version)
}

/** Runs once on launch. */
export async function startUpdateCheck(): Promise<void> {
  // Development builds only check when a test feed is set, and never install.
  if (!feedUrl() || (!app.isPackaged && !process.env.MODDECK_UPDATE_URL)) {
    set({ phase: 'disabled' })
    return
  }
  scheduleRechecks()
  set({ phase: 'checking' })
  let rel: Release
  try {
    rel = await fetchRelease()
  } catch (e) {
    console.warn('[updater] check failed:', e)
    set({ phase: 'error', message: "Couldn't check for updates." })
    return
  }
  if (!isNewer(rel)) {
    // Remove the installer a previous update left behind.
    await rm(updateDir(), { recursive: true, force: true }).catch(() => undefined)
    set({ phase: 'latest' })
    return
  }
  release = rel
  skipRequested = false
  try {
    readyFile = await getInstaller(rel, false)
    if (app.isPackaged) install(readyFile, rel.version)
    else set({ phase: 'ready', version: rel.version })
  } catch (e) {
    if (skipRequested) return
    console.warn('[updater] download failed:', e)
    set({ phase: 'error', version: rel.version, message: downloadError(e) })
  }
}
