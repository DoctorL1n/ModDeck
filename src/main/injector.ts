import { app, shell } from 'electron'
import { spawn } from 'node:child_process'
import { createInterface } from 'node:readline'
import { readdir, readFile, rm, stat } from 'node:fs/promises'
import { join } from 'node:path'
import type { Game, LoadProgress, LoadResult, LoadStep, ModManifest, ProcessStatus, RendererState } from '@shared/types'
import { exists } from './util/fs'

export const injectorPath = (): string =>
  app.isPackaged ? join(process.resourcesPath, 'bin', 'injector.exe') : join(app.getAppPath(), 'resources', 'bin', 'injector.exe')

interface InjectorEvent {
  event: string
  pid?: number
  code?: string
  message?: string
  win32?: number
  running?: boolean
  loaded?: boolean
  base?: string
}

function runInjector(args: string[], onEvent?: (e: InjectorEvent) => void): Promise<{ exitCode: number; events: InjectorEvent[] }> {
  return new Promise((resolve) => {
    const events: InjectorEvent[] = []
    let settled = false
    const done = (exitCode: number): void => {
      if (settled) return
      settled = true
      resolve({ exitCode, events })
    }
    const child = spawn(injectorPath(), args, { windowsHide: true })
    createInterface({ input: child.stdout }).on('line', (line) => {
      try {
        const e = JSON.parse(line) as InjectorEvent
        events.push(e)
        onEvent?.(e)
      } catch {
        // ignore non-JSON output
      }
    })
    child.on('error', (err) => {
      events.push({ event: 'error', code: 'SPAWN_FAILED', message: err.message })
      done(-1)
    })
    child.on('close', (code) => done(code ?? -1))
  })
}

const RENDERERS: RendererState[] = ['d3d11', 'd3d12', 'vulkan', 'opengl', 'starting', 'unknown']

/** Reads the status file the mod DLL writes for its game process, and drops ones older than two days. */
async function readModStatus(pid: number): Promise<RendererState | undefined> {
  const dir = join(process.env.LOCALAPPDATA ?? app.getPath('appData'), 'ModDeck', 'status')
  try {
    const raw = JSON.parse(await readFile(join(dir, `${pid}.json`), 'utf8')) as { pid?: number; renderer?: string }
    void pruneStatus(dir)
    return raw.pid === pid && RENDERERS.includes(raw.renderer as RendererState) ? (raw.renderer as RendererState) : undefined
  } catch {
    return undefined
  }
}

let lastPrune = 0
async function pruneStatus(dir: string): Promise<void> {
  if (Date.now() - lastPrune < 3_600_000) return
  lastPrune = Date.now()
  for (const name of await readdir(dir).catch(() => [] as string[])) {
    if (!name.endsWith('.json')) continue
    const file = join(dir, name)
    const st = await stat(file).catch(() => null)
    if (st && Date.now() - st.mtimeMs > 2 * 86_400_000) await rm(file, { force: true }).catch(() => undefined)
  }
}

export async function getProcessStatus(mod: ModManifest): Promise<ProcessStatus> {
  if (!(await exists(injectorPath()))) return { running: false, modLoaded: false }
  const { events } = await runInjector(['status', '--process', mod.game.processName, '--dll', mod.dllPath])
  const st = events.find((e) => e.event === 'status')
  const pid = st?.pid || undefined
  const modLoaded = !!st?.loaded
  return { running: !!st?.running, pid, modLoaded, renderer: modLoaded && pid ? await readModStatus(pid) : undefined }
}

async function launchGame(game: Game): Promise<void> {
  if (game.source === 'steam' && game.appId) {
    await shell.openExternal(`steam://rungameid/${game.appId}`)
  } else if (game.source === 'epic') {
    await shell.openExternal(`com.epicgames.launcher://apps/${encodeURIComponent(game.id.slice(5))}?action=launch&silent=true`)
  } else if (game.executable) {
    spawn(join(game.installDir, game.executable), [], { cwd: game.installDir, detached: true, stdio: 'ignore' }).unref()
  }
}

