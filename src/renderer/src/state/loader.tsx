import { createContext, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from 'react'
import type { LoadStep, ProcessStatus } from '@shared/types'
import { useLibrary } from './library'
import { useToast } from './toast'
import { useOnline } from './online'
import { loadBlock } from '../lib/health'

export interface LoadState {
  step: LoadStep
  message: string
  /** Steps seen during the current attempt, in order. */
  history: LoadStep[]
  updatedAt: number
}

interface LoaderState {
  states: Record<string, LoadState>
  statuses: Record<string, ProcessStatus>
  load(modId: string): Promise<void>
  /** Stops waiting for the game (before the mod is injected). */
  cancel(modId: string): void
  dismiss(modId: string): void
}

const LoaderCtx = createContext<LoaderState | null>(null)
export const useLoader = (): LoaderState => useContext(LoaderCtx)!

export function LoaderProvider({ children }: { children: ReactNode }): React.JSX.Element {
  const toast = useToast()
  const { supported } = useLibrary()
  const online = useOnline()
  const [states, setStates] = useState<Record<string, LoadState>>({})
  const [statuses, setStatuses] = useState<Record<string, ProcessStatus>>({})

  useEffect(
    () =>
      window.moddeck.onLoadProgress((p) =>
        setStates((s) => {
          const prev = s[p.modId]
          const history = p.step === 'checking' || !prev ? [p.step] : [...prev.history.filter((h) => h !== p.step), p.step]
          return { ...s, [p.modId]: { step: p.step, message: p.message, history, updatedAt: Date.now() } }
        })
      ),
    []
  )

  const refreshStatus = useCallback(async (modId: string) => {
    const st = await window.moddeck.modStatus(modId)
    setStatuses((s) => (s[modId]?.running === st.running && s[modId]?.modLoaded === st.modLoaded && s[modId]?.renderer === st.renderer ? s : { ...s, [modId]: st }))
  }, [])

  // Watch whether the game is running / the mod is loaded, for mods that can actually be loaded.
  const pollIds = useMemo(
    () => supported.filter((e) => e.mod?.dllExists && !e.game.notInstalled).map((e) => e.mod!.id),
    [supported]
  )
  useEffect(() => {
    if (pollIds.length === 0) return
    const tick = (): void => {
      if (document.visibilityState === 'visible') pollIds.forEach((id) => void refreshStatus(id))
    }
    tick()
    const t = setInterval(tick, 5000)
    return () => clearInterval(t)
  }, [pollIds, refreshStatus])

  const load = useCallback(
    async (modId: string) => {
      const block = loadBlock(online.mods[modId], online.isOwner)
      if (block) {
        toast({ tone: 'error', title: "This mod can't be loaded right now", body: block.detail })
        return
      }
      const res = await window.moddeck.loadMod(modId)
      if (res.code === 'BUSY') return
      if (res.code === 'LAUNCH_CANCELLED') {
        // The player cancelled (in Steam or here): not an error, just go back to the Load button.
        setStates((s) => {
          const next = { ...s }
          delete next[modId]
          return next
        })
        toast({ tone: 'info', title: 'Launch cancelled', body: res.message })
        void refreshStatus(modId)
        return
      }
      if (res.ok) {
        toast({ tone: 'success', title: 'Mod loaded', body: 'Switch to the game and open the menu with its hotkey.' })
      } else {
        // Errors raised before the injector runs don't emit progress events.
        setStates((s) =>
          s[modId]?.step === 'error'
            ? s
            : { ...s, [modId]: { step: 'error', message: res.message, history: ['checking', 'error'], updatedAt: Date.now() } }
        )
        toast({ tone: 'error', title: "Couldn't load the mod", body: res.message })
      }
      void refreshStatus(modId)
    },
    [toast, refreshStatus, online.mods, online.isOwner]
  )

  const dismiss = useCallback(
    (modId: string) =>
      setStates((s) => {
        const next = { ...s }
        delete next[modId]
        return next
      }),
    []
  )

  const cancel = useCallback((modId: string) => void window.moddeck.cancelLoad(modId), [])

  const value = useMemo(() => ({ states, statuses, load, cancel, dismiss }), [states, statuses, load, cancel, dismiss])
  return <LoaderCtx.Provider value={value}>{children}</LoaderCtx.Provider>
}
