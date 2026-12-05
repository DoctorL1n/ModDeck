import { app } from 'electron'
import { join } from 'node:path'
import type { ModManifest } from '@shared/types'
import { compareVersions } from '@shared/version'
import { exists, readDirSafe, readTextSafe } from './util/fs'
import { availableReleases, catalogReady, isRevoked } from './remote/catalog'
import type { RemoteRelease } from './remote/release'
import { downloadedVersions, ensureDownloaded, isDownloaded, prune, releasePath, verifyDownloaded } from './remote/store'

/** `mods/` next to the app in development, `resources/mods` in the installed app. */
export const modsRoot = (): string =>
  app.isPackaged ? join(process.resourcesPath, 'mods') : join(app.getAppPath(), 'mods')

let cached: ModManifest[] = []
let bundledCache: ModManifest[] = []

/** Mods shipped inside the installer (resources\mods\<id>\). */
async function loadBundled(): Promise<ModManifest[]> {
  const root = modsRoot()
  const mods: ModManifest[] = []
  for (const e of await readDirSafe(root)) {
    if (!e.isDirectory()) continue
    const dir = join(root, e.name)
    const text = await readTextSafe(join(dir, 'mod.json'))
    if (!text) continue
    try {
      const raw = JSON.parse(text) as Omit<ModManifest, 'dllPath' | 'dllExists'>
      if (!raw.id || !raw.game?.processName || !raw.dll || /[\\/]/.test(raw.dll)) continue
      const dllPath = join(dir, 'bin', raw.dll)
      mods.push({ ...raw, tabs: raw.tabs ?? [], dllPath, dllExists: await exists(dllPath), source: 'bundled' })
    } catch (err) {
      console.error(`[mods] invalid mod.json in ${dir}:`, err)
    }
  }
  return mods
}

/** Published releases this copy of ModDeck can run, newest first. */
function compatibleReleases(): RemoteRelease[] {
  const appVersion = app.getVersion()
  return availableReleases()
    .filter((r) => compareVersions(r.minAppVersion, appVersion) <= 0)
    .sort((a, b) => compareVersions(b.version, a.version))
}

async function fromRelease(r: RemoteRelease): Promise<ModManifest> {
  return {
    ...r.manifest,
    source: 'remote',
    dllPath: releasePath(r),
    dllExists: true,
    download: (await isDownloaded(r)) ? undefined : { size: r.file.size }
  }
}

/**
 * One entry per mod: the newest of the bundled copy and the published remote releases. A revoked
 * version is never used. On a tie the bundled copy wins, since there's nothing to download.
 */
export async function loadMods(): Promise<ModManifest[]> {
  await catalogReady()
  bundledCache = await loadBundled()
  const releases = compatibleReleases()
  const ids = [...new Set([...bundledCache.map((m) => m.id), ...releases.map((r) => r.modId)])]
  const mods: ModManifest[] = []
  for (const id of ids) {
    const bundled = bundledCache.find((m) => m.id === id && !isRevoked(id, m.version))
    const best = releases.find((r) => r.modId === id)
    if (best && (!bundled || compareVersions(best.version, bundled.version) > 0)) mods.push(await fromRelease(best))
    else if (bundled) mods.push(bundled)
  }
  cached = mods
  return mods
}

export const getMod = (id: string): ModManifest | undefined => cached.find((m) => m.id === id)

const releaseFor = (id: string, version: string): RemoteRelease | undefined =>
  compatibleReleases().find((r) => r.modId === id && r.version === version)

/** Keeps the version in use and the newest other published one; deletes other downloaded versions. */
async function cleanUp(id: string, current: string): Promise<void> {
  const others = (await downloadedVersions(id))
    .filter((v) => v !== current && !!releaseFor(id, v))
    .sort((a, b) => compareVersions(b, a))
  await prune(id, [current, ...others.slice(0, 1)])
}

/** The newest older copy on this PC (bundled, or a downloaded release that is still published). */
async function localFallback(id: string, below: string): Promise<ModManifest | null> {
  const options: ModManifest[] = []
  const bundled = bundledCache.find((m) => m.id === id && m.dllExists && !isRevoked(id, m.version))
  if (bundled && compareVersions(bundled.version, below) < 0) options.push(bundled)
  for (const r of compatibleReleases()) {
    if (r.modId === id && compareVersions(r.version, below) < 0 && (await verifyDownloaded(r))) options.push(await fromRelease(r))
  }
  return options.sort((a, b) => compareVersions(b.version, a.version))[0] ?? null
}

/**
 * Runs before a remote mod is loaded: downloads it if needed, and checks its SHA-256 against the
 * signed release every time. If the download fails, it falls back to an older copy on this PC.
 */
export async function prepareRemoteMod(mod: ModManifest, say: (message: string) => void): Promise<ModManifest> {
  const r = releaseFor(mod.id, mod.version)
  if (!r) throw new Error(`${mod.name} ${mod.version} is no longer published. Refresh the library and try again.`)
  if (await verifyDownloaded(r)) return { ...mod, download: undefined }
  try {
    say(`Downloading ${mod.name} ${r.version}…`)
    let shown = 0
    await ensureDownloaded(r, (got, total) => {
      const pct = Math.floor((got * 100) / total)
      if (pct >= shown + 10) {
        shown = pct
        say(`Downloading ${mod.name} ${r.version}… ${pct}%`)
      }
    })
    void cleanUp(mod.id, r.version)
    return { ...mod, download: undefined }
  } catch (err) {
    const message = err instanceof Error ? err.message : String(err)
    const fallback = await localFallback(mod.id, r.version)
    if (!fallback) throw new Error(`Couldn't download ${mod.name} ${r.version}. ${message}`)
    say(`Couldn't download ${r.version} (${message}) Loading ${fallback.version} instead.`)
    return fallback
  }
}

/**
 * After a new catalog arrived: downloads the newest release of every mod the player downloaded
 * before, so the next load is instant. Returns true if anything was downloaded.
 */
export async function updateDownloadedMods(): Promise<boolean> {
  await loadMods()
  let changed = false
  for (const mod of cached) {
    if (mod.source !== 'remote' || !mod.download) continue
    if ((await downloadedVersions(mod.id)).length === 0) continue
    const r = releaseFor(mod.id, mod.version)
    if (!r) continue
    try {
      await ensureDownloaded(r)
      await cleanUp(mod.id, r.version)
      changed = true
    } catch (err) {
      console.warn(`[mods] background update of ${mod.id} ${mod.version} failed:`, err)
    }
  }
  return changed
}
