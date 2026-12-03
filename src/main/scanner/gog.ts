import { normalize } from 'node:path'
import type { Game } from '@shared/types'
import { driveOf, exists } from '../util/fs'
import { regTree } from '../util/registry'

/** Reads games installed by GOG Galaxy / GOG installers (registry). */
export async function readGogGames(): Promise<Game[]> {
  const tree = await regTree('HKLM\\SOFTWARE\\WOW6432Node\\GOG.com\\Games')
  const games: Game[] = []
  for (const [, v] of tree) {
    const name = v['gamename']
    const path = v['path']
    const id = v['gameid']
    if (!name || !path || !id) continue
    if (v['dependson']) continue // DLC
    const installDir = normalize(path)
    if (!(await exists(installDir))) continue
    games.push({
      id: `gog:${id}`,
      source: 'gog',
      name,
      installDir,
      drive: driveOf(installDir),
      buildId: v['ver'],
      executable: v['exe'] ? v['exe'].replace(installDir, '').replace(/^\\+/, '') : undefined,
      antiCheat: [],
      art: {}
    })
  }
  return games
}
