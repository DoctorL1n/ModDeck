import { join } from 'node:path'
import type { Dirent } from 'node:fs'
import { exists, readDirSafe } from '../util/fs'

export interface InstallInfo {
  engine?: string
  antiCheat: string[]
  executable?: string
}

// Steam games protected by Valve Anti-Cheat (server-side, nothing to detect on disk).
const VAC_APP_IDS = new Set([730, 570, 440, 10, 80, 240, 300, 500, 550, 4000, 1172470])

const ANTI_CHEAT_MARKERS: Array<[RegExp, string]> = [
  [/^easyanticheat(_eos)?$|^start_protected_game\.exe$|^easyanticheat.*\.exe$/i, 'Easy Anti-Cheat'],
  [/^battleye$|^be(service|launcher).*\.exe$|_be\.exe$/i, 'BattlEye'],
  [/^pnkbstr[ab]\.exe$|^punkbuster$/i, 'PunkBuster'],
  [/^xigncode/i, 'XIGNCODE3'],
  [/^gameguard$|^npgg/i, 'nProtect GameGuard'],
  [/^equ8/i, 'EQU8'],
  [/^ace-base|^anticheatexpert/i, 'Anti-Cheat Expert'],
  [/^mhyprot/i, 'mhyprot'],
  [/^vgc\.exe$|^vanguard$/i, 'Riot Vanguard'],
  [/^ricochet/i, 'Ricochet'],
  [/^faceit/i, 'FACEIT']
]

const NOT_GAME_EXE = /(unitycrashhandler|crashreport|crashpad|uninst|unins\d|setup|installer|redist|vc_redist|dxsetup|ue\dprereq|prereq|launcherhelper|easyanticheat|start_protected|be(service|launcher)|cefsharp|dotnet|notification_helper)/i

function pickExecutable(files: Dirent[], folderName: string): string | undefined {
  const exes = files.filter((f) => f.isFile() && f.name.toLowerCase().endsWith('.exe') && !NOT_GAME_EXE.test(f.name))
  if (exes.length === 0) return undefined
  const folder = folderName.toLowerCase().replace(/[^a-z0-9]/g, '')
  const scored = exes
    .map((f) => {
      const n = f.name.toLowerCase().replace(/\.exe$/, '').replace(/[^a-z0-9]/g, '')
      let score = 0
      if (n === folder) score += 10
      if (folder.includes(n) || n.includes(folder)) score += 5
      if (/shipping/.test(n)) score += 3
      if (/launcher|config|settings|editor|server|tool/.test(n)) score -= 4
      return { name: f.name, score }
    })
    .sort((a, b) => b.score - a.score)
  return scored[0].name
}

/** Inspects an install folder: engine, anti-cheat, main executable. Top-level only, so it stays fast. */
export async function analyzeInstall(dir: string, folderName: string, appId?: number): Promise<InstallInfo> {
  const entries = await readDirSafe(dir)
  const names = new Set(entries.map((e) => e.name.toLowerCase()))
  const antiCheat = new Set<string>()

  if (appId && VAC_APP_IDS.has(appId)) antiCheat.add('Valve Anti-Cheat')
  for (const e of entries) {
    for (const [re, label] of ANTI_CHEAT_MARKERS) if (re.test(e.name)) antiCheat.add(label)
  }

  let engine: string | undefined
  if (names.has('gameassembly.dll') && names.has('unityplayer.dll')) {
    engine = 'Unity (IL2CPP)'
  } else if (names.has('unityplayer.dll')) {
    const dataDir = entries.find((e) => e.isDirectory() && e.name.toLowerCase().endsWith('_data'))
    engine = dataDir && (await exists(join(dir, dataDir.name, 'Managed', 'Assembly-CSharp.dll'))) ? 'Unity (Mono)' : 'Unity'
  } else if (names.has('engine') && entries.some((e) => e.isDirectory() && e.name.toLowerCase() !== 'engine')) {
    // Unreal: <Project>/Binaries/Win64 next to Engine/
    for (const e of entries) {
      if (e.isDirectory() && (await exists(join(dir, e.name, 'Binaries', 'Win64')))) {
        engine = 'Unreal Engine'
        const eac = await readDirSafe(join(dir, e.name, 'Binaries', 'Win64'))
        if (eac.some((f) => /^easyanticheat/i.test(f.name))) antiCheat.add('Easy Anti-Cheat')
        break
      }
    }
  } else if (entries.some((e) => e.isFile() && e.name.toLowerCase().endsWith('.pck'))) {
    engine = 'Godot'
  } else if (await exists(join(dir, 'game', 'bin', 'win64', 'engine2.dll'))) {
    engine = 'Source 2'
  } else if (await exists(join(dir, 'bin', 'engine.dll'))) {
    engine = 'Source'
  }

  let executable = pickExecutable(entries, folderName)
  if (!executable && engine === 'Source 2') executable = 'game\\bin\\win64\\cs2.exe'

  return { engine, antiCheat: [...antiCheat], executable }
}

/** Quick check used by the drive scan to spot DRM-free games that aren't in any launcher. */
export function looksLikeStandaloneGame(entries: Dirent[]): boolean {
  const names = new Set(entries.map((e) => e.name.toLowerCase()))
  const hasExe = entries.some((e) => e.isFile() && e.name.toLowerCase().endsWith('.exe') && !NOT_GAME_EXE.test(e.name))
  if (!hasExe) return false
  if (names.has('unityplayer.dll')) return true
  if (entries.some((e) => e.isFile() && e.name.toLowerCase().endsWith('.pck'))) return true
  return false
}
