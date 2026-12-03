import { join, normalize } from 'node:path'
import type { Game } from '@shared/types'
import { driveOf, exists, readDirSafe, readTextSafe } from '../util/fs'

interface EpicManifest {
  DisplayName?: string
  InstallLocation?: string
  LaunchExecutable?: string
  AppName?: string
  AppVersionString?: string
  InstallSize?: number
  bIsIncompleteInstall?: boolean
  AppCategories?: string[]
}

/** Reads games installed by the Epic Games Launcher. */
export async function readEpicGames(): Promise<Game[]> {
  const programData = process.env.PROGRAMDATA ?? 'C:\\ProgramData'
  const dir = join(programData, 'Epic', 'EpicGamesLauncher', 'Data', 'Manifests')
  const games: Game[] = []
  for (const e of await readDirSafe(dir)) {
    if (!e.isFile() || !e.name.toLowerCase().endsWith('.item')) continue
    const text = await readTextSafe(join(dir, e.name))
    if (!text) continue
    let m: EpicManifest
    try {
      m = JSON.parse(text) as EpicManifest
    } catch {
      continue
    }
    if (m.bIsIncompleteInstall || !m.DisplayName || !m.InstallLocation || !m.AppName) continue
    if (m.AppCategories && !m.AppCategories.includes('games')) continue
    const installDir = normalize(m.InstallLocation)
    if (!(await exists(installDir))) continue
    games.push({
      id: `epic:${m.AppName}`,
      source: 'epic',
      name: m.DisplayName,
      installDir,
      drive: driveOf(installDir),
      buildId: m.AppVersionString,
      sizeOnDisk: m.InstallSize,
      executable: m.LaunchExecutable,
      antiCheat: [],
      art: {}
    })
  }
  return games
}
