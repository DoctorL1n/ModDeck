import { join, normalize } from 'node:path'
import type { Game } from '@shared/types'
import { MEDIA_SCHEME } from '@shared/constants'
import { parseVdf, vdfObj, vdfStr } from './vdf'
import { driveOf, exists, isDir, pathKey, readDirSafe, readTextSafe } from '../util/fs'
import { regValue } from '../util/registry'

// Tools and runtimes Steam installs that aren't games.
const IGNORED_APP_IDS = new Set([
  228980, // Steamworks Common Redistributables
  1007, // Steam client
  250820, // SteamVR
  1070560, 1391110, 1628350, // Steam Linux Runtime
  858280, 930400, 961940, 1054830, 1113280, 1245040, 1420170, 1493710, 1580130, 1887720, 2180100, 2230260,
  2348590, 2805730 // Proton
])
const IGNORED_NAME = /^(proton |steam linux runtime|steamworks|steamvr)/i

export function steamArt(appId: number): Game['art'] {
  const base = `${MEDIA_SCHEME}://steam/${appId}`
  return {
    capsule: `${base}/capsule`,
    hero: `${base}/hero`,
    logo: `${base}/logo`,
    header: `${base}/header`,
    icon: `${base}/icon`
  }
}

/** Finds Steam client installs from the registry and the usual default paths. */
export async function findSteamRoots(): Promise<string[]> {
  const candidates = [
    await regValue('HKCU\\Software\\Valve\\Steam', 'SteamPath'),
    await regValue('HKLM\\SOFTWARE\\WOW6432Node\\Valve\\Steam', 'InstallPath'),
    await regValue('HKLM\\SOFTWARE\\Valve\\Steam', 'InstallPath'),
    'C:\\Program Files (x86)\\Steam',
    'C:\\Program Files\\Steam'
  ]
  const seen = new Set<string>()
  const roots: string[] = []
  for (const c of candidates) {
    if (!c) continue
    const p = normalize(c)
    const key = pathKey(p)
    if (seen.has(key)) continue
    seen.add(key)
    if (await isDir(join(p, 'steamapps'))) roots.push(p)
  }
  return roots
}

/** Library folders registered with a Steam client (libraryfolders.vdf). */
export async function steamLibraryFolders(steamRoot: string): Promise<string[]> {
  const libs = [steamRoot]
  for (const file of [join(steamRoot, 'steamapps', 'libraryfolders.vdf'), join(steamRoot, 'config', 'libraryfolders.vdf')]) {
    const text = await readTextSafe(file)
    if (!text) continue
    const root = vdfObj(parseVdf(text), 'libraryfolders')
    if (!root) continue
    for (const [key, value] of Object.entries(root)) {
      if (!/^\d+$/.test(key)) continue
      // New format: { "path": "..." }, old format: "1" "D:\\SteamLibrary"
      const p = typeof value === 'string' ? value : vdfStr(value, 'path')
      if (p) libs.push(normalize(p))
    }
  }
  return libs
}

/** True when the folder looks like a Steam library (has steamapps with manifests or common/). */
export async function isSteamLibrary(dir: string): Promise<boolean> {
  const steamapps = join(dir, 'steamapps')
  if (!(await isDir(steamapps))) return false
  if (await isDir(join(steamapps, 'common'))) return true
  const entries = await readDirSafe(steamapps)
  return entries.some((e) => e.isFile() && /^appmanifest_\d+\.acf$/i.test(e.name))
}

/** Reads every installed game from one Steam library. */
export async function readSteamLibrary(libraryDir: string): Promise<Game[]> {
  const steamapps = join(libraryDir, 'steamapps')
  const entries = await readDirSafe(steamapps)
  const games: Game[] = []
  for (const e of entries) {
    if (!e.isFile() || !/^appmanifest_\d+\.acf$/i.test(e.name)) continue
    const text = await readTextSafe(join(steamapps, e.name))
    if (!text) continue
    const state = vdfObj(parseVdf(text), 'appstate')
    if (!state) continue
    const appId = Number(vdfStr(state, 'appid'))
    const name = vdfStr(state, 'name')
    const installdir = vdfStr(state, 'installdir')
    if (!appId || !name || !installdir) continue
    if (IGNORED_APP_IDS.has(appId) || IGNORED_NAME.test(name)) continue
    const installDir = join(steamapps, 'common', installdir)
    if (!(await exists(installDir))) continue

    const num = (k: string): number | undefined => {
      const v = Number(vdfStr(state, k))
      return Number.isFinite(v) && v > 0 ? v : undefined
    }
    games.push({
      id: `steam:${appId}`,
      source: 'steam',
      appId,
      name,
      installDir,
      drive: driveOf(installDir),
      buildId: vdfStr(state, 'buildid'),
      lastUpdated: num('lastupdated'),
      lastPlayed: num('lastplayed'),
      sizeOnDisk: num('sizeondisk'),
      antiCheat: [],
      art: steamArt(appId)
    })
  }
  return games
}
