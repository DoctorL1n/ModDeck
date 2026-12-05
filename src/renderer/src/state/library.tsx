import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState, type ReactNode } from 'react'
import type { Game, GameDetails, ModManifest, ScanProgress, ScanResult } from '@shared/types'
import { modMatchesGame } from '@shared/match'
import { steamArt } from '../lib/steam'

export interface Entry {
  game: Game
  mod?: ModManifest
}

interface LibraryState {
  firstLoadDone: boolean
  scanning: boolean
  progress: ScanProgress | null
  error: string | null
  scan: ScanResult | null
  mods: ModManifest[]
  entries: Entry[]
  supported: Entry[]
  unsupported: Entry[]
  details: Record<number, GameDetails>
  rescan(): Promise<void>
  entryById(id: string): Entry | undefined
}

const LibraryCtx = createContext<LibraryState | null>(null)
export const useLibrary = (): LibraryState => useContext(LibraryCtx)!

/** What an empty Unsupported list says: every game found has a mod, or ModDeck found no games at all. */
export const noUnsupportedText = (scan: ScanResult | null): string =>
  scan?.games.length ? 'Every game ModDeck found on this PC has a mod.' : "ModDeck didn't find any games on this PC."

const byRecent = (a: Entry, b: Entry): number =>
  (b.game.lastPlayed ?? 0) - (a.game.lastPlayed ?? 0) || a.game.name.localeCompare(b.game.name)

/** The game of a mod that isn't installed on this PC, with its Steam art. */
function notInstalledGame(mod: ModManifest): Game {
  const appId = mod.game.steamAppId
  const art = appId
    ? { capsule: steamArt(appId, 'capsule'), hero: steamArt(appId, 'hero'), logo: steamArt(appId, 'logo'), header: steamArt(appId, 'header'), icon: steamArt(appId, 'icon') }
    : {}
  return {
    id: appId ? `steam:${appId}` : `mod:${mod.id}`,
    source: appId ? 'steam' : 'local',
    appId,
    name: mod.game.name,
    installDir: '',
    drive: '',
    engine: mod.engine,
    antiCheat: [],
    art,
    notInstalled: true
  }
}

export function LibraryProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const [firstLoadDone, setFirstLoadDone] = useState(false)
  const [scanning, setScanning] = useState(false)
  const [progress, setProgress] = useState<ScanProgress | null>(null)
  const [error, setError] = useState<string | null>(null)
  const [scan, setScan] = useState<ScanResult | null>(null)
  const [mods, setMods] = useState<ModManifest[]>([])
  const [details, setDetails] = useState<Record<number, GameDetails>>({})
  const running = useRef(false)

  const rescan = useCallback(async () => {
    if (running.current) return
    running.current = true
    setScanning(true)
    setError(null)
    // A rescan also checks for new mod releases (shared with the check ModDeck runs at startup).
    void window.moddeck.remote.refresh()
    const off = window.moddeck.onScanProgress(setProgress)
    try {
      const [result, modList] = await Promise.all([window.moddeck.scan(), window.moddeck.listMods()])
      setScan(result)
      setMods(modList)
      // Details for installed games and for the games of mods that aren't installed.
      const ids = [...new Set([...result.games.flatMap((g) => (g.appId ? [g.appId] : [])), ...modList.flatMap((m) => (m.game.steamAppId ? [m.game.steamAppId] : []))])]
      void window.moddeck.getDetails(ids).then((d) => setDetails((prev) => ({ ...prev, ...d })))
    } catch (err) {
      setError(err instanceof Error ? err.message : String(err))
    } finally {
      off()
      running.current = false
      setScanning(false)
      setFirstLoadDone(true)
    }
  }, [])

  useEffect(() => {
    void rescan()
  }, [rescan])

  // New mod releases or a finished download change the mod list, not the games: reload only the mods.
  useEffect(() => {
    let seen: number | null = null
    const off = window.moddeck.remote.onState((s) => {
      if (seen !== null && s.modsRevision !== seen) void window.moddeck.listMods().then(setMods)
      seen = s.modsRevision
    })
    void window.moddeck.remote.state().then((s) => {
      seen ??= s.modsRevision
    })
    return off
  }, [])

  const entries = useMemo<Entry[]>(() => {
    const games = scan?.games ?? []
    const found: Entry[] = games.map((game) => ({ game, mod: mods.find((m) => modMatchesGame(m, game)) }))
    // Until the first scan is done, every mod would look "not installed".
    if (!scan) return found
    // Mods whose game isn't on this PC are listed too (Supported tab), marked as not installed.
    const missing: Entry[] = []
    for (const mod of mods) {
      if (games.some((g) => modMatchesGame(mod, g))) continue
      const game = notInstalledGame(mod)
      if (!missing.some((e) => e.game.id === game.id)) missing.push({ game, mod })
    }
    return [...found, ...missing]
  }, [scan, mods])
  // Installed games first (most recently played on top), then the ones that aren't installed.
  const supported = useMemo(
    () => entries.filter((e) => e.mod).sort((a, b) => Number(!!a.game.notInstalled) - Number(!!b.game.notInstalled) || byRecent(a, b)),
    [entries]
  )
  const unsupported = useMemo(() => entries.filter((e) => !e.mod).sort(byRecent), [entries])
  const entryById = useCallback((id: string) => entries.find((e) => e.game.id === id), [entries])

  const value = useMemo(
    () => ({
      firstLoadDone,
      scanning,
      progress,
      error,
      scan,
      mods,
      entries,
      supported,
      unsupported,
      details,
      rescan,
      entryById
    }),
    [firstLoadDone, scanning, progress, error, scan, mods, entries, supported, unsupported, details, rescan, entryById]
  )
  return <LibraryCtx.Provider value={value}>{children}</LibraryCtx.Provider>
}
