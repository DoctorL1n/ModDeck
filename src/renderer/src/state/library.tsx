import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState, type ReactNode } from 'react'
import type { Game, GameDetails, ModManifest, ScanProgress, ScanResult } from '@shared/types'
import { modMatchesGame } from '@shared/match'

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

const byRecent = (a: Entry, b: Entry): number =>
  (b.game.lastPlayed ?? 0) - (a.game.lastPlayed ?? 0) || a.game.name.localeCompare(b.game.name)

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
      const ids = result.games.filter((g) => g.appId).map((g) => g.appId!)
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

  const entries = useMemo<Entry[]>(
    () => (scan?.games ?? []).map((game) => ({ game, mod: mods.find((m) => modMatchesGame(m, game)) })),
    [scan, mods]
  )
  const supported = useMemo(() => entries.filter((e) => e.mod).sort(byRecent), [entries])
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
