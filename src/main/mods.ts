import { app } from 'electron'
import { join } from 'node:path'
import type { ModManifest } from '@shared/types'
import { exists, readDirSafe, readTextSafe } from './util/fs'

/** `mods/` next to the app in development, `resources/mods` in the installed app. */
export const modsRoot = (): string =>
  app.isPackaged ? join(process.resourcesPath, 'mods') : join(app.getAppPath(), 'mods')

let cached: ModManifest[] = []

export async function loadMods(): Promise<ModManifest[]> {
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
      mods.push({ ...raw, tabs: raw.tabs ?? [], dllPath, dllExists: await exists(dllPath) })
    } catch (err) {
      console.error(`[mods] invalid mod.json in ${dir}:`, err)
    }
  }
  cached = mods
  return mods
}

export const getMod = (id: string): ModManifest | undefined => cached.find((m) => m.id === id)