const FRIENDLY: Record<string, string> = {
  TIMEOUT_PROCESS: "The game didn't start within 3 minutes.",
  TIMEOUT_MODULE: "The game started but never finished loading its engine.",
  OPEN_PROCESS:
    'Windows denied access to the game process. If the game runs as administrator, run ModDeck as administrator too.',
  ARCH_MISMATCH: 'The game is 32-bit; this mod build only supports 64-bit games.',
  GAME_EXITED: 'The game closed before the mod could be loaded.',
  LOADLIBRARY_FAILED: 'The game refused to load the mod DLL (missing dependency, or the mod failed to start).',
  REMOTE_THREAD: 'Could not start the mod inside the game process.',
  DLL_MISSING: 'The mod DLL file is missing.',
  SPAWN_FAILED: "Couldn't start injector.exe. Your antivirus may have blocked or removed it."
}

const busy = new Set<string>()

/**
 * `prepare` (remote mods) runs after the first checks: it downloads and verifies the mod's DLL and
 * returns the copy to load, which may be an older one if the download failed.
 */
export async function loadMod(
  mod: ModManifest,
  game: Game,
  emit: (p: LoadProgress) => void,
  prepare?: (say: (message: string) => void) => Promise<ModManifest>
): Promise<LoadResult> {
  if (busy.has(mod.id)) return { ok: false, code: 'BUSY', message: 'This mod is already being loaded.' }
  busy.add(mod.id)
  const step = (s: LoadStep, message: string, pid?: number): void => emit({ modId: mod.id, step: s, message, pid })
  const fail = (code: string, message: string): LoadResult => {
    step('error', message)
    return { ok: false, code, message }
  }

  try {
    step('checking', 'Checking mod files…')
    if (game.antiCheat.length > 0) {
      return fail('ANTI_CHEAT', `${game.name} uses ${game.antiCheat.join(', ')}. ModDeck never loads mods into anti-cheat protected games.`)
    }
    if (prepare) {
      try {
        mod = await prepare((message) => step('downloading', message))
      } catch (err) {
        return fail('DOWNLOAD_FAILED', err instanceof Error ? err.message : String(err))
      }
    }
    if (!(await exists(mod.dllPath))) {
      return fail('MOD_NOT_BUILT', `The mod DLL (${mod.dll}) isn't built yet, so there's nothing to load.`)
    }
    if (!(await exists(injectorPath()))) {
      return fail('INJECTOR_MISSING', 'injector.exe is missing. Run "npm run build:native" (or reinstall ModDeck).')
    }

    const status = await getProcessStatus(mod)
    if (status.modLoaded) {
      step('done', 'The mod is already running in the game.', status.pid)
      return { ok: true, message: 'Already loaded', pid: status.pid }
    }
    if (!status.running) {
      step('launching', `Starting ${game.name}…`)
      await launchGame(game)
    }

    step('waiting-process', 'Waiting for the game to start…')
    const args = ['inject', '--process', mod.game.processName, '--dll', mod.dllPath, '--timeout', '180000']
    if (mod.game.waitForModule) args.push('--wait-module', mod.game.waitForModule)
    args.push('--delay', String(mod.game.injectDelayMs ?? 3000))

    const { exitCode, events } = await runInjector(args, (e) => {
      if (e.event === 'found') step('waiting-init', 'Game found, waiting for it to finish loading…', e.pid)
      else if (e.event === 'injecting') step('injecting', 'Injecting the mod…', e.pid)
    })

    const err = events.find((e) => e.event === 'error')
    if (err) {
      const code = err.code ?? 'INJECT_FAILED'
      return fail(code, FRIENDLY[code] ?? err.message ?? 'Injection failed.')
    }
    if (!events.some((e) => e.event === 'injected' || e.event === 'already-loaded')) {
      return fail('INJECT_FAILED', `The injector stopped unexpectedly (exit code ${exitCode}).`)
    }
    const pid = events.find((e) => e.pid)?.pid
    step('done', `Loaded! Press ${mod.hotkey ?? 'INSERT'} in-game to open the menu.`, pid)
    return { ok: true, message: 'Loaded', pid }
  } finally {
    busy.delete(mod.id)
  }
}
