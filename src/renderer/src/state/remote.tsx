import { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState, type ReactNode } from 'react'
import type { NewsEntry, RemoteState } from '@shared/types'
import { useToast } from './toast'
import { readSettings } from './settings'

interface RemoteCtxState {
  state: RemoteState
  /** Checks Supabase for new mod releases and news now. */
  refresh(): Promise<void>
  /** Published news the player hasn't opened yet. */
  unseen: NewsEntry[]
  /** Marks every current entry as seen (the News panel was opened). */
  markSeen(): void
  isSeen(id: number): boolean
}

const RemoteCtx = createContext<RemoteCtxState | null>(null)
export const useRemote = (): RemoteCtxState => useContext(RemoteCtx)!

// Kept on this PC only, so it works for guests and costs no database writes.
const SEEN_KEY = 'moddeck.news.seen' // entries the player has opened
const KNOWN_KEY = 'moddeck.news.known' // entries already announced with a toast
const MAX_IDS = 300

function readIds(key: string): Set<number> | null {
  try {
    const v: unknown = JSON.parse(localStorage.getItem(key) ?? 'null')
    return Array.isArray(v) ? new Set(v.filter((n): n is number => Number.isInteger(n))) : null
  } catch {
    return null
  }
}
const writeIds = (key: string, ids: Set<number>): void => localStorage.setItem(key, JSON.stringify([...ids].slice(-MAX_IDS)))

export function RemoteProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const toast = useToast()
  const [state, setState] = useState<RemoteState>({ phase: 'syncing', news: [], modsRevision: 0 })
  const [seen, setSeen] = useState<Set<number>>(() => readIds(SEEN_KEY) ?? new Set())
  const announced = useRef<Set<number> | null>(readIds(KNOWN_KEY))

  useEffect(() => {
    const off = window.moddeck.remote.onState(setState)
    void window.moddeck.remote.state().then(setState)
    return off
  }, [])

  // One toast for entries that appeared since the last run. On the very first run nothing is
  // announced (the badge still shows them), so a new install doesn't get a burst of toasts.
  useEffect(() => {
    if (state.news.length === 0) return
    const known = announced.current
    const fresh = known ? state.news.filter((n) => !known.has(n.id) && !seen.has(n.id)) : []
    const next = new Set([...(known ?? []), ...state.news.map((n) => n.id)])
    announced.current = next
    writeIds(KNOWN_KEY, next)
    if (!readSettings().newsPopups) return
    if (fresh.length === 1) toast({ tone: 'info', title: `New: ${fresh[0].title}`, body: 'Open the bell at the top to read it.' })
    else if (fresh.length > 1) toast({ tone: 'info', title: `${fresh.length} new updates`, body: 'Open the bell at the top to read them.' })
  }, [state.news, seen, toast])

  const refresh = useCallback(async () => {
    setState(await window.moddeck.remote.refresh())
  }, [])

  const markSeen = useCallback(() => {
    setSeen((prev) => {
      if (state.news.every((n) => prev.has(n.id))) return prev
      const next = new Set([...prev, ...state.news.map((n) => n.id)])
      writeIds(SEEN_KEY, next)
      return next
    })
  }, [state.news])

  const unseen = useMemo(() => state.news.filter((n) => !seen.has(n.id)), [state.news, seen])
  const isSeen = useCallback((id: number) => seen.has(id), [seen])

  const value = useMemo(() => ({ state, refresh, unseen, markSeen, isSeen }), [state, refresh, unseen, markSeen, isSeen])
  return <RemoteCtx.Provider value={value}>{children}</RemoteCtx.Provider>
}
