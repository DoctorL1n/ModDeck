import { join } from 'node:path'
import { isDir, mapLimit, readDirSafe, withTimeout } from '../util/fs'
import { isSteamLibrary } from './steam'
import { looksLikeStandaloneGame } from './analyze'

// Folders that never contain games, or are too big/slow to walk.
const SKIP_DIRS = new Set([
  'windows',
  'windows.old',
  'system volume information',
  'recovery',
  'perflogs',
  'programdata',
  'users',
  'documents and settings',
  'config.msi',
  'msocache',
  'windowsapps',
  'onedrivetemp',
  'boot',
  'efi',
  'drivers',
  'intel',
  'amd',
  'nvidia',
  'node_modules',
  'steamapps'
])

export interface DriveScanResult {
  steamLibraries: string[]
  standaloneGames: string[]
}

/** Every mounted drive letter, e.g. ["C:\\", "E:\\"]. */
export async function listDrives(): Promise<string[]> {
  const letters = 'CDEFGHIJKLMNOPQRSTUVWXYZ'.split('')
  const found = await Promise.all(
    letters.map(async (l) => ((await withTimeout(isDir(`${l}:\\`), 1500, false)) ? `${l}:\\` : null))
  )
  return found.filter((d): d is string => d !== null)
}

/**
 * Walks a drive two folders deep looking for Steam library folders that Steam doesn't know about
 * (e.g. from an old install) and DRM-free Unity/Godot games.
 */
export async function scanDrive(root: string): Promise<DriveScanResult> {
  const steamLibraries: string[] = []
  const standaloneGames: string[] = []

  const visit = async (dir: string, depth: number): Promise<void> => {
    const entries = await readDirSafe(dir)
    if (depth > 0) {
      if (entries.some((e) => e.isDirectory() && e.name.toLowerCase() === 'steamapps') && (await isSteamLibrary(dir))) {
        steamLibraries.push(dir)
        return
      }
      if (looksLikeStandaloneGame(entries)) {
        standaloneGames.push(dir)
        return
      }
    }
    if (depth >= 2) return
    const subdirs = entries.filter(
      (e) => e.isDirectory() && !SKIP_DIRS.has(e.name.toLowerCase()) && !e.name.startsWith('$') && !e.name.startsWith('.')
    )
    if (subdirs.length > 800) return
    await mapLimit(subdirs, 12, (e) => visit(join(dir, e.name), depth + 1))
  }

  await withTimeout(visit(root, 0), 20000, undefined)
  return { steamLibraries, standaloneGames }
}
