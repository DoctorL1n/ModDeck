import type { Game, ModManifest } from './types'

/** True when `mod` is made for `game`: same Steam app, or (non-Steam copy) same executable. */
export function modMatchesGame(mod: ModManifest, game: Game): boolean {
  if (mod.game.steamAppId && game.appId === mod.game.steamAppId) return true
  if (game.source !== 'steam' && game.executable) {
    const exe = game.executable.split(/[\\/]/).pop()?.toLowerCase()
    return exe === mod.game.processName.toLowerCase()
  }
  return false
}
