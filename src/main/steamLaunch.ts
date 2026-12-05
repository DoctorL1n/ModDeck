// Follows a Steam launch that ModDeck started, so ModDeck can stop waiting for the game when the player
// cancels it in Steam.
//
// Steam writes each launch step to logs/console_log.txt ("GameAction [AppID …] : LaunchApp …"), but
// nothing when the player cancels one of its launch windows (for example "Select launch option"). So
// while Steam waits for the player, ModDeck checks whether that window, titled with the game's name, is
// still open. When it closes and Steam doesn't go on with the launch, the launch was cancelled.
import { open, stat } from 'node:fs/promises'
import { join } from 'node:path'

export type LaunchEnd = { reason: 'cancelled' } | { reason: 'failed'; detail: string }

export interface LaunchState {
  /** The step Steam is waiting on the player for (e.g. ShowLaunchOption), if any. */
  pending: string | null
  /** The game's Steam window was seen open while waiting. */
  windowSeen: boolean
  /** When that window was first seen closed again. */
  closedAt: number | null
  /** Steam started a process for the game. */
  processSeen: boolean
  /** When Steam marked the launch Completed. */
  completedAt: number | null
}

export const newLaunchState = (): LaunchState => ({ pending: null, windowSeen: false, closedAt: null, processSeen: false, completedAt: null })

/** Time between Steam's window closing and calling the launch cancelled (Steam logs "continues" right away). */
export const CLOSE_GRACE_MS = 2500
/** Time after Steam's "Completed" without any game process before giving up. */
export const COMPLETE_GRACE_MS = 4000

const ACTION = /GameAction \[AppID (\d+), ActionID \d+\] : LaunchApp (.*)$/
const PROCESS_ADDED = /Game process added : AppID (\d+)\b/
/** Steps Steam answers by itself at once: there's no window to watch. */
const AUTO_STEPS = new Set(['ShowInterstitials', 'CreatingProcess'])

/** Applies one line of Steam's log to the launch state. Returns how the launch ended, if this line ends it. */
export function applyLogLine(state: LaunchState, line: string, appId: number, now: number): LaunchEnd | null {
  const proc = PROCESS_ADDED.exec(line)
  if (proc) {
    if (Number(proc[1]) === appId) state.processSeen = true
    return null
  }
  const m = ACTION.exec(line)
  if (!m || Number(m[1]) !== appId) return null
  const msg = m[2]
  const failed = /^failed with (.*?) with "(.*)"/.exec(msg)
  if (failed) return { reason: 'failed', detail: failed[2] ? `${failed[1]}: ${failed[2]}` : failed[1] }
  const waiting = /^waiting for user response to (\S+)/.exec(msg)
  if (waiting) {
    if (!AUTO_STEPS.has(waiting[1])) {
      state.pending = waiting[1]
      state.windowSeen = false
      state.closedAt = null
    }
    return null
  }
  if (msg.startsWith('continues with user response')) {
    state.pending = null
    return null
  }
  const task = /^changed task to (\S+)/.exec(msg)
  if (task) {
    if (state.pending && task[1] !== state.pending) state.pending = null
    if (task[1] === 'Completed') state.completedAt = now
  }
  return null
}

/**
 * Decides, after reading the new log lines, whether the launch ended. `windowOpen` says whether Steam's
 * window for the game is open (undefined when it wasn't checked).
 */
export function checkLaunch(state: LaunchState, windowOpen: boolean | undefined, now: number): LaunchEnd | null {
  if (state.pending && windowOpen !== undefined) {
    if (windowOpen) {
      state.windowSeen = true
      state.closedAt = null
    } else if (state.windowSeen) {
      state.closedAt ??= now
      if (now - state.closedAt >= CLOSE_GRACE_MS) return { reason: 'cancelled' }
    }
  }
  // Every launch Steam completes starts a game process first. Completed without one: nothing started.
  if (state.completedAt !== null && !state.processSeen && now - state.completedAt >= COMPLETE_GRACE_MS) {
    return { reason: 'failed', detail: "Steam finished the launch but didn't start the game" }
  }
  return null
}

/** Steam titles its launch windows with the game's name. */
export function isGameWindow(title: string, gameName: string): boolean {
  const t = title.trim().toLowerCase()
  const name = gameName.trim().toLowerCase()
  return !!name && (t === name || t.startsWith(`${name} `))
}

async function newestLog(steamRoots: string[]): Promise<string | null> {
  let best: { file: string; mtime: number } | null = null
  for (const root of steamRoots) {
    const file = join(root, 'logs', 'console_log.txt')
    const st = await stat(file).catch(() => null)
    if (st && (!best || st.mtimeMs > best.mtime)) best = { file, mtime: st.mtimeMs }
  }
  return best?.file ?? null
}

export interface SteamLaunchWatch {
  steamRoots: string[]
  appId: number
  gameName: string
  /** Titles of Steam's visible windows. */
  listWindows(): Promise<string[]>
  /** Steam is waiting for the player in one of its windows (e.g. to pick a launch option), or stopped waiting (null). */
  onWaiting?(step: string | null): void
  onEnd(end: LaunchEnd): void
}

/**
 * Starts following Steam's log from its current end. Call it before asking Steam to start the game.
 * Returns a function that stops watching.
 */
export async function watchSteamLaunch(w: SteamLaunchWatch): Promise<() => void> {
  const file = await newestLog(w.steamRoots)
  if (!file) return () => undefined
  let offset = (await stat(file).catch(() => null))?.size ?? 0
  let rest = ''
  let stopped = false
  let busy = false
  let announced: string | null = null
  const state = newLaunchState()

  const finish = (end: LaunchEnd): void => {
    if (stopped) return
    stop()
    w.onEnd(end)
  }

  const tick = async (): Promise<void> => {
    if (stopped || busy) return
    busy = true
    try {
      const st = await stat(file).catch(() => null)
      if (st) {
        // When Steam starts, it begins a new log (the old one becomes console_log.previous.txt).
        if (st.size < offset) {
          offset = 0
          rest = ''
        }
        if (st.size > offset) {
          const len = Math.min(st.size - offset, 1 << 20)
          const fh = await open(file, 'r')
          try {
            const buf = Buffer.alloc(len)
            const { bytesRead } = await fh.read(buf, 0, len, offset)
            offset += bytesRead
            rest += buf.subarray(0, bytesRead).toString('utf8')
          } finally {
            await fh.close()
          }
          const lines = rest.split(/\r?\n/)
          rest = lines.pop() ?? ''
          for (const line of lines) {
            const end = applyLogLine(state, line, w.appId, Date.now())
            if (end) return finish(end)
          }
        }
      }
      if (state.pending !== announced) {
        announced = state.pending
        w.onWaiting?.(state.pending)
      }
      const windowOpen = state.pending ? (await w.listWindows().catch(() => undefined))?.some((t) => isGameWindow(t, w.gameName)) : undefined
      if (stopped) return
      const end = checkLaunch(state, windowOpen, Date.now())
      if (end) finish(end)
    } finally {
      busy = false
    }
  }

  const timer = setInterval(() => void tick(), 1000)
  const stop = (): void => {
    stopped = true
    clearInterval(timer)
  }
  return stop
}
