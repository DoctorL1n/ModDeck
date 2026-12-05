// Owner Panel: checks a release.json from scripts/publish-mod.cjs before it's added to Supabase.
// The signature must match a key ModDeck trusts, and the file on GitHub must match the signed
// size and SHA-256 (it's downloaded to do that, so the owner's ModDeck has it right away).
import { app } from 'electron'
import type { ReleaseCheck } from '@shared/types'
import { compareVersions } from '@shared/version'
import { parseRelease } from './release'
import { ensureDownloaded } from './store'

export async function checkReleaseJson(json: unknown): Promise<ReleaseCheck> {
  if (typeof json !== 'string' || json.length > 400_000) return { ok: false, message: "That file isn't a release.json." }
  let parsed: unknown
  try {
    parsed = JSON.parse(json)
  } catch {
    return { ok: false, message: "That file isn't valid JSON." }
  }
  if (!parsed || typeof parsed !== 'object') return { ok: false, message: "That file isn't a release.json." }

  const r = parseRelease(parsed as { record?: unknown; signature?: unknown })
  if ('error' in r) return { ok: false, message: r.error }

  try {
    await ensureDownloaded(r)
  } catch (err) {
    return {
      ok: false,
      message: `The signature is valid, but the file on GitHub isn't usable: ${err instanceof Error ? err.message : String(err)}`
    }
  }

  const appVersion = app.getVersion()
  const newer = compareVersions(r.minAppVersion, appVersion) > 0
  return {
    ok: true,
    message: `Signature valid, and the file on GitHub matches it.${newer ? ` Players need ModDeck ${r.minAppVersion} or newer for it; this copy is ${appVersion}.` : ''}`,
    release: {
      modId: r.modId,
      name: r.manifest.name,
      version: r.version,
      gameAppId: r.manifest.game.steamAppId ?? null,
      size: r.file.size,
      sha256: r.file.sha256,
      url: r.file.url,
      minAppVersion: r.minAppVersion,
      notes: r.manifest.changelog?.find((c) => c.version === r.version)?.notes ?? [],
      record: r.record,
      signature: r.signature
    }
  }
}
