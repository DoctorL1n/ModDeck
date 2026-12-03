import { basename } from 'node:path'
import { createHash } from 'node:crypto'
import type { Game, ScanPhase, ScanProgress, ScanResult } from '@shared/types'
import { driveOf, mapLimit, pathKey } from '../util/fs'
import { findSteamRoots, readSteamLibrary, steamLibraryFolders } from './steam'
import { readEpicGames } from './epic'
import { readGogGames } from './gog'
import { listDrives, scanDrive } from './drives'
import { analyzeInstall } from './analyze'

let lastScan: ScanResult | null = null
let steamRoots: string[] = []

export const getLastScan = (): ScanResult | null => lastScan
export const getSteamRoots = (): string[] => steamRoots
export const findGame = (id: string): Game | undefined => lastScan?.games.find((g) => g.id === id)

function localGame(dir: string): Game {
  const id = createHash('sha1').update(pathKey(dir)).digest('hex').slice(0, 12)
  return {
    id: `local:${id}`,
    source: 'local',
    name: basename(dir).replace(/[_-]+/g, ' ').trim(),
    installDir: dir,
    drive: driveOf(dir),
    antiCheat: [],
    art: {}
  }
}

export async function scanAll(onProgress: (p: ScanProgress) => void): Promise<ScanResult> {
  const started = Date.now()
  const games = new Map<string, Game>()
  const add = (g: Game): void => {
    const k = pathKey(g.installDir)
    if (!games.has(k)) games.set(k, g)
  }
  const report = (phase: ScanPhase, message: string, progress: number): void =>
    onProgress({ phase, message, found: games.size, progress })

  report('drives', 'Detecting drives…', 0.03)
  const drives = await listDrives()

  report('steam', 'Reading Steam libraries…', 0.08)
  steamRoots = await findSteamRoots()
  const libraries = new Map<string, string>()
  for (const root of steamRoots) {
    for (const lib of await steamLibraryFolders(root)) libraries.set(pathKey(lib), lib)
  }
  for (const lib of libraries.values()) (await readSteamLibrary(lib)).forEach(add)
  report('steam', `Found ${games.size} Steam games`, 0.18)

  const standalone: string[] = []
  for (let i = 0; i < drives.length; i++) {
    const drive = drives[i]
    report('drive-scan', `Scanning ${drive.replace(/\\$/, '')} for games…`, 0.2 + 0.5 * (i / Math.max(1, drives.length)))
    const res = await scanDrive(drive)
    for (const lib of res.steamLibraries) {
      const k = pathKey(lib)
      if (libraries.has(k)) continue
      libraries.set(k, lib)
      ;(await readSteamLibrary(lib)).forEach(add)
    }
    standalone.push(...res.standaloneGames)
  }

  report('epic', 'Checking Epic Games…', 0.72)
  ;(await readEpicGames()).forEach(add)
  report('gog', 'Checking GOG…', 0.77)
  ;(await readGogGames()).forEach(add)

  const knownRoots = [...games.keys(), ...libraries.keys()]
  for (const dir of standalone) {
    const k = pathKey(dir)
    if (knownRoots.some((p) => k === p || k.startsWith(p + '\\'))) continue
    add(localGame(dir))
  }

  report('analyze', 'Inspecting game files…', 0.82)
  const list = [...games.values()]
  await mapLimit(list, 8, async (g) => {
    const info = await analyzeInstall(g.installDir, basename(g.installDir), g.appId)
    g.engine = info.engine
    g.antiCheat = info.antiCheat
    g.executable ??= info.executable
  })
  list.sort((a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base' }))

  lastScan = {
    games: list,
    drives: drives.map((d) => d.replace(/\\$/, '')),
    durationMs: Date.now() - started,
    scannedAt: Date.now()
  }
  report('done', `Found ${list.length} games`, 1)
  return lastScan
}
