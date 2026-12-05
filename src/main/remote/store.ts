// Downloaded mod releases: %LOCALAPPDATA%\ModDeck\mods\<mod id>\<version>\<dll>.
// A file is only moved into place after its size and SHA-256 match the signed release, and it's
// hashed again before every load. Downloads never run a file; loading stays a click on Load.
import { app, net } from 'electron'
import { createHash } from 'node:crypto'
import { createReadStream, promises as fsp } from 'node:fs'
import { dirname, join } from 'node:path'
import { MODS_DOWNLOAD_HOSTS } from '@shared/constants'
import type { RemoteRelease } from './release'

export interface StoreOptions {
  /** Root folder for downloaded mods. */
  dir: string
  /** Hosts a download may come from after redirects. */
  hosts: readonly string[]
  /** Allow http:// (tests against a local server only). */
  allowHttp?: boolean
}

export const defaultStore = (): StoreOptions => ({
  dir: join(process.env.LOCALAPPDATA || app.getPath('userData'), 'ModDeck', 'mods'),
  hosts: MODS_DOWNLOAD_HOSTS
})

export const releasePath = (r: RemoteRelease, opt = defaultStore()): string => join(opt.dir, r.modId, r.version, r.file.name)

class DownloadError extends Error {
  constructor(
    message: string,
    /** Retrying won't help (wrong file, missing on GitHub). */
    readonly final = false
  ) {
    super(message)
  }
}

async function sha256Of(file: string): Promise<string | null> {
  return new Promise((resolve) => {
    const hash = createHash('sha256')
    createReadStream(file)
      .on('data', (d) => hash.update(d))
      .on('end', () => resolve(hash.digest('hex')))
      .on('error', () => resolve(null))
  })
}

/** The file is in place with the right size (cheap check for lists). */
export async function isDownloaded(r: RemoteRelease, opt = defaultStore()): Promise<boolean> {
  try {
    return (await fsp.stat(releasePath(r, opt))).size === r.file.size
  } catch {
    return false
  }
}

/** The file is in place and its SHA-256 matches the signed release. Run before every load. */
export async function verifyDownloaded(r: RemoteRelease, opt = defaultStore()): Promise<boolean> {
  return (await isDownloaded(r, opt)) && (await sha256Of(releasePath(r, opt))) === r.file.sha256
}

async function downloadOnce(r: RemoteRelease, opt: StoreOptions, onProgress?: (received: number, total: number) => void): Promise<void> {
  const dest = releasePath(r, opt)
  const part = `${dest}.part`
  await fsp.mkdir(dirname(dest), { recursive: true })

  const res = await net.fetch(r.file.url, { cache: 'no-store', signal: AbortSignal.timeout(120_000) })
  const final = new URL(res.url || r.file.url)
  if (!opt.hosts.includes(final.hostname) || (final.protocol !== 'https:' && !(opt.allowHttp && final.protocol === 'http:'))) {
    throw new DownloadError(`The download was sent to ${final.hostname}, which ModDeck doesn't download mods from.`, true)
  }
  if (res.status === 404) throw new DownloadError('The mod file is not on GitHub (404). The release may not be uploaded yet.', true)
  if (!res.ok || !res.body) throw new DownloadError(`GitHub answered ${res.status}.`)
  const announced = Number(res.headers.get('content-length'))
  if (announced && announced !== r.file.size) throw new DownloadError("The file on GitHub isn't the one that was signed (wrong size).", true)

  const hash = createHash('sha256')
  const out = await fsp.open(part, 'w')
  let received = 0
  let lastReport = 0
  try {
    const reader = res.body.getReader()
    for (;;) {
      const { done, value } = await reader.read()
      if (done) break
      received += value.byteLength
      if (received > r.file.size) {
        await reader.cancel().catch(() => undefined)
        throw new DownloadError("The file on GitHub isn't the one that was signed (too big).", true)
      }
      hash.update(value)
      await out.write(value)
      if (onProgress && (received - lastReport > 64 * 1024 || received === r.file.size)) {
        lastReport = received
        onProgress(received, r.file.size)
      }
    }
  } finally {
    await out.close()
  }
  try {
    if (received !== r.file.size) throw new DownloadError('The download was cut off.')
    if (hash.digest('hex') !== r.file.sha256) throw new DownloadError("The file on GitHub doesn't match its signed checksum, so it wasn't saved.", true)
    await fsp.rm(dest, { force: true })
    await fsp.rename(part, dest)
  } finally {
    await fsp.rm(part, { force: true }).catch(() => undefined)
  }
}

const inflight = new Map<string, Promise<string>>()

/**
 * Makes sure the release's file is on this PC and verified, downloading it if needed (up to 3
 * tries). Concurrent calls for the same release share one download. Returns the file's path.
 */
export function ensureDownloaded(r: RemoteRelease, onProgress?: (received: number, total: number) => void, opt = defaultStore()): Promise<string> {
  const key = `${opt.dir}|${r.modId}@${r.version}`
  const running = inflight.get(key)
  if (running) return running
  const job = (async () => {
    if (await verifyDownloaded(r, opt)) return releasePath(r, opt)
    for (let attempt = 1; ; attempt++) {
      try {
        await downloadOnce(r, opt, onProgress)
        return releasePath(r, opt)
      } catch (err) {
        const final = err instanceof DownloadError && err.final
        if (final || attempt >= 3) {
          throw err instanceof DownloadError ? err : new Error(`The download failed: ${err instanceof Error ? err.message : String(err)}`)
        }
        await new Promise((res) => setTimeout(res, attempt * 1500))
      }
    }
  })().finally(() => inflight.delete(key))
  inflight.set(key, job)
  return job
}

/** Versions of a mod downloaded on this PC (folder names). */
export async function downloadedVersions(modId: string, opt = defaultStore()): Promise<string[]> {
  try {
    return (await fsp.readdir(join(opt.dir, modId), { withFileTypes: true })).filter((e) => e.isDirectory()).map((e) => e.name)
  } catch {
    return []
  }
}

/** Deletes downloaded versions of a mod that aren't in `keep`. A DLL a running game holds stays until next time. */
export async function prune(modId: string, keep: string[], opt = defaultStore()): Promise<void> {
  for (const v of await downloadedVersions(modId, opt)) {
    if (!keep.includes(v)) await fsp.rm(join(opt.dir, modId, v), { recursive: true, force: true }).catch(() => undefined)
  }
}
